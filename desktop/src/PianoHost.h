#pragma once

// Versao PC (Windows): hospeda o mesmo motor do app Android, com saida de
// audio pelo miniaudio (WASAPI) e entrada MIDI pelo winmm.

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <array>
#include <vector>

#include "../../app/src/main/cpp/engine/PianoEngine.h"

// Um pacote de pad (embutido ou importado de uma pasta do usuario).
struct PadPackInfo {
    std::string id;    // nome da pasta (os presets guardam este)
    std::string name;  // nome de exibicao
    std::wstring folder;
    bool bundled = false;
    std::array<std::wstring, 12> files;  // vazio = tom nao encontrado
    int keysFound = 0;
};

struct AudioStats {
    bool running = false;
    bool exclusive = false;
    int sampleRate = 0;
    int periodFrames = 0;
    int periods = 0;
    float callbackGapMs = 0.f;  // maior intervalo entre callbacks no ultimo segundo
    std::string backend;
    std::string deviceName;
    std::string error;
};

class PianoHost {
public:
    enum class Instrument { Piano = 0, Rhodes = 1, PianoFull = 2 };

    explicit PianoHost(std::string assetsDir);
    ~PianoHost();

    PianoEngine engine;

    // Ganchos opcionais (usados pelo Partitura MIDI); defina antes de startAudio/scanMidi.
    std::function<void(uint8_t, uint8_t, uint8_t)> onMidi;       // thread do winmm
    std::function<void(uint32_t, float)> beforeRender;            // thread de audio
    std::function<void(float*, uint32_t, float)> afterRender;     // thread de audio

    // Audio
    std::vector<std::string> outputDevices();
    // device: nome do dispositivo ("" = padrao do sistema).
    bool startAudio(const std::string& device, bool exclusive, int bufferMs);
    void stopAudio();
    AudioStats audioStats();

    // MIDI: abre todas as entradas; chame periodicamente para detectar teclados conectados.
    void scanMidi();
    std::vector<std::string> midiInputs();
    std::vector<std::string> midiBusy();  // conectados, mas que o Windows nao deixou abrir (em uso por outro programa)

    // Thread-safe (UI, callbacks do winmm).
    void sendMidi(uint8_t status, uint8_t d1, uint8_t d2);

    // Carrega o timbre numa thread; so o timbre ativo fica na memoria.
    void loadInstrument(Instrument instrument, int pianoLayers);
    int loadState() const { return loadState_.load(); }  // 0 ocioso, 1 carregando, 2 pronto, 3 erro
    float loadProgress() const { return loadProgress_.load(); }
    double bankMb() const { return bankBytes_.load() / 1e6; }

    // Pacotes de pad: os embutidos (assets/pads) + pastas importadas.
    void scanPadPacks(const std::vector<std::wstring>& importedFolders);
    std::vector<PadPackInfo> padPacks();
    // Le uma pasta de pads; retorna o indice do pacote ou -1 (message explica).
    int importPadFolder(const std::wstring& folder, std::string* message);
    // Carrega o pacote (o tom 'firstKey' primeiro) e o entrega ao motor.
    void selectPadPack(int index, int firstKey);
    int padPackIndex() const { return padIndex_.load(); }
    int padKeysLoaded() const { return padKeysLoaded_.load(); }
    void tick();  // libera pacotes antigos depois que o fade deles terminou

    // Usado pelo callback de audio (interno).
    void onAudio(float* out, uint32_t frames);

private:
    bool readAsset(const std::string& name, std::vector<uint8_t>& out) const;
    void waitForCallbacks();
    void closeMidi();

    std::string assetsDir_;

    struct Audio;
    std::unique_ptr<Audio> audio_;
    std::mutex audioMutex_;

    std::mutex midiSendMutex_;  // a fila do motor aceita um produtor por vez
    std::mutex midiMutex_;
    std::vector<void*> midiHandles_;  // HMIDIIN por entrada; nullptr = nao abriu
    std::vector<std::string> midiNames_;

    std::thread loader_;
    std::atomic<bool> cancelLoad_{false};
    std::atomic<int> loadState_{0};
    std::atomic<float> loadProgress_{0.f};
    std::atomic<long long> bankBytes_{0};
    std::mutex bankMutex_;
    std::unique_ptr<SampleBank> bank_;

    std::mutex padMutex_;
    std::vector<PadPackInfo> packs_;
    std::thread padLoader_;
    std::atomic<bool> cancelPad_{false};
    std::atomic<int> padIndex_{-1};
    std::atomic<int> padKeysLoaded_{0};
    std::unique_ptr<DronePack> pack_;
    std::vector<std::pair<std::unique_ptr<DronePack>, unsigned long>> retiredPacks_;

    // Medicao do intervalo real entre callbacks.
    int64_t lastCallbackNs_ = 0;
    int64_t windowStartNs_ = 0;
    int64_t windowMaxNs_ = 0;
    std::atomic<int> gapTenthMs_{0};
};
