#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// Um sample decodificado (int16 estereo intercalado).
struct Sample {
    Sample() = default;
    ~Sample();
    Sample(const Sample&) = delete;
    Sample& operator=(const Sample&) = delete;

    int16_t* data = nullptr;  // alocado pelo stb_vorbis (malloc) ou mapeado do cache (streaming)
    uint32_t frames = 0;
    bool ownsData = true;     // false: 'data' aponta para o arquivo mapeado (mmap)

    // Streaming: copia em RAM do inicio do sample, para o ataque nunca esperar o disco.
    int16_t* head = nullptr;
    uint32_t headFrames = 0;
    float sampleRate = 48000.f;
    int rootKey = 60;
    float loudnessDb = -20.f;  // pico do ataque, usado para suavizar a curva de velocity

    // Instrumentos com loop (Rhodes). loopEnd == 0: sem loop (toca ate o fim).
    uint32_t loopStart = 0;
    uint32_t loopEnd = 0;     // exclusivo
    float holdSec = 0.f;      // tempo em volume maximo antes do decaimento
    float decaySec = 0.f;     // 0 = sem decaimento enquanto a tecla esta presa
    float sustainLevel = 1.f; // nivel alvo do decaimento (0..1)
    float releaseSec = -1.f;  // <0: abafador do piano (depende da nota)
};

// Conjunto de samples: 30 regioes (de A0 a C8 em tercas menores) x N camadas.
class SampleBank {
public:
    static constexpr int kRegions = 30;
    static constexpr int kFirstRoot = 21;  // A0

    SampleBank() = default;
    ~SampleBank();
    SampleBank(const SampleBank&) = delete;
    SampleBank& operator=(const SampleBank&) = delete;

    struct Layer {
        int source;  // numero da camada no Salamander (v1..v16)
        int topVel;  // maior velocity atendida por esta camada
        std::array<Sample, kRegions> samples;
    };

    // Camadas usadas em cada modo de qualidade (4 ou 8 camadas).
    static std::vector<std::pair<int, int>> layout(int numLayers);

    static int regionForKey(int key);
    static std::string fileName(int region, int sourceLayer, const char* dir = "samples");

    // Escolhe o sample para (tecla, velocity) e devolve o ganho linear que
    // deixa a dinamica continua entre camadas vizinhas.
    const Sample* find(int key, float velocity, float* gain) const;

    // Instrumento por zonas (mapa SFZ). Se houver zonas, find() usa elas.
    struct Zone {
        int loKey, hiKey, loVel, hiVel;
        const Sample* sample;
    };

    std::vector<std::unique_ptr<Layer>> layers;
    std::vector<Zone> zones;
    std::vector<std::unique_ptr<Sample>> zoneSamples;
    float gain = 1.f;  // ajuste de volume do instrumento inteiro

    // Sons de soltura das teclas (abafador voltando a corda), por tecla MIDI.
    std::array<const Sample*, 128> releaseNoise{};
    std::vector<std::unique_ptr<Sample>> releaseSamples;

    // Arquivo de cache mapeado (piano completo por streaming).
    void* mapping = nullptr;
    size_t mappingSize = 0;

    size_t bytes() const;  // RAM ocupada (o trecho mapeado nao conta)
};

using FileReader = std::function<bool(const std::string& name, std::vector<uint8_t>& out)>;

// Decodifica todos os samples em paralelo. 'progress' vai de 0 a 1.
// Retorna nullptr em caso de erro ou cancelamento.
std::unique_ptr<SampleBank> loadSampleBank(int numLayers, const FileReader& reader,
                                           std::atomic<float>* progress,
                                           const std::atomic<bool>* cancel,
                                           std::string* error);

// Piano completo (16 camadas, caudas longas) lido por streaming de um cache
// descompactado em 'cacheDir'. O cache e criado na primeira vez a partir de
// 'piano_full/*.ogg' (demora e ocupa fullPianoCacheBytes() no armazenamento).
bool fullPianoCacheReady(const std::string& cacheDir);
uint64_t fullPianoCacheBytes(const FileReader& reader);
bool buildFullPianoCache(const std::string& cacheDir, const FileReader& reader,
                         std::atomic<float>* progress, const std::atomic<bool>* cancel,
                         std::string* error);
std::unique_ptr<SampleBank> loadFullPianoBank(const std::string& cacheDir, const FileReader& reader,
                                              std::atomic<float>* progress,
                                              const std::atomic<bool>* cancel,
                                              std::string* error);
void deleteFullPianoCache(const std::string& cacheDir);

struct DroneBuffer;
// Decodifica um Ogg Vorbis (pacotes de pad embutidos) num DroneBuffer estereo.
bool decodeOggDrone(const std::vector<uint8_t>& bytes, DroneBuffer& out);

// Carrega um instrumento por zonas a partir de '<dir>/regions.txt'.
std::unique_ptr<SampleBank> loadZoneBank(const std::string& dir, float gain, const FileReader& reader,
                                         std::atomic<float>* progress,
                                         const std::atomic<bool>* cancel,
                                         std::string* error);
