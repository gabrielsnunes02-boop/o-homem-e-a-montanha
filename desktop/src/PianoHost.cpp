#include "PianoHost.h"

#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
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
    reinterpret_cast<PianoHost*>(instance)->sendMidi(status, (param1 >> 8) & 0x7F, (param1 >> 16) & 0x7F);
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
    if (loader_.joinable()) loader_.join();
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
    engine.render(out, static_cast<int>(frames));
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
    {
        std::lock_guard<std::mutex> lock(midiMutex_);
        if (names == midiNames_) return;  // nada mudou
    }
    // Teclado conectado ou removido: os indices do winmm mudam, entao reabre tudo.
    closeMidi();
    std::lock_guard<std::mutex> lock(midiMutex_);
    for (UINT i = 0; i < n; ++i) {
        HMIDIIN in = nullptr;
        if (midiInOpen(&in, i, reinterpret_cast<DWORD_PTR>(&midiInProc), reinterpret_cast<DWORD_PTR>(this),
                       CALLBACK_FUNCTION) != MMSYSERR_NOERROR)
            continue;
        midiInStart(in);
        midiHandles_.push_back(in);
    }
    midiNames_ = names;
    sendMidi(0xB0, 123, 0);  // solta notas que possam ter ficado presas
}

std::vector<std::string> PianoHost::midiInputs() {
    std::lock_guard<std::mutex> lock(midiMutex_);
    return midiNames_;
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
