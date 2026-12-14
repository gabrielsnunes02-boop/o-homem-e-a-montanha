#include "SampleBank.h"

#include "DronePad.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>

#ifndef _WIN32
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#endif

#define STB_VORBIS_HEADER_ONLY
#include "../third_party/stb_vorbis.c"

namespace {

const char* const kNoteNames[SampleBank::kRegions] = {
    "A0", "C1", "Ds1", "Fs1", "A1", "C2", "Ds2", "Fs2", "A2", "C3",
    "Ds3", "Fs3", "A3", "C4", "Ds4", "Fs4", "A4", "C5", "Ds5", "Fs5",
    "A5", "C6", "Ds6", "Fs6", "A6", "C7", "Ds7", "Fs7", "A7", "C8"};

float measureLoudnessDb(const Sample& s) {
    const int16_t* src = s.head ? s.head : s.data;
    uint32_t n = std::min<uint32_t>(s.frames, static_cast<uint32_t>(s.sampleRate * 0.15f));
    if (s.head) n = std::min(n, s.headFrames);
    int peak = 1;
    for (uint32_t i = 0; i < n * 2; ++i) peak = std::max(peak, std::abs(static_cast<int>(src[i])));
    return 20.f * std::log10(peak / 32768.f);
}

}  // namespace

SampleBank::~SampleBank() {
    layers.clear();  // os samples apontam para o mapeamento: libera antes
#ifndef _WIN32
    if (mapping) munmap(mapping, mappingSize);
#endif
}

Sample::~Sample() {
    if (ownsData) std::free(data);
    std::free(head);
}

std::vector<std::pair<int, int>> SampleBank::layout(int numLayers) {
    if (numLayers >= 16) {  // faixas de velocity do SFZ original
        return {{1, 26}, {2, 34}, {3, 36}, {4, 43}, {5, 46}, {6, 50}, {7, 56}, {8, 64},
                {9, 72}, {10, 80}, {11, 88}, {12, 96}, {13, 104}, {14, 112}, {15, 120}, {16, 127}};
    }
    if (numLayers >= 8) {
        return {{1, 36}, {4, 46}, {6, 56}, {8, 72}, {10, 88}, {12, 104}, {14, 120}, {16, 127}};
    }
    return {{4, 50}, {8, 80}, {12, 108}, {16, 127}};
}

int SampleBank::regionForKey(int key) {
    const int r = static_cast<int>(std::lround((key - kFirstRoot) / 3.0));
    return std::clamp(r, 0, kRegions - 1);
}

std::string SampleBank::fileName(int region, int sourceLayer, const char* dir) {
    return std::string(dir) + "/" + kNoteNames[region] + "v" + std::to_string(sourceLayer) + ".ogg";
}

const Sample* SampleBank::find(int key, float velocity, float* gain) const {
    if (!zones.empty()) {
        // Zona que contem a tecla; fora do teclado mapeado, a mais proxima.
        const Zone* best = nullptr;
        int bestDist = 1 << 30;
        for (const Zone& z : zones) {
            if (velocity < z.loVel - 0.5f || velocity > z.hiVel + 0.5f) continue;
            const int dist = key < z.loKey ? z.loKey - key : (key > z.hiKey ? key - z.hiKey : 0);
            if (dist < bestDist) { bestDist = dist; best = &z; }
            if (dist == 0) break;
        }
        if (!best) return nullptr;
        const float v = velocity / 127.f;
        *gain = this->gain * v * v;  // amp_veltrack 100% do SFZ
        return best->sample;
    }
    if (layers.empty()) return nullptr;
    const int region = regionForKey(key);
    size_t i = 0;
    while (i + 1 < layers.size() && velocity > layers[i]->topVel) ++i;

    // Interpola a "loudness" alvo em dB entre a camada anterior e a atual,
    // assim nao ha degrau de volume ao cruzar o limite entre camadas.
    const Layer& cur = *layers[i];
    const float curDb = cur.samples[region].loudnessDb;
    const float prevTop = i > 0 ? static_cast<float>(layers[i - 1]->topVel) : 0.f;
    const float prevDb = i > 0 ? layers[i - 1]->samples[region].loudnessDb : curDb - 24.f;
    const float t = std::clamp((velocity - prevTop) / (cur.topVel - prevTop), 0.f, 1.f);
    const float targetDb = prevDb + t * (curDb - prevDb);
    const float gainDb = std::min(targetDb - curDb, 6.f);
    *gain = std::pow(10.f, gainDb / 20.f);
    return &cur.samples[region];
}

size_t SampleBank::bytes() const {
    size_t total = 0;
    for (const auto& l : layers)
        for (const auto& s : l->samples) total += s.frames * 2 * sizeof(int16_t);
    for (const auto& s : zoneSamples) total += s->frames * 2 * sizeof(int16_t);
    for (const auto& s : releaseSamples) total += s->frames * 2 * sizeof(int16_t);
    if (mapping) {
        // Streaming: so as cabecas ficam em RAM.
        total = 0;
        for (const auto& l : layers)
            for (const auto& s : l->samples) total += s.headFrames * 2 * sizeof(int16_t);
        for (const auto& s : releaseSamples) total += s->frames * 2 * sizeof(int16_t);
    }
    return total;
}

namespace {

// Sons de soltura das teclas (piano_full/relN.ogg, N = 1..88 para as teclas 21..108).
// Sao curtos e ficam inteiros em RAM.
void loadReleaseNoise(SampleBank& bank, const FileReader& reader) {
    std::vector<uint8_t> bytes;
    for (int n = 1; n <= 88; ++n) {
        const std::string name = "piano_full/rel" + std::to_string(n) + ".ogg";
        int ch = 0, rate = 0;
        short* pcm = nullptr;
        const int frames = reader(name, bytes)
                               ? stb_vorbis_decode_memory(bytes.data(), static_cast<int>(bytes.size()), &ch, &rate, &pcm)
                               : -1;
        if (frames <= 0 || ch != 2) { std::free(pcm); continue; }
        auto s = std::make_unique<Sample>();
        s->data = pcm;
        s->frames = static_cast<uint32_t>(frames);
        s->sampleRate = static_cast<float>(rate);
        s->rootKey = 20 + n;
        bank.releaseNoise[20 + n] = s.get();
        bank.releaseSamples.push_back(std::move(s));
    }
}

}  // namespace

std::unique_ptr<SampleBank> loadSampleBank(int numLayers, const FileReader& reader,
                                           std::atomic<float>* progress,
                                           const std::atomic<bool>* cancel,
                                           std::string* error) {
    // 16 camadas = piano completo (caudas longas), todo em RAM (usado no PC).
    const char* dir = numLayers >= 16 ? "piano_full" : "samples";
    auto bank = std::make_unique<SampleBank>();
    struct Job { Sample* sample; int region; int source; };
    std::vector<Job> jobs;
    for (const auto& [source, top] : SampleBank::layout(numLayers)) {
        auto layer = std::make_unique<SampleBank::Layer>();
        layer->source = source;
        layer->topVel = top;
        for (int r = 0; r < SampleBank::kRegions; ++r) jobs.push_back({&layer->samples[r], r, source});
        bank->layers.push_back(std::move(layer));
    }

    std::atomic<size_t> next{0};
    std::atomic<size_t> done{0};
    std::atomic<bool> failed{false};
    std::mutex errorMutex;
    std::mutex readMutex;  // o leitor (AAssetManager) e acessado de forma serializada

    auto worker = [&] {
        std::vector<uint8_t> bytes;
        for (;;) {
            const size_t idx = next.fetch_add(1);
            if (idx >= jobs.size() || failed.load() || (cancel && cancel->load())) return;
            const Job& job = jobs[idx];
            const std::string name = SampleBank::fileName(job.region, job.source, dir);
            bool ok;
            {
                std::lock_guard<std::mutex> lock(readMutex);
                ok = reader(name, bytes);
            }
            int channels = 0, rate = 0;
            short* pcm = nullptr;
            const int frames = ok ? stb_vorbis_decode_memory(bytes.data(), static_cast<int>(bytes.size()),
                                                            &channels, &rate, &pcm)
                                  : -1;
            if (frames <= 0 || channels != 2) {
                std::free(pcm);
                std::lock_guard<std::mutex> lock(errorMutex);
                if (error && !failed.load()) *error = "falha ao carregar " + name;
                failed = true;
                return;
            }
            Sample& s = *job.sample;
            s.data = pcm;
            s.frames = static_cast<uint32_t>(frames);
            s.sampleRate = static_cast<float>(rate);
            s.rootKey = SampleBank::kFirstRoot + 3 * job.region;
            s.loudnessDb = measureLoudnessDb(s);
            const size_t d = done.fetch_add(1) + 1;
            if (progress) progress->store(static_cast<float>(d) / jobs.size());
        }
    };

    const unsigned n = std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
    std::vector<std::thread> threads;
    for (unsigned i = 0; i < n; ++i) threads.emplace_back(worker);
    for (auto& t : threads) t.join();

    if (failed.load() || (cancel && cancel->load())) return nullptr;
    if (numLayers >= 16) loadReleaseNoise(*bank, reader);
    return bank;
}

bool decodeOggDrone(const std::vector<uint8_t>& bytes, DroneBuffer& out) {
    int channels = 0, rate = 0;
    short* pcm = nullptr;
    const int frames = stb_vorbis_decode_memory(bytes.data(), static_cast<int>(bytes.size()), &channels, &rate, &pcm);
    if (frames <= 0 || channels < 1) { std::free(pcm); return false; }
    out.frames = static_cast<uint32_t>(frames);
    out.sampleRate = static_cast<float>(rate);
    out.data.resize(static_cast<size_t>(frames) * 2);
    for (int i = 0; i < frames; ++i) {
        out.data[2 * i] = pcm[i * channels];
        out.data[2 * i + 1] = pcm[i * channels + (channels > 1 ? 1 : 0)];
    }
    std::free(pcm);
    return true;
}

std::unique_ptr<SampleBank> loadZoneBank(const std::string& dir, float gain, const FileReader& reader,
                                         std::atomic<float>* progress,
                                         const std::atomic<bool>* cancel,
                                         std::string* error) {
    std::vector<uint8_t> text;
    if (!reader(dir + "/regions.txt", text)) {
        if (error) *error = "mapa " + dir + "/regions.txt nao encontrado";
        return nullptr;
    }
    auto bank = std::make_unique<SampleBank>();
    bank->gain = gain;
    std::map<std::string, Sample*> byName;
    struct Pending { SampleBank::Zone zone; std::string file; };
    std::vector<Pending> pending;

    std::istringstream in(std::string(text.begin(), text.end()));
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream ls(line);
        std::string file;
        int lk, hk, lv, hv, root;
        uint32_t loopStart, loopEnd;
        float hold, decay, sustainPct, release;
        if (!(ls >> file >> lk >> hk >> lv >> hv >> root >> loopStart >> loopEnd >> hold >> decay >> sustainPct >> release))
            continue;
        if (!byName.count(file)) {
            auto s = std::make_unique<Sample>();
            s->rootKey = root;
            s->loopStart = loopStart;
            s->loopEnd = loopEnd > 0 ? loopEnd + 1 : 0;  // no SFZ/smpl o fim e inclusivo
            s->holdSec = hold;
            s->decaySec = decay;
            s->sustainLevel = std::clamp(sustainPct / 100.f, 1e-4f, 1.f);
            s->releaseSec = release;
            byName[file] = s.get();
            bank->zoneSamples.push_back(std::move(s));
        }
        pending.push_back({{lk, hk, lv, hv, byName[file]}, file});
    }
    if (pending.empty()) {
        if (error) *error = "mapa vazio em " + dir;
        return nullptr;
    }

    size_t done = 0;
    std::vector<uint8_t> bytes;
    for (auto& [name, sample] : byName) {
        if (cancel && cancel->load()) return nullptr;
        int channels = 0, rate = 0;
        short* pcm = nullptr;
        const int frames = reader(dir + "/" + name, bytes)
                               ? stb_vorbis_decode_memory(bytes.data(), static_cast<int>(bytes.size()),
                                                          &channels, &rate, &pcm)
                               : -1;
        if (frames <= 0 || channels != 2) {
            std::free(pcm);
            if (error) *error = "falha ao carregar " + dir + "/" + name;
            return nullptr;
        }
        sample->data = pcm;
        sample->frames = static_cast<uint32_t>(frames);
        sample->sampleRate = static_cast<float>(rate);
        sample->loudnessDb = measureLoudnessDb(*sample);
        // A interpolacao le ate 2 frames adiante: o loop precisa terminar antes do fim.
        if (sample->loopEnd + 3 > sample->frames || sample->loopEnd <= sample->loopStart + 4) {
            sample->loopEnd = 0;
        }
        if (progress) progress->store(static_cast<float>(++done) / byName.size());
    }
    for (auto& p : pending) bank->zones.push_back(p.zone);
    return bank;
}

#ifndef _WIN32
// ---------------------------------------------------------------------------
// Piano completo por streaming
// ---------------------------------------------------------------------------
namespace {

constexpr const char* kFullDir = "piano_full";
constexpr const char* kCacheData = "/piano_full.pcm";
constexpr const char* kCacheIndex = "/piano_full.idx";
constexpr const char* kCacheMagic = "SGPF2";
constexpr int kFullLayers = 16;
constexpr float kHeadSeconds = 0.3f;     // inicio de cada nota sempre em RAM

struct CacheEntry {
    int layer = 0;      // indice em layout(16)
    int region = 0;
    uint32_t frames = 0;
    uint64_t offset = 0;  // em frames estereo
};

std::vector<CacheEntry> fullPianoEntries() {
    std::vector<CacheEntry> e;
    for (int l = 0; l < kFullLayers; ++l)
        for (int r = 0; r < SampleBank::kRegions; ++r) e.push_back({l, r, 0, 0});
    return e;
}

bool readIndex(const std::string& dir, std::vector<CacheEntry>& out, uint64_t* totalFrames) {
    FILE* f = std::fopen((dir + kCacheIndex).c_str(), "r");
    if (!f) return false;
    char magic[16] = {0};
    unsigned long long total = 0;
    bool ok = std::fscanf(f, "%15s %llu", magic, &total) == 2 && std::string(magic) == kCacheMagic;
    out.clear();
    int l, r;
    unsigned long frames;
    unsigned long long off;
    while (ok && std::fscanf(f, "%d %d %lu %llu", &l, &r, &frames, &off) == 4)
        out.push_back({l, r, static_cast<uint32_t>(frames), off});
    std::fclose(f);
    if (totalFrames) *totalFrames = total;
    struct stat st{};
    return ok && out.size() == static_cast<size_t>(kFullLayers * SampleBank::kRegions) &&
           stat((dir + kCacheData).c_str(), &st) == 0 &&
           static_cast<uint64_t>(st.st_size) == total * 4;
}

std::string fullFileName(const CacheEntry& e) {
    return SampleBank::fileName(e.region, SampleBank::layout(kFullLayers)[e.layer].first, kFullDir);
}

}  // namespace

bool fullPianoCacheReady(const std::string& cacheDir) {
    std::vector<CacheEntry> entries;
    return readIndex(cacheDir, entries, nullptr);
}

uint64_t fullPianoCacheBytes(const FileReader& reader) {
    uint64_t total = 0;
    std::vector<uint8_t> bytes;
    for (const auto& e : fullPianoEntries()) {
        if (!reader(fullFileName(e), bytes)) return 0;
        int err = 0;
        stb_vorbis* v = stb_vorbis_open_memory(bytes.data(), static_cast<int>(bytes.size()), &err, nullptr);
        if (!v) return 0;
        total += stb_vorbis_stream_length_in_samples(v);
        stb_vorbis_close(v);
    }
    return total * 4;
}

void deleteFullPianoCache(const std::string& cacheDir) {
    unlink((cacheDir + kCacheIndex).c_str());
    unlink((cacheDir + kCacheData).c_str());
}

bool buildFullPianoCache(const std::string& cacheDir, const FileReader& reader,
                         std::atomic<float>* progress, const std::atomic<bool>* cancel,
                         std::string* error) {
    auto fail = [&](const std::string& msg) {
        if (error) *error = msg;
        deleteFullPianoCache(cacheDir);
        return false;
    };
    deleteFullPianoCache(cacheDir);

    // 1) Tamanho de cada sample (le so os cabecalhos do Ogg) para calcular os offsets.
    std::vector<CacheEntry> entries = fullPianoEntries();
    std::vector<uint8_t> bytes;
    uint64_t total = 0;
    for (auto& e : entries) {
        if (!reader(fullFileName(e), bytes)) return fail("faltando " + fullFileName(e));
        int err = 0;
        stb_vorbis* v = stb_vorbis_open_memory(bytes.data(), static_cast<int>(bytes.size()), &err, nullptr);
        if (!v) return fail("ogg invalido: " + fullFileName(e));
        e.frames = stb_vorbis_stream_length_in_samples(v);
        stb_vorbis_close(v);
        e.offset = total;
        total += e.frames;
    }

    // 2) Reserva o espaco de uma vez (falha cedo se o armazenamento estiver cheio).
    struct statvfs fs{};
    if (statvfs(cacheDir.c_str(), &fs) == 0 &&
        static_cast<uint64_t>(fs.f_bavail) * fs.f_frsize < total * 4 + (64u << 20))
        return fail("espaco insuficiente");
    const int fd = open((cacheDir + kCacheData).c_str(), O_CREAT | O_TRUNC | O_RDWR, 0600);
    if (fd < 0) return fail("nao foi possivel criar o cache");
    if (ftruncate(fd, static_cast<off_t>(total * 4)) != 0) { close(fd); return fail("espaco insuficiente"); }

    // 3) Decodifica em paralelo, cada thread grava no seu offset.
    std::atomic<size_t> next{0}, done{0};
    std::atomic<bool> failed{false};
    std::mutex readMutex;
    auto worker = [&] {
        std::vector<uint8_t> buf;
        for (;;) {
            const size_t i = next.fetch_add(1);
            if (i >= entries.size() || failed || (cancel && cancel->load())) return;
            const CacheEntry& e = entries[i];
            bool ok;
            {
                std::lock_guard<std::mutex> lock(readMutex);
                ok = reader(fullFileName(e), buf);
            }
            int ch = 0, rate = 0;
            short* pcm = nullptr;
            const int frames = ok ? stb_vorbis_decode_memory(buf.data(), static_cast<int>(buf.size()), &ch, &rate, &pcm) : -1;
            if (frames <= 0 || ch != 2) { std::free(pcm); failed = true; return; }
            const size_t n = std::min<size_t>(frames, e.frames) * 4;
            size_t written = 0;
            while (written < n) {
                const ssize_t w = pwrite(fd, reinterpret_cast<char*>(pcm) + written, n - written,
                                         static_cast<off_t>(e.offset * 4 + written));
                if (w <= 0) { failed = true; break; }
                written += static_cast<size_t>(w);
            }
            std::free(pcm);
            if (progress) progress->store(static_cast<float>(done.fetch_add(1) + 1) / entries.size());
        }
    };
    const unsigned n = std::clamp(std::thread::hardware_concurrency(), 1u, 4u);
    std::vector<std::thread> threads;
    for (unsigned i = 0; i < n; ++i) threads.emplace_back(worker);
    for (auto& t : threads) t.join();
    const bool synced = fsync(fd) == 0;
    close(fd);
    if (cancel && cancel->load()) return fail("cancelado");
    if (failed || !synced) return fail("falha ao gravar o cache (armazenamento cheio?)");

    // 4) O indice e gravado por ultimo: sem ele o cache nunca e considerado pronto.
    const std::string tmp = cacheDir + kCacheIndex + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "w");
    if (!f) return fail("nao foi possivel gravar o indice");
    std::fprintf(f, "%s %llu\n", kCacheMagic, static_cast<unsigned long long>(total));
    for (const auto& e : entries)
        std::fprintf(f, "%d %d %lu %llu\n", e.layer, e.region, static_cast<unsigned long>(e.frames),
                     static_cast<unsigned long long>(e.offset));
    const bool closed = std::fclose(f) == 0;
    if (!closed || std::rename(tmp.c_str(), (cacheDir + kCacheIndex).c_str()) != 0)
        return fail("nao foi possivel gravar o indice");
    return true;
}

std::unique_ptr<SampleBank> loadFullPianoBank(const std::string& cacheDir, const FileReader& reader,
                                              std::atomic<float>* progress,
                                              const std::atomic<bool>* cancel,
                                              std::string* error) {
    std::vector<CacheEntry> entries;
    uint64_t total = 0;
    if (!readIndex(cacheDir, entries, &total)) {
        if (error) *error = "cache do piano completo ausente";
        return nullptr;
    }
    const int fd = open((cacheDir + kCacheData).c_str(), O_RDONLY);
    if (fd < 0) { if (error) *error = "nao foi possivel abrir o cache"; return nullptr; }
    void* map = mmap(nullptr, total * 4, PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (map == MAP_FAILED) { if (error) *error = "mmap falhou"; return nullptr; }

    auto bank = std::make_unique<SampleBank>();
    bank->mapping = map;
    bank->mappingSize = total * 4;
    for (const auto& [source, top] : SampleBank::layout(kFullLayers)) {
        auto layer = std::make_unique<SampleBank::Layer>();
        layer->source = source;
        layer->topVel = top;
        bank->layers.push_back(std::move(layer));
    }
    auto* base = static_cast<int16_t*>(map);
    const uint32_t headMax = static_cast<uint32_t>(48000 * kHeadSeconds);
    size_t done = 0;
    for (const auto& e : entries) {
        if (cancel && cancel->load()) return nullptr;
        Sample& s = bank->layers[e.layer]->samples[e.region];
        s.data = base + e.offset * 2;
        s.ownsData = false;
        s.frames = e.frames;
        s.sampleRate = 48000.f;
        s.rootKey = SampleBank::kFirstRoot + 3 * e.region;
        s.headFrames = std::min(e.frames, headMax);
        s.head = static_cast<int16_t*>(std::malloc(s.headFrames * 4));
        if (!s.head) { if (error) *error = "sem memoria"; return nullptr; }
        std::memcpy(s.head, s.data, s.headFrames * 4);  // le do disco agora, nao durante o ataque
        s.loudnessDb = measureLoudnessDb(s);
        if (progress) progress->store(0.9f * ++done / entries.size());
    }

    loadReleaseNoise(*bank, reader);
    if (progress) progress->store(1.f);
    return bank;
}
#else
// No Windows (versao PC) o piano completo e carregado inteiro em RAM com
// loadSampleBank(16, ...); o cache por streaming nao e usado.
bool fullPianoCacheReady(const std::string&) { return false; }
uint64_t fullPianoCacheBytes(const FileReader&) { return 0; }
bool buildFullPianoCache(const std::string&, const FileReader&, std::atomic<float>*,
                         const std::atomic<bool>*, std::string* error) {
    if (error) *error = "streaming nao suportado nesta plataforma";
    return false;
}
std::unique_ptr<SampleBank> loadFullPianoBank(const std::string&, const FileReader&, std::atomic<float>*,
                                              const std::atomic<bool>*, std::string* error) {
    if (error) *error = "streaming nao suportado nesta plataforma";
    return nullptr;
}
void deleteFullPianoCache(const std::string&) {}
#endif
