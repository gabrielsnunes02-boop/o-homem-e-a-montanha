#include "Settings.h"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace {

namespace fs = std::filesystem;
using KV = std::map<std::string, std::string>;

fs::path appDir() {
    wchar_t base[MAX_PATH] = {0};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, base))) return fs::path(L".");
    fs::path dir = fs::path(base) / L"PianoMIDI";
    std::error_code ec;
    fs::create_directories(dir / L"presets", ec);
    return dir;
}

std::string toUtf8(const std::wstring& w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring fromUtf8(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n > 0 ? n - 1 : 0, L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    return w;
}

KV readKv(const fs::path& path, std::vector<std::string>* folders = nullptr) {
    KV kv;
    std::ifstream f(path.wstring().c_str());
    for (std::string line; std::getline(f, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "padFolder" && folders) folders->push_back(v);
        else kv[k] = v;
    }
    return kv;
}

void getI(const KV& kv, const char* k, int& v) { auto it = kv.find(k); if (it != kv.end()) v = std::atoi(it->second.c_str()); }
void getF(const KV& kv, const char* k, float& v) { auto it = kv.find(k); if (it != kv.end()) v = static_cast<float>(std::atof(it->second.c_str())); }
void getB(const KV& kv, const char* k, bool& v) { auto it = kv.find(k); if (it != kv.end()) v = it->second == "1"; }
void getS(const KV& kv, const char* k, std::string& v) { auto it = kv.find(k); if (it != kv.end()) v = it->second; }

void readSound(const KV& kv, Sound& s) {
    getI(kv, "instrument", s.instrument);
    getI(kv, "layers", s.layers);
    getF(kv, "pianoLevel", s.pianoLevel);
    getF(kv, "reverb", s.reverb);
    getF(kv, "delayPiano", s.delayPiano);
    getI(kv, "curve", s.curve);
    getI(kv, "transpose", s.transpose);
    getF(kv, "tuneHz", s.tuneHz);
    getS(kv, "padPack", s.padPack);
    getI(kv, "padKey", s.padKey);
    getB(kv, "padFollow", s.padFollow);
    getI(kv, "padSplit", s.padSplit);
    getF(kv, "padLevel", s.pad.level);
    getF(kv, "padCrossfade", s.pad.crossfadeSec);
    getF(kv, "padFade", s.pad.fadeSec);
    getF(kv, "padBrightness", s.pad.brightness);
    getF(kv, "padLowCut", s.pad.lowCutHz);
    getF(kv, "padReverb", s.padReverb);
    getF(kv, "padDelay", s.padDelay);
    getI(kv, "reverbType", s.reverbType);
    getF(kv, "revDecay", s.rev.decaySec);
    getF(kv, "revPreDelay", s.rev.preDelayMs);
    getF(kv, "revSize", s.rev.size);
    getF(kv, "revDamping", s.rev.damping);
    getF(kv, "revModulation", s.rev.modulation);
    getF(kv, "revShimmer", s.rev.shimmer);
    getF(kv, "revLowCut", s.rev.lowCutHz);
    getF(kv, "delayMs", s.dly.timeMs);
    getF(kv, "delayFeedback", s.dly.feedback);
    getF(kv, "delayTone", s.dly.tone);
    s.instrument = std::clamp(s.instrument, 0, 2);
    s.layers = s.layers >= 8 ? 8 : 4;
    s.curve = std::clamp(s.curve, 0, 4);
    s.padKey = std::clamp(s.padKey, 0, 11);
    s.reverbType = std::clamp(s.reverbType, 0, AmbienceReverb::kNumPresets - 1);
}

void writeSound(std::ostream& f, const Sound& s) {
    f << "instrument=" << s.instrument << "\nlayers=" << s.layers << "\npianoLevel=" << s.pianoLevel
      << "\nreverb=" << s.reverb << "\ndelayPiano=" << s.delayPiano << "\ncurve=" << s.curve
      << "\ntranspose=" << s.transpose << "\ntuneHz=" << s.tuneHz << "\npadPack=" << s.padPack
      << "\npadKey=" << s.padKey << "\npadFollow=" << (s.padFollow ? 1 : 0) << "\npadSplit=" << s.padSplit
      << "\npadLevel=" << s.pad.level << "\npadCrossfade=" << s.pad.crossfadeSec << "\npadFade=" << s.pad.fadeSec
      << "\npadBrightness=" << s.pad.brightness << "\npadLowCut=" << s.pad.lowCutHz
      << "\npadReverb=" << s.padReverb << "\npadDelay=" << s.padDelay << "\nreverbType=" << s.reverbType
      << "\nrevDecay=" << s.rev.decaySec << "\nrevPreDelay=" << s.rev.preDelayMs << "\nrevSize=" << s.rev.size
      << "\nrevDamping=" << s.rev.damping << "\nrevModulation=" << s.rev.modulation
      << "\nrevShimmer=" << s.rev.shimmer << "\nrevLowCut=" << s.rev.lowCutHz << "\ndelayMs=" << s.dly.timeMs
      << "\ndelayFeedback=" << s.dly.feedback << "\ndelayTone=" << s.dly.tone << "\n";
}

std::vector<Preset> factoryPresets() {
    std::vector<Preset> list;
    auto add = [&](const char* name, auto&& edit) {
        Preset p;
        p.name = name;
        p.factory = true;
        edit(p.sound);
        list.push_back(p);
    };
    add("Piano Solo", [](Sound&) {});
    add("Worship Ambient", [](Sound& s) {
        s.reverb = 0.35f;
        s.delayPiano = 0.12f;
        s.dly = {625.f, 0.3f, 0.4f};  // 1/8 pontuada a 72 bpm
        s.padPack = "Orgao Ambiente";
        s.padFollow = true;
        s.pad = {0.9f, 3.f, 4.f, 0.85f, 90.f};
        s.padReverb = 0.3f;
        s.reverbType = AmbienceReverb::WorshipAmbient;
        s.rev = AmbienceReverb::preset(AmbienceReverb::WorshipAmbient);
    });
    add("Shimmer Worship", [](Sound& s) {
        s.reverb = 0.3f;
        s.padPack = "Shimmer Cristal";
        s.padFollow = true;
        s.pad = {0.8f, 4.f, 5.f, 1.f, 120.f};
        s.padReverb = 0.35f;
        s.reverbType = AmbienceReverb::Shimmer;
        s.rev = AmbienceReverb::preset(AmbienceReverb::Shimmer);
    });
    add("Rhodes Ambient", [](Sound& s) {
        s.instrument = 1;
        s.reverb = 0.3f;
        s.delayPiano = 0.2f;
        s.dly = {625.f, 0.35f, 0.35f};
        s.padPack = "Salterio Etereo";
        s.pad = {0.6f, 3.f, 4.f, 0.7f, 120.f};
        s.reverbType = AmbienceReverb::Cathedral;
        s.rev = AmbienceReverb::preset(AmbienceReverb::Cathedral);
    });
    add("Piano Completo + Pad", [](Sound& s) {
        s.instrument = 2;
        s.reverb = 0.25f;
        s.padPack = "Orgao Ambiente";
        s.padFollow = true;
        s.pad = {0.6f, 3.f, 4.f, 0.75f, 100.f};
        s.reverbType = AmbienceReverb::Hall;
        s.rev = AmbienceReverb::preset(AmbienceReverb::Hall);
    });
    return list;
}

fs::path presetPath(const std::string& name) {
    std::wstring safe = fromUtf8(name);
    for (auto& c : safe)
        if (wcschr(L"\\/:*?\"<>|", c)) c = L'_';
    return appDir() / L"presets" / (safe + L".ini");
}

}  // namespace

Settings loadSettings() {
    Settings s;
    std::vector<std::string> folders;
    const KV kv = readKv(appDir() / L"config.ini", &folders);
    readSound(kv, s.sound);
    getS(kv, "presetName", s.presetName);
    getF(kv, "volume", s.volume);
    getS(kv, "device", s.device);
    getB(kv, "exclusive", s.exclusive);
    getI(kv, "bufferMs", s.bufferMs);
    getB(kv, "lightMode", s.lightMode);
    getB(kv, "pcKeyboard", s.pcKeyboard);
    getI(kv, "bpm", s.bpm);
    for (const auto& f : folders) s.padFolders.push_back(fromUtf8(f));
    return s;
}

void saveSettings(const Settings& s) {
    std::ofstream f((appDir() / L"config.ini").wstring().c_str());
    writeSound(f, s.sound);
    f << "presetName=" << s.presetName << "\nvolume=" << s.volume << "\ndevice=" << s.device
      << "\nexclusive=" << (s.exclusive ? 1 : 0) << "\nbufferMs=" << s.bufferMs
      << "\nlightMode=" << (s.lightMode ? 1 : 0) << "\npcKeyboard=" << (s.pcKeyboard ? 1 : 0)
      << "\nbpm=" << s.bpm << "\n";
    for (const auto& folder : s.padFolders) f << "padFolder=" << toUtf8(folder) << "\n";
}

std::vector<Preset> listPresets() {
    std::vector<Preset> list = factoryPresets();
    std::error_code ec;
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(appDir() / L"presets", ec))
        if (e.path().extension() == L".ini") files.push_back(e.path());
    std::sort(files.begin(), files.end());
    for (const auto& path : files) {
        Preset p;
        p.name = toUtf8(path.stem().wstring());
        readSound(readKv(path), p.sound);
        list.push_back(p);
    }
    return list;
}

bool saveUserPreset(const std::string& name, const Sound& sound) {
    if (name.empty()) return false;
    std::ofstream f(presetPath(name).wstring().c_str());
    writeSound(f, sound);
    return static_cast<bool>(f);
}

bool deleteUserPreset(const std::string& name) {
    std::error_code ec;
    return fs::remove(presetPath(name), ec);
}
