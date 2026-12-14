#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>

#include "Effects.h"
#include "DronePad.h"
#include "SampleBank.h"

// Parametros compostos trocados entre a UI e a thread de audio: a UI grava com
// lock; a thread de audio so copia se conseguir o lock na hora (nunca espera).
template <typename T>
class ParamBox {
public:
    void set(const T& v) {
        std::lock_guard<std::mutex> lock(mutex_);
        value_ = v;
        version_.fetch_add(1, std::memory_order_release);
    }
    bool fetch(T& out, uint32_t& seen) {
        const uint32_t v = version_.load(std::memory_order_acquire);
        if (v == seen) return false;
        std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
        if (!lock.owns_lock()) return false;
        out = value_;
        seen = v;
        return true;
    }

private:
    std::mutex mutex_;
    T value_{};
    std::atomic<uint32_t> version_{1};
};

// Motor do piano. render() e handleMidi() rodam na thread de audio e nao
// alocam memoria nem esperam por locks. Os demais metodos podem ser chamados de
// qualquer thread.
class PianoEngine {
public:
    static constexpr int kPoolVoices = 128;
    static constexpr int kMaxActiveVoices = 72;
    static constexpr int kMaxActiveVoicesLight = 40;
    static constexpr int kBlock = 128;

    // Prepara para a taxa de amostragem do dispositivo (nunca durante render).
    void prepare(float sampleRate);

    void render(float* interleavedStereo, int frames);
    void handleMidi(uint8_t status, uint8_t d1, uint8_t d2);

    // Enfileira uma mensagem vinda de outra thread (UI); e aplicada no proximo bloco.
    bool postMidi(uint8_t status, uint8_t d1, uint8_t d2);

    // O dono do banco e externo. Depois de trocar, aguarde bankInUse() deixar
    // de apontar para o banco antigo antes de libera-lo.
    void setBank(const SampleBank* bank) { requestedBank_.store(bank); }
    const SampleBank* bankInUse() const { return bankInUse_.load(); }
    uint64_t renderCount() const { return renderCount_.load(); }

    // Parametros (thread-safe).
    std::atomic<float> volume{0.8f};        // 0..1.5
    std::atomic<float> reverbMix{0.2f};     // 0..1
    std::atomic<float> velocityCurve{1.f};  // expoente: <1 = toque leve, >1 = pesado
    std::atomic<float> tuneHz{440.f};       // afinacao de A4
    std::atomic<int> transpose{0};          // semitons
    std::atomic<bool> lightMode{false};     // CPU fraca: interpolacao linear e menos vozes

    // Camada de pad (drone por tom, toca junto com o piano) e efeitos. reverbMix e o envio do piano.
    std::atomic<float> pianoLevel{1.f};     // volume da camada de piano (0..1,5)
    std::atomic<float> padReverb{0.4f};     // envio de reverb do pad
    std::atomic<float> delayPiano{0.f};     // envio de delay do piano
    std::atomic<float> delayPad{0.f};       // envio de delay do pad
    DronePad& pad() { return pad_; }        // play/stop, tom, pacote, seguir o baixo (atomicos)
    void setPadParams(const DronePad::Params& p) { padParams_.set(p); }
    void setReverbParams(const AmbienceReverb::Params& p) { reverbParams_.set(p); }
    void setDelayParams(const StereoDelay::Params& p) { delayParams_.set(p); }

    // Estatisticas (leitura pela UI).
    std::atomic<int> activeVoices{0};
    std::atomic<float> outputPeak{0.f};     // pico da saida no ultimo bloco (medidor)

    // Teclas pressionadas (para o teclado na tela).
    bool keyHeld(int key) const {
        return (heldKeys_[key >> 6].load(std::memory_order_relaxed) >> (key & 63)) & 1u;
    }
    std::atomic<int> lastNote{-1};
    std::atomic<int> lastVelocity{0};
    std::atomic<uint32_t> midiEvents{0};
    std::atomic<bool> sustainDown{false};

    // Para o prefetch do streaming: sample e posicao de cada voz (atualizado a cada bloco).
    const Sample* streamState(int voice, uint32_t* frame) const {
        *frame = streamFrame_[voice].load(std::memory_order_relaxed);
        return streamSample_[voice].load(std::memory_order_acquire);
    }

private:
    enum class State : uint8_t { Idle, Playing, Releasing, Fading };

    struct Voice {
        State state = State::Idle;
        bool held = false;
        uint8_t midiKey = 0;
        uint8_t soundKey = 0;
        const Sample* sample = nullptr;
        double pos = 0.0;
        double inc = 1.0;
        float gain = 0.f;
        float env = 1.f;
        float coef = 1.f;
        float playCoef = 1.f;     // decaimento com a tecla presa (apos o hold)
        int32_t holdFrames = 0;
        uint32_t age = 0;
        bool isRelease = false;   // som de soltura da tecla (toca uma vez e termina)
        float velocity = 0.f;     // 0..1, para o volume do som de soltura
        uint64_t startFrame = 0;
    };

    void noteOn(int key, int velocity);
    void noteOff(int key);
    void setSustain(bool down);
    void allNotesOff(bool hard);
    void release(Voice& v, bool withNoise = false);
    void triggerReleaseNoise(const Voice& v);
    void fade(Voice& v, float seconds);
    Voice* allocateVoice();
    float decayCoef(float seconds) const;
    template <bool kCubic>
    void renderVoice(Voice& v, float* l, float* r, int n);
    void drainQueue();
    void syncBank();

    float sampleRate_ = 48000.f;
    Voice voices_[kPoolVoices];
    uint32_t ageCounter_ = 0;
    uint64_t frameCounter_ = 0;
    std::atomic<const Sample*> streamSample_[kPoolVoices] = {};
    std::atomic<uint32_t> streamFrame_[kPoolVoices] = {};
    bool sustain_ = false;
    bool softPedal_ = false;
    float channelVolume_ = 1.f;

    const SampleBank* bank_ = nullptr;
    std::atomic<const SampleBank*> requestedBank_{nullptr};
    std::atomic<const SampleBank*> bankInUse_{nullptr};
    std::atomic<uint64_t> renderCount_{0};

    void syncParams();

    AmbienceReverb reverb_;
    StereoDelay delay_;
    DronePad pad_;
    ParamBox<DronePad::Params> padParams_;
    std::atomic<uint64_t> heldKeys_[2] = {};
    ParamBox<AmbienceReverb::Params> reverbParams_;
    ParamBox<StereoDelay::Params> delayParams_;
    uint32_t padSeen_ = 0, reverbSeen_ = 0, delaySeen_ = 0;
    float padL_[kBlock], padR_[kBlock];
    float sendL_[kBlock], sendR_[kBlock];
    float delL_[kBlock], delR_[kBlock];
    float limiterGain_ = 1.f;
    float limiterRelease_ = 0.9999f;
    float mixL_[kBlock];
    float mixR_[kBlock];

    // Fila SPSC de mensagens MIDI vindas da UI.
    static constexpr uint32_t kQueueSize = 256;
    uint32_t queue_[kQueueSize];
    std::atomic<uint32_t> qHead_{0};
    std::atomic<uint32_t> qTail_{0};
};
