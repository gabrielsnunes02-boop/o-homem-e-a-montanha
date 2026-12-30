// Partitura MIDI para Windows: janela (Direct3D 11), som e MIDI (PianoHost).

#include <windows.h>
#include <d3d11.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>

#include "../../desktop/src/PianoHost.h"
#include "../../desktop/third_party/imgui/imgui_impl_dx11.h"
#include "../../desktop/third_party/imgui/imgui_impl_win32.h"
#include "App.h"
#include "Fonts.h"
#include "Player.h"

namespace fs = std::filesystem;

namespace {

// ---------------------------------------------------------------------------
// Som e MIDI
// ---------------------------------------------------------------------------

double steadyNow() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

class WinBackend : public Backend {
public:
    explicit WinBackend(const std::string& assets) : host(assets) {
        host.onMidi = [this](uint8_t status, uint8_t d1, uint8_t d2) {
            const uint8_t kind = status & 0xF0;
            if (kind != 0x90 && kind != 0x80) return;
            push({d1, kind == 0x90 && d2 > 0, steadyNow()});
        };
        host.beforeRender = [this](uint32_t frames, float rate) { player.before(host.engine, steadyNow(), frames / rate); };
        host.afterRender = [this](float* out, uint32_t frames, float rate) { player.after(out, static_cast<int>(frames), rate); };
        host.engine.reverbMix = 0.12f;
        host.scanMidi();
    }

    double now() override { return steadyNow(); }
    std::vector<KeyEvent> events() override {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<KeyEvent> r;
        r.swap(queue_);
        return r;
    }
    void press(int midi, bool on) override {
        host.sendMidi(on ? 0x90 : 0x80, static_cast<uint8_t>(midi), on ? 90 : 0);
        push({midi, on, steadyNow()});
    }
    void play(std::vector<Cue> cues, std::vector<Click> clicks) override { player.play(std::move(cues), std::move(clicks)); }
    void add(std::vector<Cue> cues, std::vector<Click> clicks) override { player.add(cues, clicks); }
    void stop() override { player.stop(); }
    double outputDelay() override { return delay_; }
    std::string midiStatus() override {
        const auto in = host.midiInputs();
        return in.empty() ? "" : in[0] + (in.size() > 1 ? " +" + std::to_string(in.size() - 1) : "");
    }
    std::string audioStatus() override { return status_; }
    bool soundLoading() override { return host.loadState() == 1; }
    std::vector<std::string> outputs() override { return host.outputDevices(); }
    std::string problem() override {
        if (!audioError_.empty()) return "Sem som: " + audioError_ + ". Feche outros programas de áudio ou troque a saída em Ajustes.";
        if (host.loadState() == 3) return "Sem som: faltam os arquivos do piano. Extraia o zip inteiro de novo.";
        const auto busy = host.midiBusy();
        if (!busy.empty() && host.midiInputs().empty())
            return busy[0] + " está em uso por outro programa. Feche o Piano MIDI ou o outro programa que usa o teclado: ele volta sozinho.";
        return "";
    }
    void tick() {  // a cada 2 s: teclado conectado/liberado e saida de audio que voltou
        host.scanMidi();
        if (!host.audioStats().running) setAudio(device_, bufferMs_, exclusive_);
    }
    void setAudio(const std::string& device, int bufferMs, bool exclusive) override {
        device_ = device;
        bufferMs_ = bufferMs;
        exclusive_ = exclusive;
        host.startAudio(device, exclusive, bufferMs);
        const AudioStats a = host.audioStats();
        status_.clear();
        delay_ = 0;
        audioError_ = a.running ? "" : a.error.empty() ? "a saída de áudio não abriu" : a.error;
        if (!a.running || !a.sampleRate) return;
        delay_ = static_cast<double>(a.periodFrames) * a.periods / a.sampleRate;
        char t[64];
        std::snprintf(t, sizeof(t), " · %d Hz · buffer %.1f ms%s", a.sampleRate, delay_ * 1000, a.exclusive ? " · exclusivo" : "");
        status_ = a.deviceName + t;
    }
    void setInstrument(int i) override { host.loadInstrument(i ? PianoHost::Instrument::Rhodes : PianoHost::Instrument::Piano, 4); }
    void setVolume(float v) override { host.engine.volume = v; }
    void reconnect() override { host.scanMidi(); }

    Player player;  // antes do host: o audio para (no destrutor do host) com o player ainda vivo

private:
    void push(KeyEvent e) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.size() < 4096) queue_.push_back(e);
    }
    std::mutex mutex_;
    std::vector<KeyEvent> queue_;
    std::string status_, audioError_, device_;
    int bufferMs_ = 5;
    bool exclusive_ = false;
    double delay_ = 0;

public:
    PianoHost host;
};

std::vector<musica::Module> loadModules(const std::string& assets, std::vector<std::string>& errors) {
    std::vector<fs::path> files;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(fs::u8path(assets) / "conteudo", ec))
        if (e.path().extension() == ".txt") files.push_back(e.path());
    std::sort(files.begin(), files.end());
    std::vector<musica::Module> modules;
    for (const auto& f : files) {
        std::ifstream in(f, std::ios::binary);
        std::stringstream s;
        s << in.rdbuf();
        std::string text = s.str();
        text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
        musica::parseLessons(f.filename().u8string(), text, modules, errors);
    }
    return modules;
}

// ---------------------------------------------------------------------------
// Direct3D 11 (exemplo oficial do Dear ImGui)
// ---------------------------------------------------------------------------

ID3D11Device* gDevice = nullptr;
ID3D11DeviceContext* gContext = nullptr;
IDXGISwapChain* gSwapChain = nullptr;
ID3D11RenderTargetView* gTarget = nullptr;
UINT gResizeW = 0, gResizeH = 0;
float gDpi = 1;

void createTarget() {
    ID3D11Texture2D* back = nullptr;
    gSwapChain->GetBuffer(0, IID_PPV_ARGS(&back));
    gDevice->CreateRenderTargetView(back, nullptr, &gTarget);
    back->Release();
}
void releaseTarget() { if (gTarget) { gTarget->Release(); gTarget = nullptr; } }

bool createDevice(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate = {60, 1};
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL got;
    HRESULT hr = E_FAIL;
    for (auto type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {  // sem GPU: por software
        hr = D3D11CreateDeviceAndSwapChain(nullptr, type, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &sd, &gSwapChain, &gDevice, &got, &gContext);
        if (hr == S_OK) break;
    }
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

// ---------------------------------------------------------------------------
// Testes (CI num Windows real)
// ---------------------------------------------------------------------------

int selfTest(const std::string& assets, FILE* log) {
    int failures = 0;
    auto check = [&](bool ok, const char* what) { std::fprintf(log, "%s: %s\n", ok ? "OK" : "FALHOU", what); failures += !ok; };
    std::vector<std::string> errors;
    const auto modules = loadModules(assets, errors);
    size_t lessons = 0;
    for (const auto& m : modules) lessons += m.lessons.size();
    for (const auto& e : errors) std::fprintf(log, "  %s\n", e.c_str());
    std::fprintf(log, "modulos: %zu, licoes: %zu\n", modules.size(), lessons);
    check(errors.empty() && modules.size() == 12 && lessons == 48, "conteudo completo e valido");

    WinBackend io(assets);
    io.setAudio("", 5, false);
    std::fprintf(log, "audio: %s\nentradas MIDI: %zu\n", io.audioStatus().empty() ? "sem saida" : io.audioStatus().c_str(), io.host.midiInputs().size());
    io.host.stopAudio();
    io.host.engine.prepare(48000.f);
    for (int inst = 0; inst < 2; ++inst) {
        io.setInstrument(inst);
        for (int i = 0; i < 2400 && io.soundLoading(); ++i) Sleep(50);
        check(io.host.loadState() == 2, inst ? "Rhodes carregado" : "piano carregado");
        // Agenda uma nota e um clique e renderiza em tempo simulado.
        std::vector<float> buf(960);
        for (int b = 0; b < 800; ++b) io.host.engine.render(buf.data(), 480);  // 8 s: a reverberacao do timbre anterior acaba
        io.play({{0.1, 0x90, 60, 90}, {0.5, 0x80, 60, 0}}, {});
        float before = 0, after = 0;
        for (int b = 0; b < 60; ++b) {
            io.player.before(io.host.engine, b * 0.01, 0.01);
            io.host.engine.render(buf.data(), 480);
            io.player.after(buf.data(), 480, 48000.f);
            for (float x : buf) (b < 10 ? before : after) = std::max(b < 10 ? before : after, std::fabs(x));
        }
        std::fprintf(log, "pico antes %.4f, depois %.4f\n", before, after);
        check(before < 0.001f && after > 0.01f && after <= 1.f, "nota agendada soa na hora certa");
    }
    return failures;
}

// --demo: abre uma melodia e toca sozinho, com o relogio e o audio de verdade.
struct Demo {
    FILE* log = nullptr;
    std::vector<KeyEvent> queue;
    size_t next = 0;
    void begin(App& app, const std::vector<musica::Module>& mods) {
        for (size_t l = 0; l < mods[1].lessons.size(); ++l)
            for (size_t p = 0; p < mods[1].lessons[l].pages.size(); ++p)
                if (mods[1].lessons[l].pages[p].kind == musica::PageKind::Play && mods[1].lessons[l].pages[p].score.staves == 2) {
                    app.openLesson(1, static_cast<int>(l), static_cast<int>(p));
                    app.startTempo();
                    for (const auto& s : musica::buildSteps(app.score())) {
                        const double t = app.startTime() + musica::tickSeconds(app.score(), s.tick, app.bpm());
                        for (int k : s.midi) { queue.push_back({k, true, t}); queue.push_back({k, false, t + 0.2}); }
                    }
                    return;
                }
    }
    void step(App& app, WinBackend& io) {
        for (; next < queue.size() && queue[next].time <= io.now(); ++next) io.press(queue[next].midi, queue[next].on);
        if (log && app.run() == App::Run::Done) {
            std::fprintf(log, "demonstracao em tempo real: %d%%\n", app.lastPercent());
            std::fclose(log);
            log = nullptr;
        }
    }
};

FILE* gLog = nullptr;
LONG WINAPI onCrash(EXCEPTION_POINTERS* e) {
    if (gLog) std::fprintf(gLog, "CRASH codigo=0x%08lx (0x%llx relativo ao exe)\n", static_cast<unsigned long>(e->ExceptionRecord->ExceptionCode),
                           static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(e->ExceptionRecord->ExceptionAddress) - reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))));
    return EXCEPTION_EXECUTE_HANDLER;
}

}  // namespace

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

static LRESULT WINAPI wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return true;
    switch (msg) {
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED) { gResizeW = LOWORD(lp); gResizeH = HIWORD(lp); }
            return 0;
        case WM_GETMINMAXINFO: {
            auto* mm = reinterpret_cast<MINMAXINFO*>(lp);
            mm->ptMinTrackSize = {static_cast<LONG>(1000 * gDpi), static_cast<LONG>(680 * gDpi)};
            return 0;
        }
        case WM_SYSCOMMAND:
            if ((wp & 0xfff0) == SC_KEYMENU) return 0;
            break;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const fs::path dir = fs::path(exe).parent_path();
    const std::string assets = (dir / "assets").u8string();

    if (wcsstr(GetCommandLineW(), L"--selftest")) {
        gLog = _wfopen((dir / "selftest.log").c_str(), L"w");
        if (!gLog) return 2;
        setvbuf(gLog, nullptr, _IONBF, 0);
        SetUnhandledExceptionFilter(onCrash);
        const int failures = selfTest(assets, gLog);
        std::fprintf(gLog, "RESULTADO: %s\n", failures ? "FALHOU" : "OK");
        std::fclose(gLog);
        return failures ? 1 : 0;
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    timeBeginPeriod(1);
    ImGui_ImplWin32_EnableDpiAwareness();
    gDpi = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY));

    std::vector<std::string> errors;
    auto modules = loadModules(assets, errors);
    if (modules.empty()) {
        MessageBoxW(nullptr, L"A pasta \"assets\" não está ao lado do programa.\nExtraia o zip inteiro antes de abrir.", L"Partitura MIDI", MB_ICONERROR);
        return 1;
    }

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int workW = work.right - work.left, workH = work.bottom - work.top;
    const int w = std::min(static_cast<int>(1320 * gDpi), workW), h = std::min(static_cast<int>(880 * gDpi), workH);
    WNDCLASSEXW wc{sizeof(wc), CS_CLASSDC, wndProc, 0, 0, inst, LoadIconW(inst, L"APPICON"), LoadCursorW(nullptr, IDC_ARROW),
                   nullptr, nullptr, L"PartituraMIDI", nullptr};
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowW(wc.lpszClassName, L"Partitura MIDI", WS_OVERLAPPEDWINDOW, work.left + (workW - w) / 2,
                              work.top + (workH - h) / 2, w, h, nullptr, nullptr, inst, nullptr);
    if (!createDevice(hwnd)) {
        releaseDevice();
        MessageBoxW(nullptr, L"Não foi possível iniciar o Direct3D 11.", L"Partitura MIDI", MB_ICONERROR);
        return 1;
    }
    ShowWindow(hwnd, SW_SHOWDEFAULT);
    UpdateWindow(hwnd);

    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    const Fonts fonts = loadFonts(assets + "/fontes", gDpi);
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(gDevice, gContext);

    fs::path data = dir;
    if (const wchar_t* appdata = _wgetenv(L"APPDATA")) data = fs::path(appdata) / "PartituraMIDI";
    std::error_code ec;
    fs::create_directories(data, ec);
    {
        WinBackend io(assets);
        App app(io, modules, (data / "progresso.txt").u8string(), fonts, gDpi);
        Demo demo;
        if (wcsstr(GetCommandLineW(), L"--demo") && modules.size() > 1) {
            demo.log = _wfopen((dir / "demo.log").c_str(), L"w");
            demo.begin(app, modules);
        }
        DWORD lastScan = GetTickCount();
        for (bool done = false; !done;) {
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
            if (GetTickCount() - lastScan > 2000) { io.tick(); lastScan = GetTickCount(); }  // teclado conectado/removido
            demo.step(app, io);
            ImGui_ImplDX11_NewFrame();
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();
            app.frame();
            ImGui::Render();
            const float clear[4] = {0.914f, 0.929f, 0.949f, 1.f};
            gContext->OMSetRenderTargets(1, &gTarget, nullptr);
            gContext->ClearRenderTargetView(gTarget, clear);
            ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
            if (gSwapChain->Present(1, 0) == DXGI_STATUS_OCCLUDED) Sleep(8);
        }
    }

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    releaseDevice();
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, inst);
    timeEndPeriod(1);
    CoUninitialize();
    return 0;
}
