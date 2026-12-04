// Piano MIDI para Windows: mesma engine do app Android, interface em Dear ImGui (Direct3D 11).

#include <windows.h>
#include <d3d11.h>
#include <shlobj.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "../third_party/imgui/imgui.h"
#include "../third_party/imgui/imgui_impl_dx11.h"
#include "../third_party/imgui/imgui_impl_win32.h"
#include "PianoHost.h"

namespace {

// ---------------------------------------------------------------------------
// Configuracoes (salvas em %APPDATA%\PianoMIDI\config.ini)
// ---------------------------------------------------------------------------

struct VelocityCurve { const char* label; float exponent; };
const VelocityCurve kCurves[] = {
    {"Muito leve", 0.5f}, {"Leve", 0.75f}, {"Normal", 1.0f}, {"Pesado", 1.35f}, {"Muito pesado", 1.8f}};
const char* const kInstruments[] = {"Piano de cauda", "Rhodes", "Piano completo"};
const int kBufferMs[] = {2, 3, 5, 10, 20};

struct Settings {
    int instrument = 0;
    int layers = 8;  // no PC sobra RAM: 8 camadas por padrao
    float volume = 0.8f;
    float reverb = 0.2f;
    int curve = 2;
    int transpose = 0;
    float tuneHz = 440.f;
    std::string device;
    bool exclusive = false;
    int bufferMs = 5;
    bool lightMode = false;
    bool pcKeyboard = true;

    // Camada 2: pad
    bool padEnabled = false;
    PadSynth::Params pad = PadSynth::preset(PadSynth::WarmPad);
    float padReverb = 0.6f;
    float padDelay = 0.25f;

    // Efeitos (s.reverb acima e o envio de reverb do piano)
    int reverbType = AmbienceReverb::Hall;
    AmbienceReverb::Params rev = AmbienceReverb::preset(AmbienceReverb::Hall);
    float delayPiano = 0.f;
    StereoDelay::Params dly;
};

const char* const kReverbNames[] = {"Sala", "Hall", "Catedral", "Plate", "Worship Ambient", "Shimmer"};
const char* const kPadNames[] = {"Warm Pad", "Ambient Pad", "Soft Pad"};

std::wstring configPath() {
    wchar_t base[MAX_PATH] = {0};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, base))) return L"config.ini";
    std::wstring dir = std::wstring(base) + L"\\PianoMIDI";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\config.ini";
}

Settings loadSettings() {
    Settings s;
    std::ifstream f(configPath().c_str());
    std::map<std::string, std::string> kv;
    for (std::string line; std::getline(f, line);) {
        const auto eq = line.find('=');
        if (eq != std::string::npos) kv[line.substr(0, eq)] = line.substr(eq + 1);
    }
    auto getI = [&](const char* k, int& v) { if (kv.count(k)) v = std::atoi(kv[k].c_str()); };
    auto getF = [&](const char* k, float& v) { if (kv.count(k)) v = static_cast<float>(std::atof(kv[k].c_str())); };
    auto getB = [&](const char* k, bool& v) { if (kv.count(k)) v = kv[k] == "1"; };
    getI("instrument", s.instrument);
    getI("layers", s.layers);
    getF("volume", s.volume);
    getF("reverb", s.reverb);
    getI("curve", s.curve);
    getI("transpose", s.transpose);
    getF("tuneHz", s.tuneHz);
    if (kv.count("device")) s.device = kv["device"];
    getB("exclusive", s.exclusive);
    getI("bufferMs", s.bufferMs);
    getB("lightMode", s.lightMode);
    getB("pcKeyboard", s.pcKeyboard);
    getB("padEnabled", s.padEnabled);
    getI("padPreset", s.pad.preset);
    getF("padLevel", s.pad.level);
    getF("padAttack", s.pad.attack);
    getF("padRelease", s.pad.release);
    getF("padBrightness", s.pad.brightness);
    getF("padResonance", s.pad.resonance);
    getF("padDetune", s.pad.detune);
    getF("padSub", s.pad.sub);
    getI("padOctave", s.pad.octave);
    getF("padMovement", s.pad.movement);
    getF("padVelocity", s.pad.velocitySens);
    getF("padReverb", s.padReverb);
    getF("padDelay", s.padDelay);
    getI("reverbType", s.reverbType);
    getF("revDecay", s.rev.decaySec);
    getF("revPreDelay", s.rev.preDelayMs);
    getF("revSize", s.rev.size);
    getF("revDamping", s.rev.damping);
    getF("revModulation", s.rev.modulation);
    getF("revShimmer", s.rev.shimmer);
    getF("revLowCut", s.rev.lowCutHz);
    getF("delayPiano", s.delayPiano);
    getF("delayMs", s.dly.timeMs);
    getF("delayFeedback", s.dly.feedback);
    getF("delayTone", s.dly.tone);
    s.pad.preset = std::clamp(s.pad.preset, 0, PadSynth::kNumPresets - 1);
    s.pad.octave = std::clamp(s.pad.octave, -1, 1);
    s.reverbType = std::clamp(s.reverbType, 0, AmbienceReverb::kNumPresets - 1);
    s.instrument = std::clamp(s.instrument, 0, 2);
    s.curve = std::clamp(s.curve, 0, 4);
    s.layers = s.layers >= 8 ? 8 : 4;
    return s;
}

void saveSettings(const Settings& s) {
    std::ofstream f(configPath().c_str());
    f << "instrument=" << s.instrument << "\nlayers=" << s.layers << "\nvolume=" << s.volume
      << "\nreverb=" << s.reverb << "\ncurve=" << s.curve << "\ntranspose=" << s.transpose
      << "\ntuneHz=" << s.tuneHz << "\ndevice=" << s.device << "\nexclusive=" << (s.exclusive ? 1 : 0)
      << "\nbufferMs=" << s.bufferMs << "\nlightMode=" << (s.lightMode ? 1 : 0)
      << "\npcKeyboard=" << (s.pcKeyboard ? 1 : 0) << "\npadEnabled=" << (s.padEnabled ? 1 : 0)
      << "\npadPreset=" << s.pad.preset << "\npadLevel=" << s.pad.level << "\npadAttack=" << s.pad.attack
      << "\npadRelease=" << s.pad.release << "\npadBrightness=" << s.pad.brightness
      << "\npadResonance=" << s.pad.resonance << "\npadDetune=" << s.pad.detune << "\npadSub=" << s.pad.sub
      << "\npadOctave=" << s.pad.octave << "\npadMovement=" << s.pad.movement
      << "\npadVelocity=" << s.pad.velocitySens << "\npadReverb=" << s.padReverb << "\npadDelay=" << s.padDelay
      << "\nreverbType=" << s.reverbType << "\nrevDecay=" << s.rev.decaySec << "\nrevPreDelay=" << s.rev.preDelayMs
      << "\nrevSize=" << s.rev.size << "\nrevDamping=" << s.rev.damping << "\nrevModulation=" << s.rev.modulation
      << "\nrevShimmer=" << s.rev.shimmer << "\nrevLowCut=" << s.rev.lowCutHz << "\ndelayPiano=" << s.delayPiano
      << "\ndelayMs=" << s.dly.timeMs << "\ndelayFeedback=" << s.dly.feedback << "\ndelayTone=" << s.dly.tone << "\n";
}

void applyParams(PianoHost& host, const Settings& s) {
    PianoEngine& e = host.engine;
    e.volume = s.volume;
    e.reverbMix = s.reverb;
    e.velocityCurve = kCurves[s.curve].exponent;
    e.transpose = s.transpose;
    e.tuneHz = s.tuneHz;
    e.lightMode = s.lightMode;
    e.padEnabled = s.padEnabled;
    e.padReverb = s.padReverb;
    e.delayPiano = s.delayPiano;
    e.delayPad = s.padDelay;
    e.setPadParams(s.pad);
    e.setReverbParams(s.rev);
    e.setDelayParams(s.dly);
}

std::string noteName(int n) {
    static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    if (n < 0) return "-";
    return std::string(names[n % 12]) + std::to_string(n / 12 - 1);
}

// Teclado do computador como piano: linha A S D F... = teclas brancas a partir de C4.
struct KeyMap { ImGuiKey key; int note; };
const KeyMap kPcKeys[] = {
    {ImGuiKey_A, 60}, {ImGuiKey_W, 61}, {ImGuiKey_S, 62}, {ImGuiKey_E, 63}, {ImGuiKey_D, 64},
    {ImGuiKey_F, 65}, {ImGuiKey_T, 66}, {ImGuiKey_G, 67}, {ImGuiKey_Y, 68}, {ImGuiKey_H, 69},
    {ImGuiKey_U, 70}, {ImGuiKey_J, 71}, {ImGuiKey_K, 72}, {ImGuiKey_O, 73}, {ImGuiKey_L, 74},
    {ImGuiKey_P, 75}, {ImGuiKey_Semicolon, 76}};

// ---------------------------------------------------------------------------
// Direct3D 11 (baseado no exemplo oficial do Dear ImGui)
// ---------------------------------------------------------------------------

ID3D11Device* gDevice = nullptr;
ID3D11DeviceContext* gContext = nullptr;
IDXGISwapChain* gSwapChain = nullptr;
ID3D11RenderTargetView* gTarget = nullptr;
UINT gResizeW = 0, gResizeH = 0;

void createTarget() {
    ID3D11Texture2D* back = nullptr;
    gSwapChain->GetBuffer(0, IID_PPV_ARGS(&back));
    gDevice->CreateRenderTargetView(back, nullptr, &gTarget);
    back->Release();
}

void releaseTarget() {
    if (gTarget) { gTarget->Release(); gTarget = nullptr; }
}

bool createDevice(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL got;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
                                               D3D11_SDK_VERSION, &sd, &gSwapChain, &gDevice, &got, &gContext);
    if (hr == DXGI_ERROR_UNSUPPORTED)  // sem GPU: renderizador por software
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2,
                                           D3D11_SDK_VERSION, &sd, &gSwapChain, &gDevice, &got, &gContext);
    if (hr != S_OK) return false;
    createTarget();
    return true;
}

void releaseDevice() {
    releaseTarget();
    if (gSwapChain) gSwapChain->Release();
    if (gContext) gContext->Release();
    if (gDevice) gDevice->Release();
}

}  // namespace

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

static LRESULT WINAPI wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return true;
    switch (msg) {
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED) { gResizeW = LOWORD(lp); gResizeH = HIWORD(lp); }
            return 0;
        case WM_SYSCOMMAND:
            if ((wp & 0xfff0) == SC_KEYMENU) return 0;
            break;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// Autoteste sem interface (usado no CI num Windows real): abre o audio, procura
// teclados MIDI, carrega os tres timbres e confere se cada um gera som.
// Resultado em selftest.log ao lado do .exe; codigo de saida 0 = tudo certo.
static FILE* gSelfTestLog = nullptr;

// Em caso de crash no autoteste, registra o endereco (relativo ao .exe) para o CI traduzir com addr2line.
static LONG WINAPI selfTestCrash(EXCEPTION_POINTERS* e) {
    if (gSelfTestLog) {
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const auto addr = reinterpret_cast<uintptr_t>(e->ExceptionRecord->ExceptionAddress);
        std::fprintf(gSelfTestLog, "CRASH codigo=0x%08lx endereco=0x%llx (0x%llx relativo ao exe)\n",
                     static_cast<unsigned long>(e->ExceptionRecord->ExceptionCode),
                     static_cast<unsigned long long>(addr), static_cast<unsigned long long>(addr - base));
        if (e->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION)
            std::fprintf(gSelfTestLog, "acesso invalido (%s) em 0x%llx\n",
                         e->ExceptionRecord->ExceptionInformation[0] ? "escrita" : "leitura",
                         static_cast<unsigned long long>(e->ExceptionRecord->ExceptionInformation[1]));
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

static int runSelfTest(const std::string& assets, const std::wstring& dir) {
    FILE* log = _wfopen((dir + L"\\selftest.log").c_str(), L"w");
    if (!log) return 2;
    setvbuf(log, nullptr, _IONBF, 0);  // cada linha vai direto para o disco
    gSelfTestLog = log;
    SetUnhandledExceptionFilter(selfTestCrash);
    int failures = 0;
    PianoHost host(assets);
    std::fprintf(log, "assets: %s\n", assets.c_str());

    const auto devices = host.outputDevices();
    const bool audioOk = host.startAudio("", false, 5);
    Sleep(500);
    const AudioStats a = host.audioStats();
    std::fprintf(log, "dispositivos de saida: %zu\n", devices.size());
    for (const auto& d : devices) std::fprintf(log, "  - %s\n", d.c_str());
    std::fprintf(log, "audio: %s | %s %d Hz, periodo %d x %d, bloco real %.1f ms %s\n", audioOk ? "aberto" : "nao abriu",
                 a.backend.c_str(), a.sampleRate, a.periodFrames, a.periods, a.callbackGapMs, a.error.c_str());
    host.scanMidi();
    std::fprintf(log, "entradas MIDI: %zu\n", host.midiInputs().size());
    host.stopAudio();  // daqui em diante o teste renderiza direto, sem placa de som

    host.engine.prepare(48000.f);
    const char* names[] = {"Piano de cauda (4 camadas)", "Rhodes", "Piano completo (16 camadas)"};
    std::vector<float> buf(2 * 480);
    for (int inst = 0; inst < 3; ++inst) {
        const DWORD t0 = GetTickCount();
        std::fprintf(log, "carregando %s...\n", names[inst]);
        host.loadInstrument(static_cast<PianoHost::Instrument>(inst), 4);
        while (host.loadState() == 1 && GetTickCount() - t0 < 180000) Sleep(50);
        if (host.loadState() != 2) {
            std::fprintf(log, "FALHOU: %s nao carregou\n", names[inst]);
            ++failures;
            continue;
        }
        const double secs = (GetTickCount() - t0) / 1000.0;
        std::fprintf(log, "tocando %s...\n", names[inst]);
        // O motor so adota o timbre novo no inicio de um bloco de audio (como no callback real).
        host.engine.render(buf.data(), 480);
        for (int n : {36, 60, 64, 67, 84}) host.engine.handleMidi(0x90, n, 100);
        float peak = 0.f;
        bool finite = true;
        for (int b = 0; b < 100; ++b) {
            host.engine.render(buf.data(), 480);
            for (float x : buf) { finite &= std::isfinite(x); peak = std::max(peak, std::fabs(x)); }
        }
        host.engine.handleMidi(0xB0, 120, 0);
        for (int b = 0; b < 20; ++b) host.engine.render(buf.data(), 480);
        const bool ok = finite && peak > 0.01f && peak <= 1.f;
        std::fprintf(log, "%s: %s | %.0f MB de RAM, carregado em %.1f s, pico %.3f\n", ok ? "OK" : "FALHOU",
                     names[inst], host.bankMb(), secs, peak);
        failures += !ok;
    }
    // Camada de pad + reverb Shimmer + delay (o ultimo timbre carregado continua ativo).
    {
        std::fprintf(log, "tocando piano + pad + shimmer + delay...\n");
        host.engine.padEnabled = true;
        host.engine.setPadParams(PadSynth::preset(PadSynth::AmbientPad));
        host.engine.setReverbParams(AmbienceReverb::preset(AmbienceReverb::Shimmer));
        host.engine.setDelayParams(StereoDelay::Params{});
        host.engine.delayPiano = 0.3f;
        host.engine.render(buf.data(), 480);
        for (int n : {48, 60, 64, 67}) host.engine.handleMidi(0x90, n, 90);
        float peak = 0.f;
        bool finite = true;
        for (int b = 0; b < 400; ++b) {  // 4 s
            host.engine.render(buf.data(), 480);
            for (float x : buf) { finite &= std::isfinite(x); peak = std::max(peak, std::fabs(x)); }
        }
        const int padVoices = host.engine.padVoices.load();
        const bool ok = finite && peak > 0.01f && peak <= 1.f && padVoices == 4;
        std::fprintf(log, "%s: pad + efeitos | %d vozes de pad, pico %.3f\n", ok ? "OK" : "FALHOU", padVoices, peak);
        failures += !ok;
    }
    std::fprintf(log, "encerrando...\n");
    return failures;  // o resultado final e escrito depois que o host e destruido
}

static int runSelfTestMain(const std::string& assets, const std::wstring& dir) {
    const int failures = runSelfTest(assets, dir);
    if (failures == 2 && !gSelfTestLog) return 2;
    std::fprintf(gSelfTestLog, "RESULTADO: %s\n", failures ? "FALHOU" : "OK");
    std::fclose(gSelfTestLog);
    return failures ? 1 : 0;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    // Pasta "assets" ao lado do .exe.
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring dir(exe);
    dir = dir.substr(0, dir.find_last_of(L"\\/"));
    char assets[MAX_PATH * 3];
    WideCharToMultiByte(CP_UTF8, 0, (dir + L"\\assets").c_str(), -1, assets, sizeof(assets), nullptr, nullptr);
    if (wcsstr(GetCommandLineW(), L"--selftest")) return runSelfTestMain(assets, dir);

    timeBeginPeriod(1);
    ImGui_ImplWin32_EnableDpiAwareness();
    const float dpi = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY));

    WNDCLASSEXW wc{sizeof(wc), CS_CLASSDC, wndProc, 0, 0, inst, LoadIconW(inst, L"APPICON"),
                   LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, L"PianoMIDI", nullptr};
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowW(wc.lpszClassName, L"Piano MIDI", WS_OVERLAPPEDWINDOW, 100, 60,
                              static_cast<int>(600 * dpi), static_cast<int>(900 * dpi), nullptr, nullptr, inst, nullptr);
    if (!createDevice(hwnd)) {
        releaseDevice();
        MessageBoxW(nullptr, L"Não foi possível iniciar o Direct3D 11.", L"Piano MIDI", MB_ICONERROR);
        return 1;
    }
    ShowWindow(hwnd, SW_SHOWDEFAULT);
    UpdateWindow(hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    // Fonte do Windows com acentos; se faltar, usa a padrao do ImGui.
    if (GetFileAttributesW(L"C:\\Windows\\Fonts\\segoeui.ttf") != INVALID_FILE_ATTRIBUTES)
        io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 18.f * dpi, nullptr,
                                     io.Fonts->GetGlyphRangesDefault());
    else
        io.FontGlobalScale = dpi;
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.ScaleAllSizes(dpi);
    style.FrameRounding = style.GrabRounding = 6.f * dpi;
    const ImVec4 amber(1.f, 0.70f, 0.f, 1.f);
    style.Colors[ImGuiCol_SliderGrab] = amber;
    style.Colors[ImGuiCol_SliderGrabActive] = amber;
    style.Colors[ImGuiCol_CheckMark] = amber;
    style.Colors[ImGuiCol_Header] = ImVec4(1.f, 0.70f, 0.f, 0.35f);
    style.Colors[ImGuiCol_HeaderHovered] = ImVec4(1.f, 0.70f, 0.f, 0.5f);
    style.Colors[ImGuiCol_Button] = ImVec4(0.22f, 0.22f, 0.25f, 1.f);
    style.Colors[ImGuiCol_WindowBg] = ImVec4(0.07f, 0.07f, 0.07f, 1.f);
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(gDevice, gContext);

    Settings s = loadSettings();
    PianoHost host(assets);
    applyParams(host, s);
    host.startAudio(s.device, s.exclusive, s.bufferMs);
    host.loadInstrument(static_cast<PianoHost::Instrument>(s.instrument), s.layers);
    host.scanMidi();
    std::vector<std::string> devices = host.outputDevices();
    DWORD lastScan = GetTickCount();
    bool dirty = false;
    bool pcKeyDown[sizeof(kPcKeys) / sizeof(kPcKeys[0])] = {};

    bool done = false;
    while (!done) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) done = true;
        }
        if (done) break;
        if (gResizeW && gResizeH) {
            releaseTarget();
            gSwapChain->ResizeBuffers(0, gResizeW, gResizeH, DXGI_FORMAT_UNKNOWN, 0);
            gResizeW = gResizeH = 0;
            createTarget();
        }
        if (GetTickCount() - lastScan > 2000) {  // detecta teclado conectado/removido
            host.scanMidi();
            lastScan = GetTickCount();
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("##main", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);
        const ImVec4 gray(0.6f, 0.6f, 0.6f, 1.f), green(0.3f, 0.75f, 0.35f, 1.f), red(0.9f, 0.45f, 0.45f, 1.f);
        ImGui::PushStyleColor(ImGuiCol_Text, amber);
        ImGui::SetWindowFontScale(1.5f);
        ImGui::Text("Piano MIDI");
        ImGui::SetWindowFontScale(1.f);
        ImGui::PopStyleColor();

        // ---- Status ----
        const AudioStats a = host.audioStats();
        const auto midi = host.midiInputs();
        ImGui::SeparatorText("Status");
        if (midi.empty()) {
            ImGui::TextColored(red, "Nenhum teclado MIDI. Conecte via USB.");
        } else {
            std::string list;
            for (const auto& m : midi) list += (list.empty() ? "" : ", ") + m;
            ImGui::TextColored(green, "Teclado: %s", list.c_str());
        }
        switch (host.loadState()) {
            case 1:
                ImGui::Text("Carregando timbre...");
                ImGui::ProgressBar(host.loadProgress());
                break;
            case 2: ImGui::TextColored(green, "Timbre carregado (%.0f MB de RAM)", host.bankMb()); break;
            case 3: ImGui::TextColored(red, "Erro ao carregar o timbre (a pasta assets está ao lado do .exe?)"); break;
        }
        if (a.running) {
            const float bufMs = a.sampleRate ? a.periodFrames * a.periods * 1000.f / a.sampleRate : 0.f;
            ImGui::TextColored(green, "Áudio %d Hz, buffer %d x %d (%.1f ms), %s %s", a.sampleRate, a.periodFrames,
                               a.periods, bufMs, a.backend.c_str(), a.exclusive ? "exclusivo" : "compartilhado");
            ImGui::TextColored(gray, "Saída: %s  |  bloco real %.1f ms", a.deviceName.c_str(), a.callbackGapMs);
        }
        if (!a.error.empty()) ImGui::TextColored(red, "%s", a.error.c_str());

        // ---- Tocando ----
        ImGui::SeparatorText("Tocando");
        ImGui::PushStyleColor(ImGuiCol_Text, amber);
        ImGui::SetWindowFontScale(2.f);
        ImGui::Text("%s", noteName(host.engine.lastNote.load()).c_str());
        ImGui::SetWindowFontScale(1.f);
        ImGui::PopStyleColor();
        ImGui::SameLine(0, 30 * dpi);
        ImGui::BeginGroup();
        ImGui::TextColored(gray, "velocity %d", host.engine.lastVelocity.load());
        ImGui::TextColored(host.engine.sustainDown.load() ? amber : gray, "pedal %s  |  %d vozes  |  pad %d",
                           host.engine.sustainDown.load() ? "ON" : "off", host.engine.activeVoices.load(),
                           host.engine.padVoices.load());
        ImGui::EndGroup();

        // ---- Timbre ----
        ImGui::SeparatorText("Timbre");
        const bool loading = host.loadState() == 1;
        for (int i = 0; i < 3; ++i) {
            if (i) ImGui::SameLine();
            if (ImGui::RadioButton(kInstruments[i], s.instrument == i) && !loading && s.instrument != i) {
                s.instrument = i;
                host.loadInstrument(static_cast<PianoHost::Instrument>(i), s.layers);
                dirty = true;
            }
        }
        if (s.instrument == 0) {
            ImGui::TextColored(gray, "Camadas de velocity:");
            ImGui::SameLine();
            for (int l : {4, 8}) {
                ImGui::SameLine();
                if (ImGui::RadioButton(l == 4 ? "4 (~170 MB)" : "8 (~340 MB)", s.layers == l) && !loading && s.layers != l) {
                    s.layers = l;
                    host.loadInstrument(PianoHost::Instrument::Piano, s.layers);
                    dirty = true;
                }
            }
        } else if (s.instrument == 2) {
            ImGui::TextColored(gray, "16 camadas, caudas de até 20 s e som dos abafadores (~1,2 GB de RAM).");
        }

        // ---- Som ----
        ImGui::SeparatorText("Som");
        const float labelW = -130 * dpi;
        auto slider = [&](const char* label, float* v, float lo, float hi, const char* fmt) {
            ImGui::SetNextItemWidth(labelW);
            if (ImGui::SliderFloat(label, v, lo, hi, fmt)) dirty = true;
        };
        slider("Volume geral", &s.volume, 0.f, 1.5f, "%.2f");
        ImGui::SetNextItemWidth(labelW);
        if (ImGui::Combo("Toque", &s.curve, [](void*, int i) { return kCurves[i].label; }, nullptr, 5)) dirty = true;
        ImGui::SetNextItemWidth(labelW);
        if (ImGui::SliderInt("Transpor", &s.transpose, -12, 12, "%+d st")) dirty = true;
        slider("Afinação A4", &s.tuneHz, 415.f, 466.f, "%.1f Hz");
        if (ImGui::Button("Zerar transposição e afinação")) { s.transpose = 0; s.tuneHz = 440.f; dirty = true; }

        // ---- Camada 2: pad ----
        ImGui::Spacing();
        if (ImGui::CollapsingHeader("Camada 2: Pad", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ImGui::Checkbox("Tocar o pad junto com o piano", &s.padEnabled)) dirty = true;
            ImGui::SetNextItemWidth(labelW);
            int preset = s.pad.preset;
            if (ImGui::Combo("Tipo de pad", &preset, kPadNames, PadSynth::kNumPresets)) {
                const float level = s.pad.level;
                const int octave = s.pad.octave;
                s.pad = PadSynth::preset(preset);  // carrega os valores do tipo, mantendo volume e oitava
                s.pad.level = level;
                s.pad.octave = octave;
                dirty = true;
            }
            slider("Volume do pad", &s.pad.level, 0.f, 1.5f, "%.2f");
            slider("Ataque", &s.pad.attack, 0.01f, 6.f, "%.2f s");
            slider("Release", &s.pad.release, 0.1f, 10.f, "%.1f s");
            slider("Brilho", &s.pad.brightness, 0.f, 1.f, "%.2f");
            slider("Ressonância", &s.pad.resonance, 0.f, 1.f, "%.2f");
            slider("Largura (detune)", &s.pad.detune, 0.f, 1.f, "%.2f");
            slider("Sub (oitava abaixo)", &s.pad.sub, 0.f, 1.f, "%.2f");
            slider("Movimento", &s.pad.movement, 0.f, 1.f, "%.2f");
            slider("Sensib. ao toque", &s.pad.velocitySens, 0.f, 1.f, "%.2f");
            ImGui::SetNextItemWidth(labelW);
            if (ImGui::SliderInt("Oitava", &s.pad.octave, -1, 1, "%+d")) dirty = true;
            slider("Reverb do pad", &s.padReverb, 0.f, 1.f, "%.2f");
            slider("Delay do pad", &s.padDelay, 0.f, 1.f, "%.2f");
        }

        // ---- Reverb ----
        if (ImGui::CollapsingHeader("Reverb", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::SetNextItemWidth(labelW);
            if (ImGui::Combo("Tipo", &s.reverbType, kReverbNames, AmbienceReverb::kNumPresets)) {
                s.rev = AmbienceReverb::preset(s.reverbType);
                dirty = true;
            }
            slider("Reverb do piano", &s.reverb, 0.f, 1.f, "%.2f");
            slider("Duração", &s.rev.decaySec, 0.3f, 20.f, "%.1f s");
            slider("Pré-delay", &s.rev.preDelayMs, 0.f, 200.f, "%.0f ms");
            slider("Tamanho", &s.rev.size, 0.4f, 2.4f, "%.2f");
            float bright = 1.f - s.rev.damping;
            ImGui::SetNextItemWidth(labelW);
            if (ImGui::SliderFloat("Brilho da cauda", &bright, 0.f, 1.f, "%.2f")) { s.rev.damping = 1.f - bright; dirty = true; }
            slider("Modulação", &s.rev.modulation, 0.f, 1.f, "%.2f");
            slider("Shimmer (8va)", &s.rev.shimmer, 0.f, 1.f, "%.2f");
            slider("Corte de graves", &s.rev.lowCutHz, 20.f, 600.f, "%.0f Hz");
            ImGui::TextColored(gray, "Worship Ambient e Shimmer: caudas longas e moduladas, para pad e piano em ambiência.");
        }

        // ---- Delay ----
        if (ImGui::CollapsingHeader("Delay")) {
            slider("Delay do piano", &s.delayPiano, 0.f, 1.f, "%.2f");
            slider("Tempo", &s.dly.timeMs, 50.f, 1000.f, "%.0f ms");
            static int bpm = 72;
            ImGui::SetNextItemWidth(labelW);
            ImGui::SliderInt("BPM da música", &bpm, 40, 200);
            if (ImGui::Button("1/4")) { s.dly.timeMs = 60000.f / bpm; dirty = true; }
            ImGui::SameLine();
            if (ImGui::Button("1/8 pontuada")) { s.dly.timeMs = 60000.f / bpm * 0.75f; dirty = true; }
            ImGui::SameLine();
            if (ImGui::Button("1/8")) { s.dly.timeMs = 60000.f / bpm * 0.5f; dirty = true; }
            slider("Repetições", &s.dly.feedback, 0.f, 0.9f, "%.2f");
            slider("Brilho do delay", &s.dly.tone, 0.f, 1.f, "%.2f");
        }

        // ---- Audio ----
        ImGui::SeparatorText("Saída de áudio");
        bool restart = false;
        ImGui::SetNextItemWidth(-90 * dpi);
        if (ImGui::BeginCombo("Dispositivo", s.device.empty() ? "Padrão do Windows" : s.device.c_str())) {
            if (ImGui::Selectable("Padrão do Windows", s.device.empty())) { s.device.clear(); restart = true; }
            for (const auto& d : devices)
                if (ImGui::Selectable(d.c_str(), d == s.device)) { s.device = d; restart = true; }
            ImGui::EndCombo();
        }
        ImGui::TextColored(gray, "Buffer:");
        for (int ms : kBufferMs) {
            ImGui::SameLine();
            char label[16];
            std::snprintf(label, sizeof(label), "%d ms", ms);
            if (ImGui::RadioButton(label, s.bufferMs == ms) && s.bufferMs != ms) { s.bufferMs = ms; restart = true; }
        }
        if (ImGui::Checkbox("Modo exclusivo (WASAPI): menor latência, outros apps ficam mudos", &s.exclusive)) restart = true;
        if (ImGui::Checkbox("Modo leve (CPU fraca)", &s.lightMode)) dirty = true;
        if (restart) {
            host.startAudio(s.device, s.exclusive, s.bufferMs);
            dirty = true;
        }
        ImGui::TextColored(gray, "Se estalar, aumente o buffer. Comece em 5 ms; com o modo exclusivo, tente 2 a 3 ms.");

        // ---- Sistema ----
        ImGui::SeparatorText("Teste");
        ImGui::Button("Testar som (segure)");
        if (ImGui::IsItemActivated()) {
            for (int n : {48, 60, 64, 67, 72}) host.sendMidi(0x90, n, 85);
        }
        if (ImGui::IsItemDeactivated()) {
            for (int n : {48, 60, 64, 67, 72}) host.sendMidi(0x80, n, 0);
        }
        ImGui::SameLine();
        if (ImGui::Button("Soltar notas")) host.sendMidi(0xB0, 120, 0);
        ImGui::SameLine();
        if (ImGui::Button("Reconectar")) {
            host.startAudio(s.device, s.exclusive, s.bufferMs);
            devices = host.outputDevices();
            host.scanMidi();
        }
        if (ImGui::Checkbox("Tocar pelo teclado do computador (A S D F G H J K = C4 a C5)", &s.pcKeyboard)) dirty = true;

        ImGui::Spacing();
        ImGui::TextColored(gray, "Piano: Salamander Grand Piano V3 (Alexander Holm, CC-BY 3.0).");
        ImGui::TextColored(gray, "Rhodes: jRhodes3c (Jeff Learman, CC BY-NC-SA 4.0, uso não comercial).");
        ImGui::End();

        // Teclado do PC como piano (so quando nenhum campo de texto esta em foco).
        if (s.pcKeyboard && !io.WantTextInput) {
            for (size_t i = 0; i < sizeof(kPcKeys) / sizeof(kPcKeys[0]); ++i) {
                const bool down = ImGui::IsKeyDown(kPcKeys[i].key);
                if (down != pcKeyDown[i]) {
                    host.sendMidi(down ? 0x90 : 0x80, static_cast<uint8_t>(kPcKeys[i].note), down ? 90 : 0);
                    pcKeyDown[i] = down;
                }
            }
        }

        if (dirty) {
            applyParams(host, s);
            saveSettings(s);
            dirty = false;
        }

        ImGui::Render();
        const float clear[4] = {0.07f, 0.07f, 0.07f, 1.f};
        gContext->OMSetRenderTargets(1, &gTarget, nullptr);
        gContext->ClearRenderTargetView(gTarget, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        gSwapChain->Present(1, 0);
    }

    saveSettings(s);
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    releaseDevice();
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, inst);
    timeEndPeriod(1);
    return 0;
}
