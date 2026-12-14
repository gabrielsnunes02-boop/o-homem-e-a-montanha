#pragma once

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// Um tom de um pacote de pad: audio int16 estereo (qualquer taxa).
struct DroneBuffer {
    std::vector<int16_t> data;
    uint32_t frames = 0;
    float sampleRate = 48000.f;
};

// Pacote de pad "drone por tom": 12 arquivos, um por tom (C, C#, ... B).
// Os buffers sao publicados um a um enquanto carregam (o tom atual primeiro);
// um pacote nunca e liberado enquanto o motor pode estar tocando dele.
struct DronePack {
    std::string name;
    std::atomic<const DroneBuffer*> keys[12] = {};
    std::unique_ptr<DroneBuffer> owned[12];
};

// Descobre o tom pelo nome do arquivo de um pacote de pad ("Pad - C#.wav",
// "Warm Pad in Bb.mp3", "Ambient_Fs.ogg", "G#m.wav"...). Usa o ultimo trecho do
// nome que for uma nota. Retorna 0..11 (C..B) ou -1.
inline int keyFromFileName(const std::string& path) {
    std::string name = path.substr(path.find_last_of("/\\") == std::string::npos ? 0 : path.find_last_of("/\\") + 1);
    const auto dot = name.find_last_of('.');
    if (dot != std::string::npos) name = name.substr(0, dot);
    // Troca os simbolos unicode de sustenido/bemol (UTF-8) por # e b.
    for (const auto& [from, to] : {std::pair<std::string, std::string>{"\xE2\x99\xAF", "#"}, {"\xE2\x99\xAD", "b"}}) {
        for (size_t at; (at = name.find(from)) != std::string::npos;) name.replace(at, from.size(), to);
    }
    auto lower = [](std::string t) {
        for (auto& ch : t) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        return t;
    };
    int found = -1;
    size_t i = 0;
    while (i < name.size()) {
        while (i < name.size() && !std::isalnum(static_cast<unsigned char>(name[i])) && name[i] != '#') ++i;
        size_t j = i;
        while (j < name.size() && (std::isalnum(static_cast<unsigned char>(name[j])) || name[j] == '#')) ++j;
        const std::string tok = name.substr(i, j - i);
        i = j;
        if (tok.empty()) continue;
        const char letter = static_cast<char>(std::toupper(static_cast<unsigned char>(tok[0])));
        static const int base[] = {9, 11, 0, 2, 4, 5, 7};  // A B C D E F G
        if (letter < 'A' || letter > 'G') continue;
        std::string rest = lower(tok.substr(1));
        int acc = 0;
        if (!rest.empty() && rest[0] == '#') { acc = 1; rest = rest.substr(1); }
        else if (rest.rfind("sharp", 0) == 0) { acc = 1; rest = rest.substr(5); }
        else if (rest.rfind("flat", 0) == 0) { acc = -1; rest = rest.substr(4); }
        else if (!rest.empty() && rest[0] == 'b') { acc = -1; rest = rest.substr(1); }
        else if (rest == "s") { acc = 1; rest.clear(); }
        // Sufixos de modo aceitos depois da nota: m, min, minor, maj, major.
        if (!(rest.empty() || rest == "m" || rest == "min" || rest == "minor" || rest == "maj" || rest == "major"))
            continue;
        found = (base[letter - 'A'] + acc + 12) % 12;
    }
    return found;
}

// Camada de pad de worship: toca o drone do tom escolhido em loop, troca de tom
// com crossfade suave e entra/sai com fade. Pode seguir a nota mais grave tocada.
class DronePad {
public:
    struct Params {
        float level = 0.8f;
        float crossfadeSec = 3.f;   // troca de tom
        float fadeSec = 4.f;        // entrada e saida (play/stop)
        float brightness = 1.f;     // 0..1 -> passa-baixas de ~400 Hz a aberto
        float lowCutHz = 80.f;      // tira graves para nao embolar com o baixo/piano
    };

    // Controle (qualquer thread).
    std::atomic<int> requestedKey{-1};   // 0..11
    std::atomic<bool> playing{false};
    std::atomic<bool> followBass{false}; // troca de tom pela nota mais grave (abaixo do ponto de divisao)
    std::atomic<int> splitNote{55};      // G3
    std::atomic<const DronePack*> pack{nullptr};

    // Estado (leitura pela UI).
    std::atomic<int> soundingKey{-1};
    std::atomic<float> outputLevel{0.f};

    void prepare(float sampleRate) {
        sr_ = sampleRate;
        for (auto& d : decks_) d = Deck{};
        lp1_[0] = lp1_[1] = lp2_[0] = lp2_[1] = hpY_[0] = hpY_[1] = hpX_[0] = hpX_[1] = 0.f;
    }

    void setParams(const Params& p) { p_ = p; }

    // Chamado pela thread de audio a cada nota tocada (modo "seguir o baixo").
    void onNote(int midiNote) {
        if (followBass.load(std::memory_order_relaxed) && midiNote < splitNote.load(std::memory_order_relaxed))
            requestedKey.store(midiNote % 12, std::memory_order_relaxed);
    }

    // Soma o pad em l/r. tuneRatio = afinacao global (A4/440).
    void render(float* l, float* r, int n, float tuneRatio) {
        if (sr_ <= 0.f) return;
        const DronePack* pk = pack.load(std::memory_order_acquire);
        const bool on = playing.load(std::memory_order_relaxed);
        const int key = requestedKey.load(std::memory_order_relaxed);

        // Novo tom (ou play): abre um deck novo e faz os outros sumirem.
        const DroneBuffer* buf = (pk && key >= 0 && key < 12) ? pk->keys[key].load(std::memory_order_acquire) : nullptr;
        if (on && buf && (key != currentKey_ || pk != currentPack_ || !anyRising())) {
            const bool first = !anyAudible();
            const float secs = first ? p_.fadeSec : p_.crossfadeSec;
            for (auto& d : decks_) if (d.buffer) d.setTarget(0.f, secs, sr_);
            Deck* fresh = freeDeck();
            fresh->buffer = buf;
            fresh->pos = startOffset(*buf);
            fresh->gain = 0.f;
            fresh->setTarget(1.f, secs, sr_);
            currentKey_ = key;
            currentPack_ = pk;
        } else if (!on && anyRising()) {
            for (auto& d : decks_) if (d.buffer) d.setTarget(0.f, p_.fadeSec, sr_);
            currentKey_ = -1;
        }

        // Filtros (2 polos passa-baixas + 1 polo passa-altas), coeficientes por bloco.
        const float cutoff = 400.f * std::pow(50.f, std::clamp(p_.brightness, 0.f, 1.f));  // 400 Hz .. 20 kHz
        const float lpA = 1.f - std::exp(-6.2831853f * std::min(cutoff, sr_ * 0.45f) / sr_);
        const float hpA = std::exp(-6.2831853f * std::clamp(p_.lowCutHz, 10.f, 1000.f) / sr_);
        const bool filterLp = p_.brightness < 0.999f;
        float peak = 0.f;

        for (int i = 0; i < n; ++i) {
            float sl = 0.f, sr = 0.f;
            for (auto& d : decks_) {
                if (!d.buffer) continue;
                d.gain += d.step;
                if ((d.step > 0.f && d.gain >= d.target) || (d.step < 0.f && d.gain <= d.target)) {
                    d.gain = d.target;
                    d.step = 0.f;
                }
                if (d.gain <= 0.f && d.target <= 0.f) { d = Deck{}; continue; }
                float a, b;
                d.read(a, b, tuneRatio * d.buffer->sampleRate / sr_);
                // Curva de potencia constante: na troca de tom o deck que entra (seno) e o que
                // sai (cosseno) somam a mesma energia, sem buraco no meio do crossfade.
                const float w = std::sin(d.gain * 1.5707963f);
                sl += a * w;
                sr += b * w;
            }
            float x[2] = {sl, sr};
            for (int c = 0; c < 2; ++c) {
                if (filterLp) {
                    lp1_[c] += lpA * (x[c] - lp1_[c]) + 1e-20f;
                    lp2_[c] += lpA * (lp1_[c] - lp2_[c]) + 1e-20f;
                    x[c] = lp2_[c];
                }
                hpY_[c] = hpA * (hpY_[c] + x[c] - hpX_[c]);
                hpX_[c] = x[c];
                x[c] = hpY_[c] * p_.level;
            }
            l[i] += x[0];
            r[i] += x[1];
            peak = std::max(peak, std::max(std::fabs(x[0]), std::fabs(x[1])));
        }
        outputLevel.store(peak, std::memory_order_relaxed);
        soundingKey.store(anyRising() ? currentKey_ : -1, std::memory_order_relaxed);
    }

    bool active() const { return anyAudible(); }

private:
    struct Deck {
        const DroneBuffer* buffer = nullptr;
        double pos = 0.0;
        float gain = 0.f, target = 0.f, step = 0.f;

        void setTarget(float t, float seconds, float sr) {
            target = t;
            const float frames = std::max(1.f, seconds * sr);
            step = (t - gain) / frames;
        }

        // Le uma amostra em loop: o fim do arquivo se mistura com o inicio (potencia constante),
        // entao qualquer arquivo de pad vira um loop sem emenda.
        void read(float& outL, float& outR, double rate) {
            const DroneBuffer& b = *buffer;
            const uint32_t frames = b.frames;
            const uint32_t xf = std::min<uint32_t>(frames / 4, static_cast<uint32_t>(4.f * b.sampleRate));
            const uint32_t loopLen = frames - xf;
            const double p = pos;
            sampleAt(p, outL, outR);
            if (p >= loopLen) {  // regiao de crossfade: mistura com o inicio do arquivo
                const float w = static_cast<float>((p - loopLen) / xf);
                float bl, br;
                sampleAt(p - loopLen, bl, br);
                const float ga = std::cos(w * 1.5707963f), gb = std::sin(w * 1.5707963f);
                outL = outL * ga + bl * gb;
                outR = outR * ga + br * gb;
            }
            pos += rate;
            if (pos >= frames - 1) pos -= loopLen;
        }

        void sampleAt(double p, float& l, float& r) const {
            const DroneBuffer& b = *buffer;
            const uint32_t i0 = std::min<uint32_t>(static_cast<uint32_t>(p), b.frames - 2);
            const float f = static_cast<float>(p - i0);
            const int16_t* s = b.data.data() + 2 * i0;
            l = (s[0] + f * (s[2] - s[0])) * (1.f / 32768.f);
            r = (s[1] + f * (s[3] - s[1])) * (1.f / 32768.f);
        }
    };

    bool anyAudible() const {
        for (const auto& d : decks_) if (d.buffer) return true;
        return false;
    }
    bool anyRising() const {
        for (const auto& d : decks_) if (d.buffer && d.target > 0.f) return true;
        return false;
    }
    Deck* freeDeck() {
        for (auto& d : decks_) if (!d.buffer) return &d;
        Deck* q = &decks_[0];  // todos ocupados: reaproveita o mais baixo
        for (auto& d : decks_) if (d.gain < q->gain) q = &d;
        return q;
    }
    // Cada troca de tom comeca num ponto diferente do arquivo, para nao soar repetitivo.
    double startOffset(const DroneBuffer& b) {
        seed_ = seed_ * 1664525u + 1013904223u;
        return (seed_ >> 8) % std::max<uint32_t>(1, b.frames / 2);
    }

    float sr_ = 0.f;
    Params p_;
    Deck decks_[4];
    int currentKey_ = -1;
    const DronePack* currentPack_ = nullptr;
    float lp1_[2] = {}, lp2_[2] = {}, hpY_[2] = {}, hpX_[2] = {};
    uint32_t seed_ = 2024u;
};
