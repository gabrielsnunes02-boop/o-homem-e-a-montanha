#include "PianoHost.h"

#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>

#include "../third_party/miniaudio.h"

namespace {

int64_t nowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string narrow(const wchar_t* w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

void CALLBACK midiInProc(HMIDIIN, UINT msg, DWORD_PTR instance, DWORD_PTR param1, DWORD_PTR) {
    if (msg != MIM_DATA) return;
    const uint8_t status = param1 & 0xFF;
    if (status < 0x80 || status >= 0xF0) return;  // so mensagens de canal (sem clock/SysEx)
    auto* host = reinterpret_cast<PianoHost*>(instance);
    const uint8_t d1 = (param1 >> 8) & 0x7F, d2 = (param1 >> 16) & 0x7F;
    host->sendMidi(status, d1, d2);
    if (host->onMidi) host->onMidi(status, d1, d2);
}

void audioCallback(ma_device* device, void* out, const void*, ma_uint32 frames) {
    static_cast<PianoHost*>(device->pUserData)->onAudio(static_cast<float*>(out), frames);
}

}  // namespace

struct PianoHost::Audio {
    ma_context context{};
    bool contextOk = false;
    ma_device device{};
    bool deviceOk = false;
    bool exclusive = false;
    std::string error;
};

PianoHost::PianoHost(std::string assetsDir) : assetsDir_(std::move(assetsDir)), audio_(std::make_unique<Audio>()) {
    audio_->contextOk = ma_context_init(nullptr, 0, nullptr, &audio_->context) == MA_SUCCESS;
}

PianoHost::~PianoHost() {
    cancelLoad_ = true;
    cancelPad_ = true;
    if (loader_.joinable()) loader_.join();
    if (padLoader_.joinable()) padLoader_.join();
    engine.pad().pack = nullptr;
    closeMidi();
    stopAudio();
    if (audio_->contextOk) ma_context_uninit(&audio_->context);
}

// ---------------------------------------------------------------------------
// Audio
// ---------------------------------------------------------------------------

std::vector<std::string> PianoHost::outputDevices() {
    std::vector<std::string> names;
    if (!audio_->contextOk) return names;
    ma_device_info* playback = nullptr;
    ma_uint32 count = 0;
    if (ma_context_get_devices(&audio_->context, &playback, &count, nullptr, nullptr) != MA_SUCCESS) return names;
    for (ma_uint32 i = 0; i < count; ++i) names.push_back(playback[i].name);
    return names;
}

bool PianoHost::startAudio(const std::string& deviceName, bool exclusive, int bufferMs) {
    std::lock_guard<std::mutex> lock(audioMutex_);
    Audio& a = *audio_;
    if (a.deviceOk) { ma_device_uninit(&a.device); a.deviceOk = false; }
    a.error.clear();
    if (!a.contextOk) { a.error = "nenhum sistema de áudio disponível"; return false; }

    ma_device_id id{};
    bool haveId = false;
    ma_device_info* playback = nullptr;
    ma_uint32 count = 0;
    if (!deviceName.empty() &&
        ma_context_get_devices(&a.context, &playback, &count, nullptr, nullptr) == MA_SUCCESS) {
        for (ma_uint32 i = 0; i < count; ++i)
            if (deviceName == playback[i].name) { id = playback[i].id; haveId = true; break; }
    }

    auto tryOpen = [&](bool excl) {
        ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
        cfg.playback.pDeviceID = haveId ? &id : nullptr;
        cfg.playback.format = ma_format_f32;
        cfg.playback.channels = 2;
        cfg.playback.shareMode = excl ? ma_share_mode_exclusive : ma_share_mode_shared;
        cfg.sampleRate = 0;  // taxa nativa do dispositivo: sem conversao extra
        cfg.performanceProfile = ma_performance_profile_low_latency;
        cfg.periodSizeInMilliseconds = static_cast<ma_uint32>(std::clamp(bufferMs, 1, 50));
        cfg.periods = 2;
        cfg.noPreSilencedOutputBuffer = MA_TRUE;  // o motor sempre escreve o buffer inteiro
        cfg.noClip = MA_TRUE;                     // o motor ja tem limitador
        cfg.dataCallback = audioCallback;
        cfg.pUserData = this;
        return ma_device_init(&a.context, &cfg, &a.device) == MA_SUCCESS;
    };

    a.exclusive = exclusive;
    bool ok = tryOpen(exclusive);
    if (!ok && exclusive) {
        a.error = "modo exclusivo indisponível neste dispositivo; usando o compartilhado";
        a.exclusive = false;
        ok = tryOpen(false);
    }
    if (!ok) { a.error = "não foi possível abrir a saída de áudio"; return false; }
    a.deviceOk = true;

    engine.prepare(static_cast<float>(a.device.sampleRate));
    lastCallbackNs_ = windowStartNs_ = windowMaxNs_ = 0;
    gapTenthMs_ = 0;
    if (ma_device_start(&a.device) != MA_SUCCESS) {
        ma_device_uninit(&a.device);
        a.deviceOk = false;
        a.error = "não foi possível iniciar a saída de áudio";
        return false;
    }
    return true;
}

void PianoHost::stopAudio() {
    std::lock_guard<std::mutex> lock(audioMutex_);
    if (audio_->deviceOk) {
        ma_device_uninit(&audio_->device);
        audio_->deviceOk = false;
    }
}

AudioStats PianoHost::audioStats() {
    std::lock_guard<std::mutex> lock(audioMutex_);
    AudioStats s;
    const Audio& a = *audio_;
    s.error = a.error;
    if (!a.deviceOk) return s;
    s.running = true;
    s.exclusive = a.exclusive;
    s.sampleRate = static_cast<int>(a.device.sampleRate);
    s.periodFrames = static_cast<int>(a.device.playback.internalPeriodSizeInFrames);
    s.periods = static_cast<int>(a.device.playback.internalPeriods);
    s.callbackGapMs = gapTenthMs_.load() / 10.f;
    s.backend = ma_get_backend_name(a.context.backend);
    s.deviceName = a.device.playback.name;
    return s;
}

void PianoHost::onAudio(float* out, uint32_t frames) {
    const int64_t now = nowNs();
    if (lastCallbackNs_ > 0) windowMaxNs_ = std::max(windowMaxNs_, now - lastCallbackNs_);
    lastCallbackNs_ = now;
    if (now - windowStartNs_ > 1000000000LL) {
        if (windowStartNs_ > 0) gapTenthMs_ = static_cast<int>(windowMaxNs_ / 100000);
        windowStartNs_ = now;
        windowMaxNs_ = 0;
    }
    const float rate = static_cast<float>(audio_->device.sampleRate);
    if (beforeRender) beforeRender(frames, rate);
    engine.render(out, static_cast<int>(frames));
    if (afterRender) afterRender(out, frames, rate);
}

void PianoHost::waitForCallbacks() {
    const uint64_t start = engine.renderCount();
    for (int i = 0; i < 150 && engine.renderCount() < start + 2; ++i) Sleep(2);
}

// ---------------------------------------------------------------------------
// MIDI (winmm)
// ---------------------------------------------------------------------------

void PianoHost::sendMidi(uint8_t status, uint8_t d1, uint8_t d2) {
    std::lock_guard<std::mutex> lock(midiSendMutex_);
    engine.postMidi(status, d1, d2);
}

void PianoHost::closeMidi() {
    std::lock_guard<std::mutex> lock(midiMutex_);
    for (void* h : midiHandles_) {
        if (!h) continue;
        auto in = static_cast<HMIDIIN>(h);
        midiInStop(in);
        midiInReset(in);
        midiInClose(in);
    }
    midiHandles_.clear();
    midiNames_.clear();
}

void PianoHost::scanMidi() {
    std::vector<std::string> names;
    const UINT n = midiInGetNumDevs();
    for (UINT i = 0; i < n; ++i) {
        MIDIINCAPSW caps{};
        names.push_back(midiInGetDevCapsW(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR ? narrow(caps.szPname) : "?");
    }
    auto open = [this](UINT i) -> void* {
        HMIDIIN in = nullptr;
        if (midiInOpen(&in, i, reinterpret_cast<DWORD_PTR>(&midiInProc), reinterpret_cast<DWORD_PTR>(this),
                       CALLBACK_FUNCTION) != MMSYSERR_NOERROR)
            return nullptr;
        if (midiInStart(in) != MMSYSERR_NOERROR) { midiInClose(in); return nullptr; }
        return in;
    };
    {
        std::lock_guard<std::mutex> lock(midiMutex_);
        if (names == midiNames_) {
            // Nada mudou: so tenta de novo as entradas que estavam em uso por outro programa.
            for (UINT i = 0; i < midiHandles_.size(); ++i)
                if (!midiHandles_[i]) midiHandles_[i] = open(i);
            return;
        }
    }
    // Teclado conectado ou removido: os indices do winmm mudam, entao reabre tudo.
    closeMidi();
    std::lock_guard<std::mutex> lock(midiMutex_);
    for (UINT i = 0; i < n; ++i) midiHandles_.push_back(open(i));
    midiNames_ = names;
    sendMidi(0xB0, 123, 0);  // solta notas que possam ter ficado presas
}

std::vector<std::string> PianoHost::midiInputs() {
    std::lock_guard<std::mutex> lock(midiMutex_);
    std::vector<std::string> r;
    for (size_t i = 0; i < midiNames_.size() && i < midiHandles_.size(); ++i)
        if (midiHandles_[i]) r.push_back(midiNames_[i]);
    return r;
}

std::vector<std::string> PianoHost::midiBusy() {
    std::lock_guard<std::mutex> lock(midiMutex_);
    std::vector<std::string> r;
    for (size_t i = 0; i < midiNames_.size() && i < midiHandles_.size(); ++i)
        if (!midiHandles_[i]) r.push_back(midiNames_[i]);
    return r;
}

// ---------------------------------------------------------------------------
// Timbres
// ---------------------------------------------------------------------------

bool PianoHost::readAsset(const std::string& name, std::vector<uint8_t>& out) const {
    std::ifstream f(assetsDir_ + "/" + name, std::ios::binary);
    if (!f) return false;
    f.seekg(0, std::ios::end);
    out.resize(static_cast<size_t>(f.tellg()));
    f.seekg(0);
    return static_cast<bool>(f.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size())));
}

void PianoHost::loadInstrument(Instrument instrument, int pianoLayers) {
    cancelLoad_ = true;
    if (loader_.joinable()) loader_.join();
    cancelLoad_ = false;
    loadState_ = 1;
    loadProgress_ = 0.f;
    loader_ = std::thread([this, instrument, pianoLayers] {
        // Libera o timbre atual antes, para nao ter os dois na memoria ao mesmo tempo.
        engine.setBank(nullptr);
        waitForCallbacks();
        {
            std::lock_guard<std::mutex> lock(bankMutex_);
            bank_.reset();
            bankBytes_ = 0;
        }
        FileReader reader = [this](const std::string& name, std::vector<uint8_t>& out) { return readAsset(name, out); };
        std::string err;
        std::unique_ptr<SampleBank> bank;
        switch (instrument) {
            case Instrument::Rhodes:
                bank = loadZoneBank("rhodes", 1.4f, reader, &loadProgress_, &cancelLoad_, &err);
                break;
            case Instrument::PianoFull:
                bank = loadSampleBank(16, reader, &loadProgress_, &cancelLoad_, &err);
                break;
            default:
                bank = loadSampleBank(pianoLayers, reader, &loadProgress_, &cancelLoad_, &err);
                break;
        }
        if (!bank) {
            loadState_ = cancelLoad_ ? 0 : 3;
            return;
        }
        std::lock_guard<std::mutex> lock(bankMutex_);
        bank_ = std::move(bank);
        bankBytes_ = static_cast<long long>(bank_->bytes());
        engine.setBank(bank_.get());
        loadState_ = 2;
    });
}

// ---------------------------------------------------------------------------
// Pacotes de pad
// ---------------------------------------------------------------------------

namespace {

namespace fs = std::filesystem;

bool isAudioFile(const fs::path& p) {
    std::wstring ext = p.extension().wstring();
    for (auto& c : ext) c = static_cast<wchar_t>(towlower(c));
    return ext == L".wav" || ext == L".mp3" || ext == L".flac" || ext == L".ogg";
}

PadPackInfo scanFolder(const fs::path& folder, bool bundled) {
    PadPackInfo info;
    info.folder = folder.wstring();
    info.bundled = bundled;
    info.id = narrow(folder.filename().wstring().c_str());
    info.name = info.id;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(folder, ec)) {
        if (!entry.is_regular_file() || !isAudioFile(entry.path())) continue;
        const int key = keyFromFileName(narrow(entry.path().filename().wstring().c_str()));
        if (key >= 0 && info.files[key].empty()) info.files[key] = entry.path().wstring();
    }
    // Nome bonito do pacote embutido (pack.txt).
    std::ifstream meta((folder / L"pack.txt").wstring().c_str());
    for (std::string line; std::getline(meta, line);)
        if (line.rfind("nome=", 0) == 0) info.name = line.substr(5);
    for (const auto& f : info.files) info.keysFound += !f.empty();
    return info;
}

// Decodifica um arquivo de pad (OGG pelo stb_vorbis; WAV/MP3/FLAC pelo miniaudio),
// no maximo 150 s (pacotes comerciais costumam ter varios minutos por tom).
bool decodePadFile(const std::wstring& path, DroneBuffer& out) {
    std::wstring ext = fs::path(path).extension().wstring();
    for (auto& c : ext) c = static_cast<wchar_t>(towlower(c));
    if (ext == L".ogg") {
        std::ifstream f(path.c_str(), std::ios::binary);
        if (!f) return false;
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), {});
        return decodeOggDrone(bytes, out);
    }
    ma_decoder_config cfg = ma_decoder_config_init(ma_format_s16, 2, 0);
    ma_decoder dec;
    if (ma_decoder_init_file_w(path.c_str(), &cfg, &dec) != MA_SUCCESS) return false;
    out.sampleRate = static_cast<float>(dec.outputSampleRate);
    const ma_uint64 maxFrames = static_cast<ma_uint64>(150.0 * dec.outputSampleRate);
    out.data.clear();
    std::vector<int16_t> chunk(2 * 16384);
    ma_uint64 total = 0;
    while (total < maxFrames) {
        ma_uint64 got = 0;
        if (ma_decoder_read_pcm_frames(&dec, chunk.data(), 16384, &got) != MA_SUCCESS || got == 0) break;
        out.data.insert(out.data.end(), chunk.begin(), chunk.begin() + static_cast<long>(2 * got));
        total += got;
    }
    ma_decoder_uninit(&dec);
    out.frames = static_cast<uint32_t>(total);
    return out.frames > out.sampleRate;  // pelo menos 1 s
}

}  // namespace

void PianoHost::scanPadPacks(const std::vector<std::wstring>& importedFolders) {
    std::vector<PadPackInfo> list;
    std::error_code ec;
    std::vector<fs::path> bundled;
    for (const auto& entry : fs::directory_iterator(fs::u8path(assetsDir_) / "pads", ec))
        if (entry.is_directory()) bundled.push_back(entry.path());
    std::sort(bundled.begin(), bundled.end());
    for (const auto& p : bundled) {
        PadPackInfo info = scanFolder(p, true);
        if (info.keysFound > 0) list.push_back(std::move(info));
    }
    for (const auto& folder : importedFolders) {
        PadPackInfo info = scanFolder(fs::path(folder), false);
        if (info.keysFound > 0) list.push_back(std::move(info));
    }
    std::lock_guard<std::mutex> lock(padMutex_);
    packs_ = std::move(list);
}

std::vector<PadPackInfo> PianoHost::padPacks() {
    std::lock_guard<std::mutex> lock(padMutex_);
    return packs_;
}

int PianoHost::importPadFolder(const std::wstring& folder, std::string* message) {
    PadPackInfo info = scanFolder(fs::path(folder), false);
    if (info.keysFound == 0) {
        if (message) *message = "Nenhum arquivo de pad com o tom no nome (ex.: \"Pad C#.wav\") nessa pasta.";
        return -1;
    }
    std::string missing;
    static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    for (int k = 0; k < 12; ++k)
        if (info.files[k].empty()) missing += std::string(missing.empty() ? "" : ", ") + names[k];
    if (message)
        *message = "Importado: " + info.name + " (" + std::to_string(info.keysFound) + " de 12 tons" +
                   (missing.empty() ? ")" : "; faltam " + missing + ")");
    std::lock_guard<std::mutex> lock(padMutex_);
    for (size_t i = 0; i < packs_.size(); ++i)
        if (packs_[i].folder == info.folder) { packs_[i] = info; return static_cast<int>(i); }
    packs_.push_back(std::move(info));
    return static_cast<int>(packs_.size()) - 1;
}

void PianoHost::selectPadPack(int index, int firstKey) {
    PadPackInfo info;
    {
        std::lock_guard<std::mutex> lock(padMutex_);
        if (index < 0 || index >= static_cast<int>(packs_.size())) return;
        info = packs_[index];
    }
    cancelPad_ = true;
    if (padLoader_.joinable()) padLoader_.join();
    cancelPad_ = false;
    padIndex_ = index;
    padKeysLoaded_ = 0;
    auto pack = std::make_unique<DronePack>();
    pack->name = info.name;
    DronePack* raw = pack.get();
    {
        std::lock_guard<std::mutex> lock(padMutex_);
        // O pacote anterior continua vivo ate o fade dele terminar (ver tick()).
        if (pack_) retiredPacks_.emplace_back(std::move(pack_), GetTickCount());
        pack_ = std::move(pack);
    }
    engine.pad().pack.store(raw, std::memory_order_release);
    padLoader_ = std::thread([this, raw, info, firstKey] {
        const int start = (firstKey >= 0 && firstKey < 12) ? firstKey : 0;
        for (int n = 0; n < 12 && !cancelPad_; ++n) {
            const int k = (start + n) % 12;  // o tom atual primeiro: ja toca enquanto o resto carrega
            if (info.files[k].empty()) continue;
            auto buf = std::make_unique<DroneBuffer>();
            if (!decodePadFile(info.files[k], *buf)) continue;
            raw->owned[k] = std::move(buf);
            raw->keys[k].store(raw->owned[k].get(), std::memory_order_release);
            ++padKeysLoaded_;
        }
    });
}

void PianoHost::tick() {
    std::lock_guard<std::mutex> lock(padMutex_);
    const unsigned long now = GetTickCount();
    // 25 s > fade mais longo possivel: o motor ja nao toca nada desses pacotes.
    retiredPacks_.erase(std::remove_if(retiredPacks_.begin(), retiredPacks_.end(),
                                       [now](const auto& p) { return now - p.second > 25000; }),
                        retiredPacks_.end());
}
