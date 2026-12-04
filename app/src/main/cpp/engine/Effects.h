#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

// ---------------------------------------------------------------------------
// Reverb de ambiencia: rede de 8 linhas de atraso realimentadas (FDN) com
// matriz de Householder, linhas moduladas (cauda "viva", tipica de worship),
// pre-delay, corte de graves na entrada e shimmer opcional (oitava acima
// realimentada na cauda).
// ---------------------------------------------------------------------------
class AmbienceReverb {
public:
    struct Params {
        float decaySec = 2.8f;    // T60 da cauda
        float preDelayMs = 25.f;
        float size = 1.0f;        // escala das linhas (0,4 = sala pequena, 2,2 = catedral)
        float damping = 0.4f;     // 0 = brilhante, 1 = escuro
        float modulation = 0.3f;  // 0..1
        float shimmer = 0.f;      // 0..1: oitava acima realimentada
        float lowCutHz = 150.f;   // tira o embolado dos graves da cauda
    };

    enum Preset { Room, Hall, Cathedral, Plate, WorshipAmbient, Shimmer, kNumPresets };

    static Params preset(int p) {
        Params r;
        switch (p) {
            case Room:      r = {1.1f, 8.f, 0.55f, 0.5f, 0.15f, 0.f, 120.f}; break;
            case Hall:      r = {2.8f, 25.f, 1.0f, 0.4f, 0.3f, 0.f, 150.f}; break;
            case Cathedral: r = {6.0f, 45.f, 1.7f, 0.35f, 0.4f, 0.f, 180.f}; break;
            case Plate:     r = {2.2f, 0.f, 0.75f, 0.12f, 0.25f, 0.f, 200.f}; break;
            case WorshipAmbient: r = {9.0f, 60.f, 2.1f, 0.45f, 0.8f, 0.f, 250.f}; break;
            case Shimmer:   r = {10.0f, 60.f, 2.1f, 0.35f, 0.7f, 0.45f, 300.f}; break;
            default: break;
        }
        return r;
    }

    void setSampleRate(float sr) {
        sr_ = sr;
        const float scale = sr / 1000.f;
        preDelay_.assign(static_cast<size_t>(0.5f * sr) + 4, 0.f);
        for (int i = 0; i < kDiffusers; ++i) diff_[i].assign(static_cast<size_t>(kDiffMs[i] * scale) + 1, 0.f);
        for (int i = 0; i < kLines; ++i)
            line_[i].assign(static_cast<size_t>(kLineMs[i] * kMaxSize * scale) + kModMax + 4, 0.f);
        shimmerBuf_.assign(kShimmerLen, 0.f);
        clear();
        setParams(params_);
    }

    void clear() {
        std::fill(preDelay_.begin(), preDelay_.end(), 0.f);
        for (auto& d : diff_) std::fill(d.begin(), d.end(), 0.f);
        for (auto& l : line_) std::fill(l.begin(), l.end(), 0.f);
        std::fill(shimmerBuf_.begin(), shimmerBuf_.end(), 0.f);
        for (int i = 0; i < kLines; ++i) lp_[i] = 0.f;
        hp_ = hpIn_ = shimmerOut_ = shimmerLp_ = 0.f;
    }

    void setParams(const Params& p) {
        params_ = p;
        if (sr_ <= 0.f) return;
        const float size = std::clamp(p.size, 0.3f, kMaxSize);
        // O abafamento dentro das linhas encurta a cauda ~25%; compensa para o T60 bater com o valor pedido.
        const float t60 = std::clamp(p.decaySec, 0.2f, 30.f) * (1.f + 0.6f * std::clamp(p.damping, 0.f, 1.f));
        for (int i = 0; i < kLines; ++i) {
            len_[i] = kLineMs[i] * size * sr_ / 1000.f;
            gain_[i] = std::pow(10.f, -3.f * len_[i] / (t60 * sr_));
            modRate_[i] = 6.2831853f * (0.11f + 0.07f * i) / sr_;
        }
        modDepth_ = std::clamp(p.modulation, 0.f, 1.f) * (kModMax - 2);
        damp_ = std::clamp(p.damping, 0.f, 1.f) * 0.75f;
        preDelaySamples_ = std::clamp(static_cast<int>(p.preDelayMs * sr_ / 1000.f), 0,
                                      static_cast<int>(preDelay_.size()) - 2);
        hpCoef_ = std::exp(-6.2831853f * std::clamp(p.lowCutHz, 20.f, 1000.f) / sr_);
        shimmer_ = std::clamp(p.shimmer, 0.f, 1.f) * 0.55f;
    }

    // Soma a cauda em outL/outR (a entrada ja vem multiplicada pelo envio).
    void process(const float* inL, const float* inR, float* outL, float* outR, int n) {
        for (int s = 0; s < n; ++s) {
            // Entrada mono, sem graves, com pre-delay e difusao.
            float x = 0.5f * (inL[s] + inR[s]) + shimmerOut_ * shimmer_;
            hp_ = hpCoef_ * (hp_ + x - hpIn_);
            hpIn_ = x;
            x = hp_;
            preDelay_[pdPos_] = x;
            int rd = pdPos_ - preDelaySamples_;
            if (rd < 0) rd += static_cast<int>(preDelay_.size());
            x = preDelay_[rd];
            if (++pdPos_ >= static_cast<int>(preDelay_.size())) pdPos_ = 0;
            for (int d = 0; d < kDiffusers; ++d) {
                std::vector<float>& b = diff_[d];
                int& p = diffPos_[d];
                const float delayed = b[p];
                const float v = x + 0.6f * delayed;
                b[p] = v;
                x = delayed - 0.6f * v;
                if (++p >= static_cast<int>(b.size())) p = 0;
            }

            // Leitura das 8 linhas com modulacao (interpolacao linear).
            float y[kLines];
            float sum = 0.f;
            for (int i = 0; i < kLines; ++i) {
                modPhase_[i] += modRate_[i];
                if (modPhase_[i] > 6.2831853f) modPhase_[i] -= 6.2831853f;
                const float delay = len_[i] + modDepth_ * (0.5f + 0.5f * std::sin(modPhase_[i]));
                const int size = static_cast<int>(line_[i].size());
                float rp = static_cast<float>(writePos_[i]) - delay;
                if (rp < 0.f) rp += size;
                const int i0 = static_cast<int>(rp);
                const int i1 = i0 + 1 < size ? i0 + 1 : 0;
                const float f = rp - i0;
                const float v = line_[i][i0] + f * (line_[i][i1] - line_[i][i0]);
                lp_[i] = v * (1.f - damp_) + lp_[i] * damp_ + 1e-20f;  // abafamento dos agudos
                y[i] = lp_[i] * gain_[i];
                sum += y[i];
            }
            // Householder: y - 2/N * soma (sem perda de energia, mistura todas as linhas).
            const float h = sum * (2.f / kLines);
            for (int i = 0; i < kLines; ++i) {
                line_[i][writePos_[i]] = y[i] - h + x * 0.5f;
                if (++writePos_[i] >= static_cast<int>(line_[i].size())) writePos_[i] = 0;
            }

            const float l = (y[0] + y[2] + y[4] + y[6]) * 0.55f;
            const float r = (y[1] + y[3] + y[5] + y[7]) * 0.55f;
            outL[s] += l;
            outR[s] += r;

            if (shimmer_ > 0.f) shimmerOut_ = pitchUp(0.5f * (l + r));
        }
    }

private:
    static constexpr int kLines = 8;
    static constexpr int kDiffusers = 4;
    static constexpr float kMaxSize = 2.5f;
    static constexpr int kModMax = 24;  // amostras de modulacao no maximo
    static constexpr int kShimmerLen = 4096;
    static constexpr float kLineMs[kLines] = {31.7f, 37.9f, 41.3f, 47.1f, 53.9f, 59.3f, 67.1f, 73.7f};
    static constexpr float kDiffMs[kDiffusers] = {4.77f, 3.59f, 12.73f, 9.31f};

    // Pitch shifter granular de +12 semitons (duas cabecas com janela cruzada).
    float pitchUp(float in) {
        shimmerBuf_[shWrite_] = in;
        const float window = kShimmerLen / 2.f;
        shDelay_ -= 1.f;  // a cabeca de leitura anda 2x mais rapido que a escrita
        if (shDelay_ < 0.f) shDelay_ += window;
        float out = 0.f;
        for (int head = 0; head < 2; ++head) {
            float d = shDelay_ + head * window * 0.5f;
            if (d >= window) d -= window;
            float rp = shWrite_ - d - 2.f;
            if (rp < 0.f) rp += kShimmerLen;
            const int i0 = static_cast<int>(rp) % kShimmerLen;
            const int i1 = (i0 + 1) % kShimmerLen;
            const float f = rp - std::floor(rp);
            const float v = shimmerBuf_[i0] + f * (shimmerBuf_[i1] - shimmerBuf_[i0]);
            const float w = std::sin(3.1415927f * d / window);  // janela: zero nas bordas
            out += v * w * w;
        }
        if (++shWrite_ >= kShimmerLen) shWrite_ = 0;
        shimmerLp_ += 0.25f * (out - shimmerLp_);
        return std::tanh(shimmerLp_);  // protege a realimentacao
    }

    float sr_ = 0.f;
    Params params_;
    std::vector<float> preDelay_;
    int pdPos_ = 0;
    int preDelaySamples_ = 0;
    std::vector<float> diff_[kDiffusers];
    int diffPos_[kDiffusers] = {};
    std::vector<float> line_[kLines];
    int writePos_[kLines] = {};
    float len_[kLines] = {};
    float gain_[kLines] = {};
    float lp_[kLines] = {};
    float modPhase_[kLines] = {0.f, 0.8f, 1.6f, 2.4f, 3.2f, 4.0f, 4.8f, 5.6f};
    float modRate_[kLines] = {};
    float modDepth_ = 0.f;
    float damp_ = 0.f;
    float hp_ = 0.f, hpIn_ = 0.f, hpCoef_ = 0.98f;
    std::vector<float> shimmerBuf_;
    int shWrite_ = 0;
    float shDelay_ = 0.f;
    float shimmer_ = 0.f, shimmerOut_ = 0.f, shimmerLp_ = 0.f;
};

// ---------------------------------------------------------------------------
// Delay estereo ping-pong com filtro na realimentacao.
// ---------------------------------------------------------------------------
class StereoDelay {
public:
    struct Params {
        float timeMs = 375.f;
        float feedback = 0.35f;  // 0..0,9
        float tone = 0.5f;       // 0 = escuro, 1 = brilhante
    };

    void setSampleRate(float sr) {
        sr_ = sr;
        bufL_.assign(static_cast<size_t>(2.1f * sr) + 2, 0.f);
        bufR_.assign(bufL_.size(), 0.f);
        pos_ = 0;
        lpL_ = lpR_ = 0.f;
        setParams(params_);
    }

    void setParams(const Params& p) {
        params_ = p;
        if (sr_ <= 0.f) return;
        delay_ = std::clamp(static_cast<int>(p.timeMs * sr_ / 1000.f), 1, static_cast<int>(bufL_.size()) - 1);
        feedback_ = std::clamp(p.feedback, 0.f, 0.9f);
        lp_ = 0.15f + 0.8f * std::clamp(p.tone, 0.f, 1.f);
    }

    void process(const float* inL, const float* inR, float* outL, float* outR, int n) {
        const int size = static_cast<int>(bufL_.size());
        for (int s = 0; s < n; ++s) {
            int rp = pos_ - delay_;
            if (rp < 0) rp += size;
            const float yl = bufL_[rp], yr = bufR_[rp];
            lpL_ += lp_ * (yl - lpL_) + 1e-20f;
            lpR_ += lp_ * (yr - lpR_) + 1e-20f;
            // Ping-pong: a entrada vai para a esquerda e cada repeticao troca de lado.
            bufL_[pos_] = 0.5f * (inL[s] + inR[s]) + feedback_ * lpR_;
            bufR_[pos_] = feedback_ * lpL_;
            if (++pos_ >= size) pos_ = 0;
            outL[s] += yl;
            outR[s] += yr;
        }
    }

private:
    float sr_ = 0.f;
    Params params_;
    std::vector<float> bufL_, bufR_;
    int pos_ = 0;
    int delay_ = 1;
    float feedback_ = 0.35f, lp_ = 0.5f, lpL_ = 0.f, lpR_ = 0.f;
};
