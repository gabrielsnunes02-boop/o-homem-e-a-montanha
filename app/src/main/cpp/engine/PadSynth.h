#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

// Pad sintetizado (camada que toca junto com o piano): osciladores
// desafinados entre si e espalhados no estereo, sub-oscilador, filtro
// passa-baixas ressonante (SVF) com movimento lento e envelope de ataque e
// release longos. Sem samples: nao ocupa memoria.
class PadSynth {
public:
    enum Preset { WarmPad, AmbientPad, SoftPad, kNumPresets };

    struct Params {
        int preset = WarmPad;
        float level = 0.5f;       // volume da camada
        float attack = 0.8f;      // s
        float release = 2.5f;     // s
        float brightness = 0.45f; // 0..1 -> corte do filtro de ~200 Hz a ~8 kHz
        float resonance = 0.15f;  // 0..1
        float detune = 0.4f;      // 0..1 -> espalhamento entre os osciladores
        float sub = 0.3f;         // 0..1 -> nivel do sub (oitava abaixo)
        int octave = 0;           // -1, 0, +1
        float movement = 0.3f;    // 0..1 -> LFO lento no filtro
        float velocitySens = 0.4f; // 0 = sempre igual, 1 = segue a forca do toque
    };

    static Params preset(int p) {
        Params r;
        r.preset = p;
        switch (p) {
            case AmbientPad:
                r.attack = 2.0f; r.release = 4.5f; r.brightness = 0.55f; r.resonance = 0.25f;
                r.detune = 0.65f; r.sub = 0.15f; r.movement = 0.6f; r.velocitySens = 0.2f;
                break;
            case SoftPad:
                r.attack = 1.2f; r.release = 3.0f; r.brightness = 0.6f; r.resonance = 0.05f;
                r.detune = 0.3f; r.sub = 0.4f; r.movement = 0.2f; r.velocitySens = 0.3f;
                break;
            default:
                break;
        }
        return r;
    }

    void prepare(float sampleRate) {
        sr_ = sampleRate;
        for (auto& v : voices_) v = Voice{};
    }

    void setParams(const Params& p) { p_ = p; }

    // key: nota que soa (ja transposta); midiKey: tecla tocada, usada no note-off.
    void noteOn(int key, float velocity01, int midiKey) {
        const int k = std::clamp(key + 12 * std::clamp(p_.octave, -1, 1), 0, 127);
        Voice* v = nullptr;
        for (auto& x : voices_)  // mesma tecla: reaproveita a voz (sem empilhar)
            if (x.active && x.key == k) { v = &x; break; }
        if (!v) v = allocate();
        const bool reuse = v->active && v->key == k;
        if (!reuse) {
            *v = Voice{};
            for (int o = 0; o < kOsc; ++o) v->phase[o] = random01();
            v->lfoPhase = random01() * 6.2831853f;
        }
        v->active = true;
        v->releasing = false;
        v->held = true;
        v->key = k;
        v->baseKey = midiKey;
        v->age = ++age_;
        const float vel = std::clamp(velocity01, 0.f, 1.f);
        v->velGain = (1.f - p_.velocitySens) + p_.velocitySens * std::pow(vel, 1.5f);
    }

    void noteOff(int key) {
        for (auto& v : voices_)
            if (v.active && v.held && v.baseKey == key) {
                v.held = false;
                if (!sustain_) v.releasing = true;
            }
    }

    void setSustain(bool down) {
        sustain_ = down;
        if (!down)
            for (auto& v : voices_)
                if (v.active && !v.held) v.releasing = true;
    }

    void allOff(bool hard) {
        sustain_ = false;
        for (auto& v : voices_) {
            if (!v.active) continue;
            v.held = false;
            v.releasing = true;
            if (hard) v.env = std::min(v.env, 0.001f);
        }
    }

    int activeVoices() const {
        int n = 0;
        for (const auto& v : voices_) n += v.active;
        return n;
    }

    // Soma o pad em l/r. 'tuneRatio' aplica a afinacao global (A4).
    void render(float* l, float* r, int n, float tuneRatio) {
        if (sr_ <= 0.f) return;
        const float attackInc = 1.f / (std::max(p_.attack, 0.005f) * sr_);
        const float relCoef = std::pow(0.0001f, 1.f / (std::max(p_.release, 0.05f) * sr_));
        const float detuneCents = 4.f + 26.f * std::clamp(p_.detune, 0.f, 1.f);
        const float k = 2.f - 1.9f * std::clamp(p_.resonance, 0.f, 1.f);  // amortecimento do SVF
        const float level = p_.level * 0.22f;

        for (auto& v : voices_) {
            if (!v.active) continue;
            const float f0 = 440.f * tuneRatio * std::pow(2.f, (v.key - 69) / 12.f);

            // Osciladores: 3 desafinados (esquerda, centro, direita) + sub.
            const float cents[3] = {-detuneCents, 0.f, detuneCents};
            float inc[kOsc];
            for (int o = 0; o < 3; ++o) inc[o] = f0 * std::pow(2.f, cents[o] / 1200.f) / sr_;
            inc[3] = f0 * 0.5f / sr_;
            if (p_.preset == AmbientPad) inc[4] = f0 * 2.f * std::pow(2.f, detuneCents * 0.3f / 1200.f) / sr_;
            else inc[4] = 0.f;

            // Filtro: corte pelo brilho, acompanha a tecla e se move com o LFO.
            v.lfoPhase += 6.2831853f * 0.13f * n / sr_;
            if (v.lfoPhase > 6.2831853f) v.lfoPhase -= 6.2831853f;
            const float lfo = std::sin(v.lfoPhase) * std::clamp(p_.movement, 0.f, 1.f);
            const float cutoffOct = 7.6f + 5.4f * std::clamp(p_.brightness, 0.f, 1.f) + 0.4f * (v.key - 60) / 12.f + 1.2f * lfo;
            const float fc = std::clamp(std::pow(2.f, cutoffOct), 40.f, sr_ * 0.45f);
            const float g = std::tan(3.1415927f * fc / sr_);
            const float a1 = 1.f / (1.f + g * (g + k));
            const float a2 = g * a1;
            const float a3 = g * a2;

            for (int i = 0; i < n; ++i) {
                // Envelope: ataque linear, release exponencial.
                if (v.releasing) {
                    v.env *= relCoef;
                    if (v.env < 0.0001f) { v.active = false; break; }
                } else if (v.env < 1.f) {
                    v.env = std::min(1.f, v.env + attackInc);
                }

                float sl = 0.f, sr = 0.f;
                for (int o = 0; o < 3; ++o) {
                    const float w = p_.preset == SoftPad ? triangle(v.phase[o]) : saw(v.phase[o], inc[o]);
                    advance(v.phase[o], inc[o]);
                    const float panL = o == 0 ? 0.85f : (o == 1 ? 0.6f : 0.35f);
                    sl += w * panL;
                    sr += w * (1.2f - panL);
                }
                const float sub = std::sin(6.2831853f * v.phase[3]) * p_.sub;
                advance(v.phase[3], inc[3]);
                sl += sub;
                sr += sub;
                if (inc[4] > 0.f) {  // "ar" uma oitava acima no Ambient
                    const float air = triangle(v.phase[4]) * 0.35f;
                    advance(v.phase[4], inc[4]);
                    sl += air * 0.4f;
                    sr += air * 0.8f;
                }

                const float gain = v.env * v.velGain * level;
                l[i] += svf(v.fl, sl, a1, a2, a3) * gain;
                r[i] += svf(v.fr, sr, a1, a2, a3) * gain;
            }
        }
    }

private:
    static constexpr int kVoices = 24;
    static constexpr int kOsc = 5;

    struct Filter { float ic1 = 0.f, ic2 = 0.f; };
    struct Voice {
        bool active = false, held = false, releasing = false;
        int key = 0, baseKey = 0;
        uint32_t age = 0;
        float env = 0.f, velGain = 1.f, lfoPhase = 0.f;
        float phase[kOsc] = {};
        Filter fl, fr;
    };

    static void advance(float& ph, float inc) {
        ph += inc;
        if (ph >= 1.f) ph -= 1.f;
    }
    // Dente de serra com PolyBLEP (sem aliasing audivel).
    static float saw(float t, float dt) {
        float y = 2.f * t - 1.f;
        if (t < dt) { const float x = t / dt; y -= x + x - x * x - 1.f; }
        else if (t > 1.f - dt) { const float x = (t - 1.f) / dt; y -= x * x + x + x + 1.f; }
        return y;
    }
    static float triangle(float t) { return 4.f * std::fabs(t - 0.5f) - 1.f; }
    // Filtro de estado variavel (Zavalishin, TPT), saida passa-baixas.
    static float svf(Filter& f, float x, float a1, float a2, float a3) {
        const float v3 = x - f.ic2;
        const float v1 = a1 * f.ic1 + a2 * v3;
        const float v2 = f.ic2 + a2 * f.ic1 + a3 * v3;
        f.ic1 = 2.f * v1 - f.ic1 + 1e-20f;
        f.ic2 = 2.f * v2 - f.ic2 + 1e-20f;
        return v2;
    }
    float random01() {
        seed_ = seed_ * 1664525u + 1013904223u;
        return (seed_ >> 8) / 16777216.f;
    }
    Voice* allocate() {
        Voice* best = nullptr;
        for (auto& v : voices_) if (!v.active) return &v;
        for (auto& v : voices_)  // rouba a mais antiga em release, senao a mais antiga
            if (v.releasing && (!best || v.age < best->age)) best = &v;
        if (best) return best;
        for (auto& v : voices_) if (!best || v.age < best->age) best = &v;
        return best;
    }

    float sr_ = 0.f;
    Params p_;
    Voice voices_[kVoices];
    bool sustain_ = false;
    uint32_t age_ = 0;
    uint32_t seed_ = 12345u;
};
