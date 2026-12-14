// Piano MIDI para Windows: mesmo motor do app Android, interface no estilo de
// plugin (Dear ImGui sobre Direct3D 11).

#include <windows.h>
#include <d3d11.h>
#include <shobjidl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "../third_party/imgui/imgui.h"
#include "../third_party/imgui/imgui_impl_dx11.h"
#include "../third_party/imgui/imgui_impl_win32.h"
#include "PianoHost.h"
#include "Settings.h"
#include "Widgets.h"

namespace {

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

// ---------------------------------------------------------------------------
// Utilidades
// ---------------------------------------------------------------------------

std::string noteName(int n) {
    if (n < 0) return "-";
    return std::string(kKeyNames[n % 12]) + std::to_string(n / 12 - 1);
}

const char* curveText(int i) { return kCurves[std::clamp(i, 0, 4)].label; }
const char* transposeText(int t) {
    static char buf[16];
    std::snprintf(buf, sizeof(buf), "%+d st", t);
    return buf;
}
const char* splitText(int n) {
    static char buf[16];
    std::snprintf(buf, sizeof(buf), "%s", noteName(n).c_str());
    return buf;
}

// Teclado do computador como piano: A S D F G H J K = C4..C5, W E T Y U = pretas.
struct KeyMap { ImGuiKey key; int note; };
const KeyMap kPcKeys[] = {
    {ImGuiKey_A, 60}, {ImGuiKey_W, 61}, {ImGuiKey_S, 62}, {ImGuiKey_E, 63}, {ImGuiKey_D, 64},
    {ImGuiKey_F, 65}, {ImGuiKey_T, 66}, {ImGuiKey_G, 67}, {ImGuiKey_Y, 68}, {ImGuiKey_H, 69},
    {ImGuiKey_U, 70}, {ImGuiKey_J, 71}, {ImGuiKey_K, 72}, {ImGuiKey_O, 73}, {ImGuiKey_L, 74},
    {ImGuiKey_P, 75}, {ImGuiKey_Semicolon, 76}};

// Escolha de pasta (pacote de pads) pelo dialogo padrao do Windows.
std::wstring pickFolder(HWND owner) {
    std::wstring result;
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dlg)))) return result;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    dlg->SetTitle(L"Escolha a pasta do pacote de pads (um arquivo por tom)");
    if (SUCCEEDED(dlg->Show(owner))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                result = path;
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dlg->Release();
    return result;
}

// ---------------------------------------------------------------------------
// Aplicacao
// ---------------------------------------------------------------------------

struct App {
    explicit App(PianoHost& h) : host(h) {}

    PianoHost& host;
    HWND hwnd = nullptr;
    Settings s;
    std::vector<Preset> presets;
    std::vector<PadPackInfo> packs;
    std::vector<std::string> devices;
    bool dirty = false;
    bool saveNeeded = false;  // grava o config.ini quando nenhum controle esta sendo arrastado
    int loadedInstrument = -1, loadedLayers = -1;
    std::string loadedPack;
    int mouseNote = -1;
    bool pcKeyDown[sizeof(kPcKeys) / sizeof(kPcKeys[0])] = {};
    std::string toast;
    DWORD toastUntil = 0;
    char presetNameBuf[64] = {};
    ImFont* fontTitle = nullptr;
    ImFont* fontBig = nullptr;

    void say(const std::string& msg, DWORD ms = 4000) {
        toast = msg;
        toastUntil = GetTickCount() + ms;
    }

    int packIndex(const std::string& id) const {
        for (size_t i = 0; i < packs.size(); ++i)
            if (packs[i].id == id) return static_cast<int>(i);
        return packs.empty() ? -1 : 0;
    }

    // Leva o estado atual para o motor (recarrega timbre/pacote so se mudaram).
    void apply() {
        Sound& d = s.sound;
        PianoEngine& e = host.engine;
        e.volume = s.volume;
        e.pianoLevel = d.pianoLevel;
        e.reverbMix = d.reverb;
        e.delayPiano = d.delayPiano;
        e.velocityCurve = kCurves[d.curve].exponent;
        e.transpose = d.transpose;
        e.tuneHz = d.tuneHz;
        e.lightMode = s.lightMode;
        e.padReverb = d.padReverb;
        e.delayPad = d.padDelay;
        e.setPadParams(d.pad);
        e.setReverbParams(d.rev);
        e.setDelayParams(d.dly);
        DronePad& pad = e.pad();
        pad.followBass = d.padFollow;
        pad.splitNote = d.padSplit;
        if (!d.padFollow || pad.requestedKey.load() < 0) pad.requestedKey = d.padKey;
        if (d.instrument != loadedInstrument || (d.instrument == 0 && d.layers != loadedLayers)) {
            host.loadInstrument(static_cast<PianoHost::Instrument>(d.instrument), d.layers);
            loadedInstrument = d.instrument;
            loadedLayers = d.layers;
        }
        const int pi = packIndex(d.padPack);
        if (pi >= 0 && packs[pi].id != loadedPack) {
            host.selectPadPack(pi, d.padKey);
            loadedPack = packs[pi].id;
            d.padPack = loadedPack;
        }
        saveNeeded = true;
    }

    void loadPreset(int index) {
        if (index < 0 || index >= static_cast<int>(presets.size())) return;
        s.sound = presets[index].sound;
        s.presetName = presets[index].name;
        dirty = true;
    }

    int currentPreset() const {
        for (size_t i = 0; i < presets.size(); ++i)
            if (presets[i].name == s.presetName) return static_cast<int>(i);
        return -1;
    }

    void importPads() {
        const std::wstring folder = pickFolder(hwnd);
        if (folder.empty()) return;
        std::string msg;
        const int idx = host.importPadFolder(folder, &msg);
        say(msg, 7000);
        if (idx < 0) return;
        if (std::find(s.padFolders.begin(), s.padFolders.end(), folder) == s.padFolders.end())
            s.padFolders.push_back(folder);
        packs = host.padPacks();
        s.sound.padPack = packs[idx].id;
        dirty = true;
    }

    void draw();
    void drawHeader(float dpi);
    void drawPiano(float dpi);
    void drawPad(float dpi);
    void drawFx(float dpi);
    void drawAudioPopup(float dpi);
    void handlePcKeyboard();
};

void App::drawHeader(float dpi) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float h = 62.f * dpi;
    const float w = ImGui::GetContentRegionAvail().x;
    dl->AddRectFilledMultiColor(p, ImVec2(p.x + w, p.y + h), IM_COL32(38, 39, 45, 255), IM_COL32(38, 39, 45, 255),
                                IM_COL32(24, 25, 29, 255), IM_COL32(24, 25, 29, 255));
    dl->AddLine(ImVec2(p.x, p.y + h), ImVec2(p.x + w, p.y + h), ui::kAccentDim, 1.f);

    // Logo
    ImGui::SetCursorScreenPos(ImVec2(p.x + 14 * dpi, p.y + 8 * dpi));
    ImGui::PushFont(fontBig);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(ui::kAccent));
    ImGui::TextUnformatted("PIANO MIDI");
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::SetCursorScreenPos(ImVec2(p.x + 15 * dpi, p.y + 40 * dpi));
    ImGui::TextColored(ImVec4(0.55f, 0.56f, 0.6f, 1.f), "piano  ·  pad  ·  ambiência");

    // Presets: centralizados no espaco entre o logo e o grupo da direita (sem sobrepor em telas estreitas).
    const float logoW = 200 * dpi, rightW = 340 * dpi;
    const float buttonsW = 34 * dpi * 2 + 160 * dpi;  // setas + Salvar/Excluir
    const float presetW = std::clamp(w - logoW - rightW - buttonsW - 30 * dpi, 140 * dpi, 260 * dpi);
    const float groupW = presetW + buttonsW;
    const float cx = std::max(p.x + logoW, p.x + logoW + (w - logoW - rightW - groupW) * 0.5f);
    ImGui::SetCursorScreenPos(ImVec2(cx, p.y + 16 * dpi));
    const int cur = currentPreset();
    if (ImGui::ArrowButton("##prev", ImGuiDir_Left)) loadPreset(cur <= 0 ? static_cast<int>(presets.size()) - 1 : cur - 1);
    ImGui::SameLine();
    (void)groupW;
    ImGui::SetNextItemWidth(presetW);
    const std::string label = s.presetName;
    if (ImGui::BeginCombo("##preset", label.c_str(), ImGuiComboFlags_HeightLarge)) {
        for (size_t i = 0; i < presets.size(); ++i) {
            if (i > 0 && !presets[i].factory && presets[i - 1].factory) ImGui::SeparatorText("Meus presets");
            if (ImGui::Selectable(presets[i].name.c_str(), static_cast<int>(i) == cur)) loadPreset(static_cast<int>(i));
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::ArrowButton("##next", ImGuiDir_Right)) loadPreset(cur + 1 >= static_cast<int>(presets.size()) ? 0 : cur + 1);
    ImGui::SameLine();
    if (ImGui::Button("Salvar")) {
        std::snprintf(presetNameBuf, sizeof(presetNameBuf), "%s", (cur >= 0 && presets[cur].factory) ? "" : s.presetName.c_str());
        ImGui::OpenPopup("Salvar preset");
    }
    if (cur >= 0 && !presets[cur].factory) {
        ImGui::SameLine();
        if (ImGui::Button("Excluir")) {
            deleteUserPreset(presets[cur].name);
            presets = listPresets();
            say("Preset excluído.");
            loadPreset(0);
        }
    }
    if (ImGui::BeginPopupModal("Salvar preset", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Nome do preset:");
        ImGui::SetNextItemWidth(260 * dpi);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        const bool enter = ImGui::InputText("##name", presetNameBuf, sizeof(presetNameBuf), ImGuiInputTextFlags_EnterReturnsTrue);
        if ((ImGui::Button("Salvar", ImVec2(120 * dpi, 0)) || enter) && presetNameBuf[0]) {
            saveUserPreset(presetNameBuf, s.sound);
            s.presetName = presetNameBuf;
            presets = listPresets();
            say("Preset salvo: " + s.presetName);
            dirty = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancelar", ImVec2(120 * dpi, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // Saida: volume master + medidor; botao de audio.
    const float rx = p.x + w - rightW + 10 * dpi;
    ImGui::SetCursorScreenPos(ImVec2(rx, p.y + 10 * dpi));
    ImGui::TextColored(ImVec4(0.55f, 0.56f, 0.6f, 1.f), "MASTER");
    ImGui::SameLine(rx - p.x + 62 * dpi);
    ImGui::SetNextItemWidth(150 * dpi);
    if (ImGui::SliderFloat("##master", &s.volume, 0.f, 1.5f, "%.2f")) dirty = true;
    ImGui::SetCursorScreenPos(ImVec2(rx + 62 * dpi, p.y + 38 * dpi));
    ui::Meter(host.engine.outputPeak.load(), 150 * dpi, 9 * dpi);
    ImGui::SetCursorScreenPos(ImVec2(p.x + w - 100 * dpi, p.y + 16 * dpi));
    if (ImGui::Button("Áudio...", ImVec2(86 * dpi, 0))) {
        devices = host.outputDevices();
        ImGui::OpenPopup("Configurações de áudio");
    }
    drawAudioPopup(dpi);
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h + 8 * dpi));
}

void App::drawAudioPopup(float dpi) {
    if (!ImGui::BeginPopupModal("Configurações de áudio", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    bool restart = false;
    ImGui::SetNextItemWidth(360 * dpi);
    if (ImGui::BeginCombo("Saída", s.device.empty() ? "Padrão do Windows" : s.device.c_str())) {
        if (ImGui::Selectable("Padrão do Windows", s.device.empty())) { s.device.clear(); restart = true; }
        for (const auto& d : devices)
            if (ImGui::Selectable(d.c_str(), d == s.device)) { s.device = d; restart = true; }
        ImGui::EndCombo();
    }
    ImGui::Text("Buffer:");
    for (int ms : {2, 3, 5, 10, 20}) {
        ImGui::SameLine();
        char lbl[16];
        std::snprintf(lbl, sizeof(lbl), "%d ms", ms);
        if (ui::Toggle(lbl, s.bufferMs == ms)) { s.bufferMs = ms; restart = true; }
    }
    if (ImGui::Checkbox("Modo exclusivo (WASAPI): menor latência; outros apps ficam mudos nessa saída", &s.exclusive)) restart = true;
    if (ImGui::Checkbox("Modo leve (CPU fraca)", &s.lightMode)) dirty = true;
    if (ImGui::Checkbox("Tocar pelo teclado do computador (A S D F G H J K = C4 a C5)", &s.pcKeyboard)) dirty = true;
    ImGui::TextColored(ImVec4(0.55f, 0.56f, 0.6f, 1.f), "Comece com 5 ms. Se estalar, aumente; com o modo exclusivo, tente 2 a 3 ms.");
    if (restart) {
        host.startAudio(s.device, s.exclusive, s.bufferMs);
        dirty = true;
    }
    if (ImGui::Button("Reconectar áudio e MIDI")) {
        host.startAudio(s.device, s.exclusive, s.bufferMs);
        devices = host.outputDevices();
        host.scanMidi();
    }
    ImGui::SameLine();
    if (ImGui::Button("Fechar")) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void App::drawPiano(float dpi) {
    ui::PanelTitle("PIANO", fontTitle);
    Sound& d = s.sound;
    const float bw = ImGui::GetContentRegionAvail().x;
    const bool loading = host.loadState() == 1;
    for (int i = 0; i < 3; ++i)
        if (ui::Toggle(kInstruments[i], d.instrument == i, ImVec2(bw, 30 * dpi)) && !loading) { d.instrument = i; dirty = true; }
    if (d.instrument == 0) {
        ImGui::TextColored(ImVec4(0.55f, 0.56f, 0.6f, 1.f), "Camadas de velocity");
        ImGui::SameLine();
        if (ui::Toggle(" 4 ", d.layers == 4) && !loading) { d.layers = 4; dirty = true; }
        ImGui::SameLine();
        if (ui::Toggle(" 8 ", d.layers == 8) && !loading) { d.layers = 8; dirty = true; }
    } else if (d.instrument == 2) {
        ImGui::TextColored(ImVec4(0.55f, 0.56f, 0.6f, 1.f), "16 camadas, caudas longas (~1,2 GB de RAM)");
    } else {
        ImGui::TextColored(ImVec4(0.55f, 0.56f, 0.6f, 1.f), "Rhodes Mark I Stage 73 (1977)");
    }
    if (loading) ImGui::ProgressBar(host.loadProgress(), ImVec2(-1, 6 * dpi), "");
    else if (host.loadState() == 3) ImGui::TextColored(ImVec4(0.9f, 0.45f, 0.45f, 1.f), "Erro ao carregar (pasta assets?)");
    ImGui::Spacing();
    ui::fitKnobs(3);
    if (ui::Knob("VOLUME", &d.pianoLevel, 0.f, 1.5f, 1.f, "%.0f%%", false, 100.f)) dirty = true;
    ImGui::SameLine();
    if (ui::Knob("REVERB", &d.reverb, 0.f, 1.f, 0.2f, "%.0f%%", false, 100.f)) dirty = true;
    ImGui::SameLine();
    if (ui::Knob("DELAY", &d.delayPiano, 0.f, 1.f, 0.f, "%.0f%%", false, 100.f)) dirty = true;
    if (ui::KnobInt("TOQUE", &d.curve, 0, 4, 2, curveText)) dirty = true;
    ImGui::SameLine();
    if (ui::KnobInt("TRANSPOR", &d.transpose, -12, 12, 0, transposeText)) dirty = true;
    ImGui::SameLine();
    if (ui::Knob("AFINAÇÃO", &d.tuneHz, 415.f, 466.f, 440.f, "%.1f Hz")) dirty = true;
}

void App::drawPad(float dpi) {
    ui::PanelTitle("PAD  ·  DRONE POR TOM", fontTitle);
    Sound& d = s.sound;
    DronePad& pad = host.engine.pad();

    // Pacote
    const int pi = packIndex(d.padPack);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 96 * dpi);
    if (ImGui::BeginCombo("##pack", pi >= 0 ? packs[pi].name.c_str() : "(nenhum pacote)")) {
        for (size_t i = 0; i < packs.size(); ++i) {
            std::string item = packs[i].name + (packs[i].bundled ? "" : "  (importado)");
            if (packs[i].keysFound < 12) item += "  " + std::to_string(packs[i].keysFound) + "/12 tons";
            if (ImGui::Selectable(item.c_str(), static_cast<int>(i) == pi)) { d.padPack = packs[i].id; dirty = true; }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button("Importar...", ImVec2(88 * dpi, 0))) importPads();

    // Play/stop + tom atual
    ImGui::Spacing();
    const bool playing = pad.playing.load();
    const ImVec2 bp = ImGui::GetCursorScreenPos();
    const float bs = 64 * dpi;
    if (ImGui::InvisibleButton("##play", ImVec2(bs, bs))) pad.playing = !playing;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 c(bp.x + bs * 0.5f, bp.y + bs * 0.5f);
    if (playing) dl->AddCircleFilled(c, bs * 0.5f, IM_COL32(255, 179, 0, 50), 48);
    dl->AddCircleFilled(c, bs * 0.42f, playing ? ui::kAccent : ui::kKnobBody, 48);
    dl->AddCircle(c, bs * 0.42f, ImGui::IsItemHovered() ? ui::kAccent : IM_COL32(90, 92, 100, 255), 48, 2.f);
    if (playing) {
        const float q = bs * 0.13f;
        dl->AddRectFilled(ImVec2(c.x - q, c.y - q), ImVec2(c.x + q, c.y + q), IM_COL32(20, 20, 22, 255), 2.f);
    } else {
        const float q = bs * 0.16f;
        dl->AddTriangleFilled(ImVec2(c.x - q * 0.7f, c.y - q), ImVec2(c.x - q * 0.7f, c.y + q), ImVec2(c.x + q, c.y), ui::kText);
    }
    ImGui::SameLine();
    ImGui::BeginGroup();
    const int shownKey = d.padFollow ? pad.requestedKey.load() : d.padKey;
    ImGui::PushFont(fontBig);
    ImGui::TextColored(playing ? ImGui::ColorConvertU32ToFloat4(ui::kAccent) : ImVec4(0.7f, 0.7f, 0.74f, 1.f), "%s",
                       shownKey >= 0 ? kKeyNames[shownKey] : "-");
    ImGui::PopFont();
    const int loaded = host.padKeysLoaded();
    const int total = pi >= 0 ? packs[pi].keysFound : 0;
    if (loaded < total) ImGui::TextColored(ImVec4(0.55f, 0.56f, 0.6f, 1.f), "carregando %d/%d tons...", loaded, total);
    else ImGui::TextColored(ImVec4(0.55f, 0.56f, 0.6f, 1.f), playing ? "tocando" : "parado (clique no play)");
    ImGui::EndGroup();

    // Tons: pretas em cima, brancas embaixo (como no teclado).
    ImGui::Spacing();
    const float avail = ImGui::GetContentRegionAvail().x;
    const float kw = avail / 7.f - ImGui::GetStyle().ItemSpacing.x;
    const int whites[7] = {0, 2, 4, 5, 7, 9, 11};
    const int blacks[7] = {1, 3, -1, 6, 8, 10, -1};
    auto keyButton = [&](int k, float x) {
        ImGui::SetCursorPosX(x);
        const bool sounding = pad.soundingKey.load() == k;
        ImGui::PushID(k);  // "C#" no rotulo: o ID vem do PushID (um "##" engoliria o sustenido)
        if (ui::Toggle(kKeyNames[k], shownKey == k || (sounding && playing), ImVec2(kw, 28 * dpi))) {
            d.padKey = k;
            d.padFollow = false;
            pad.requestedKey = k;
            dirty = true;
        }
        ImGui::PopID();
    };
    const float x0 = ImGui::GetCursorPosX();
    const float step = kw + ImGui::GetStyle().ItemSpacing.x;
    for (int i = 0; i < 7; ++i) {
        if (blacks[i] < 0) continue;
        if (i > 0) ImGui::SameLine();
        keyButton(blacks[i], x0 + step * (i + 0.5f));
    }
    for (int i = 0; i < 7; ++i) {
        if (i > 0) ImGui::SameLine();
        keyButton(whites[i], x0 + step * i);
    }
    ImGui::Spacing();
    if (ui::Toggle(d.padFollow ? "Seguindo o baixo (mão esquerda)" : "Seguir o baixo (mão esquerda)", d.padFollow,
                   ImVec2(ImGui::GetContentRegionAvail().x, 26 * dpi))) {
        d.padFollow = !d.padFollow;
        dirty = true;
    }

    ImGui::Spacing();
    ui::fitKnobs(4);
    if (ui::Knob("VOLUME", &d.pad.level, 0.f, 1.5f, 0.8f, "%.0f%%", false, 100.f)) dirty = true;
    ImGui::SameLine();
    if (ui::Knob("BRILHO", &d.pad.brightness, 0.f, 1.f, 1.f, "%.0f%%", false, 100.f)) dirty = true;
    ImGui::SameLine();
    if (ui::Knob("GRAVES", &d.pad.lowCutHz, 20.f, 500.f, 80.f, "%.0f Hz", true)) dirty = true;
    ImGui::SameLine();
    if (ui::Knob("REVERB", &d.padReverb, 0.f, 1.f, 0.3f, "%.0f%%", false, 100.f)) dirty = true;
    if (ui::Knob("TROCA", &d.pad.crossfadeSec, 0.3f, 10.f, 3.f, "%.1f s", true)) dirty = true;
    ImGui::SameLine();
    if (ui::Knob("FADE", &d.pad.fadeSec, 0.3f, 12.f, 4.f, "%.1f s", true)) dirty = true;
    ImGui::SameLine();
    if (ui::Knob("DELAY", &d.padDelay, 0.f, 1.f, 0.f, "%.0f%%", false, 100.f)) dirty = true;
    ImGui::SameLine();
    if (ui::KnobInt("DIVISÃO", &d.padSplit, 36, 72, 55, splitText)) dirty = true;
}

void App::drawFx(float dpi) {
    Sound& d = s.sound;
    ui::PanelTitle("REVERB", fontTitle);
    const float bw = ImGui::GetContentRegionAvail().x / 3.f - ImGui::GetStyle().ItemSpacing.x * 0.67f;
    for (int i = 0; i < AmbienceReverb::kNumPresets; ++i) {
        if (i % 3) ImGui::SameLine();
        if (ui::Toggle(kReverbNames[i], d.reverbType == i, ImVec2(bw, 26 * dpi))) {
            d.reverbType = i;
            d.rev = AmbienceReverb::preset(i);
            dirty = true;
        }
    }
    ImGui::Spacing();
    ui::fitKnobs(4);
    if (ui::Knob("DURAÇÃO", &d.rev.decaySec, 0.3f, 20.f, 2.8f, "%.1f s", true)) dirty = true;
    ImGui::SameLine();
    if (ui::Knob("PRÉ-DELAY", &d.rev.preDelayMs, 0.f, 200.f, 25.f, "%.0f ms")) dirty = true;
    ImGui::SameLine();
    if (ui::Knob("TAMANHO", &d.rev.size, 0.4f, 2.4f, 1.f, "%.2f")) dirty = true;
    ImGui::SameLine();
    float bright = 1.f - d.rev.damping;
    if (ui::Knob("BRILHO", &bright, 0.f, 1.f, 0.6f, "%.0f%%", false, 100.f)) { d.rev.damping = 1.f - bright; dirty = true; }
    if (ui::Knob("MODULAÇÃO", &d.rev.modulation, 0.f, 1.f, 0.3f, "%.0f%%", false, 100.f)) dirty = true;
    ImGui::SameLine();
    if (ui::Knob("SHIMMER", &d.rev.shimmer, 0.f, 1.f, 0.f, "%.0f%%", false, 100.f)) dirty = true;
    ImGui::SameLine();
    if (ui::Knob("CORTE", &d.rev.lowCutHz, 20.f, 600.f, 150.f, "%.0f Hz", true)) dirty = true;

    ImGui::Spacing();
    ui::PanelTitle("DELAY", fontTitle);
    ui::fitKnobs(4);
    if (ui::Knob("TEMPO", &d.dly.timeMs, 50.f, 1000.f, 375.f, "%.0f ms", true)) dirty = true;
    ImGui::SameLine();
    if (ui::Knob("REPETIÇÕES", &d.dly.feedback, 0.f, 0.9f, 0.35f, "%.0f%%", false, 100.f)) dirty = true;
    ImGui::SameLine();
    if (ui::Knob("TOM", &d.dly.tone, 0.f, 1.f, 0.5f, "%.0f%%", false, 100.f)) dirty = true;
    ImGui::SetNextItemWidth(80 * dpi);
    if (ImGui::DragInt("BPM", &s.bpm, 0.5f, 40, 220)) dirty = true;
    ImGui::SameLine();
    if (ui::Toggle("1/4", false)) { d.dly.timeMs = 60000.f / s.bpm; dirty = true; }
    ImGui::SameLine();
    if (ui::Toggle("1/8 pont.", false)) { d.dly.timeMs = 45000.f / s.bpm; dirty = true; }
    ImGui::SameLine();
    if (ui::Toggle("1/8", false)) { d.dly.timeMs = 30000.f / s.bpm; dirty = true; }
}

void App::handlePcKeyboard() {
    if (!s.pcKeyboard || ImGui::GetIO().WantTextInput) return;
    for (size_t i = 0; i < sizeof(kPcKeys) / sizeof(kPcKeys[0]); ++i) {
        const bool down = ImGui::IsKeyDown(kPcKeys[i].key);
        if (down != pcKeyDown[i]) {
            host.sendMidi(down ? 0x90 : 0x80, static_cast<uint8_t>(kPcKeys[i].note), down ? 90 : 0);
            pcKeyDown[i] = down;
        }
    }
}

void App::draw() {
    const float dpi = ui::scale();
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                        ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
    drawHeader(dpi);

    // Paineis
    const float pad = 10 * dpi;
    const float footer = 120 * dpi;
    const float bodyH = ImGui::GetContentRegionAvail().y - footer;
    const float totalW = ImGui::GetContentRegionAvail().x - pad * 4;
    const float widths[3] = {totalW * 0.27f, totalW * 0.40f, totalW * 0.33f};
    ImGui::SetCursorPosX(pad);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::ColorConvertU32ToFloat4(ui::kPanel));
    ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(ui::kPanelEdge));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8 * dpi);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12 * dpi, 10 * dpi));
    const ImGuiChildFlags cf = ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding;
    ImGui::BeginChild("piano", ImVec2(widths[0], bodyH), cf);
    drawPiano(dpi);
    ImGui::EndChild();
    ImGui::SameLine(0, pad);
    ImGui::BeginChild("pad", ImVec2(widths[1], bodyH), cf);
    drawPad(dpi);
    ImGui::EndChild();
    ImGui::SameLine(0, pad);
    ImGui::BeginChild("fx", ImVec2(widths[2], bodyH), cf);
    drawFx(dpi);
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);

    // Teclado na tela (clique para tocar) + barra de status.
    ImGui::SetCursorPos(ImVec2(pad, ImGui::GetCursorPosY() + 8 * dpi));
    ImGui::BeginChild("kbd", ImVec2(ImGui::GetContentRegionAvail().x - pad, 82 * dpi));
    const int padKey = host.engine.pad().playing.load() ? host.engine.pad().soundingKey.load() : -1;
    const int clicked = ui::Keyboard(36, 96, [](int n, void* u) { return static_cast<PianoEngine*>(u)->keyHeld(n); },
                                     &host.engine, padKey, 80 * dpi);
    if (clicked >= 0) {
        mouseNote = clicked;
        host.sendMidi(0x90, static_cast<uint8_t>(clicked), 90);
    }
    if (mouseNote >= 0 && !ImGui::IsMouseDown(0)) {
        host.sendMidi(0x80, static_cast<uint8_t>(mouseNote), 0);
        mouseNote = -1;
    }
    ImGui::EndChild();

    const AudioStats a = host.audioStats();
    const auto midi = host.midiInputs();
    ImGui::SetCursorPosX(pad);
    std::string midiText = midi.empty() ? "MIDI: nenhum teclado (conecte via USB)" : "MIDI: " + midi[0];
    if (midi.size() > 1) midiText += " +" + std::to_string(midi.size() - 1);
    ImGui::TextColored(midi.empty() ? ImVec4(0.9f, 0.45f, 0.45f, 1.f) : ImVec4(0.35f, 0.78f, 0.4f, 1.f), "%s", midiText.c_str());
    ImGui::SameLine(0, 24 * dpi);
    if (a.running) {
        const float ms = a.sampleRate ? a.periodFrames * a.periods * 1000.f / a.sampleRate : 0.f;
        ImGui::TextColored(ImVec4(0.6f, 0.62f, 0.66f, 1.f), "Áudio: %d Hz · buffer %.1f ms · %s%s", a.sampleRate, ms,
                           a.backend.c_str(), a.exclusive ? " exclusivo" : "");
    } else {
        ImGui::TextColored(ImVec4(0.9f, 0.45f, 0.45f, 1.f), "Áudio: %s", a.error.empty() ? "desligado" : a.error.c_str());
    }
    ImGui::SameLine(0, 24 * dpi);
    ImGui::TextColored(ImVec4(0.6f, 0.62f, 0.66f, 1.f), "%d vozes · pedal %s", host.engine.activeVoices.load(),
                       host.engine.sustainDown.load() ? "ON" : "off");
    if (!toast.empty() && GetTickCount() < toastUntil) {
        ImGui::SameLine(0, 24 * dpi);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ui::kAccent), "%s", toast.c_str());
    }
    ImGui::End();
    handlePcKeyboard();
}

// ---------------------------------------------------------------------------
// Autoteste sem interface (CI num Windows real)
// ---------------------------------------------------------------------------

FILE* gSelfTestLog = nullptr;

LONG WINAPI selfTestCrash(EXCEPTION_POINTERS* e) {
    if (gSelfTestLog) {
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const auto addr = reinterpret_cast<uintptr_t>(e->ExceptionRecord->ExceptionAddress);
        std::fprintf(gSelfTestLog, "CRASH codigo=0x%08lx endereco=0x%llx (0x%llx relativo ao exe)\n",
                     static_cast<unsigned long>(e->ExceptionRecord->ExceptionCode),
                     static_cast<unsigned long long>(addr), static_cast<unsigned long long>(addr - base));
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

int runSelfTest(const std::string& assets, FILE* log) {
    int failures = 0;
    PianoHost host(assets);
    const auto devices = host.outputDevices();
    const bool audioOk = host.startAudio("", false, 5);
    Sleep(500);
    const AudioStats a = host.audioStats();
    std::fprintf(log, "dispositivos de saida: %zu\naudio: %s %s\n", devices.size(), audioOk ? "aberto" : "nao abriu", a.error.c_str());
    host.scanMidi();
    std::fprintf(log, "entradas MIDI: %zu\n", host.midiInputs().size());
    host.stopAudio();  // daqui em diante o teste renderiza direto, sem placa de som

    host.engine.prepare(48000.f);
    std::vector<float> buf(2 * 480);
    const char* names[] = {"Piano de cauda (4 camadas)", "Rhodes", "Piano completo (16 camadas)"};
    for (int inst = 0; inst < 3; ++inst) {
        const DWORD t0 = GetTickCount();
        std::fprintf(log, "carregando %s...\n", names[inst]);
        host.loadInstrument(static_cast<PianoHost::Instrument>(inst), 4);
        while (host.loadState() == 1 && GetTickCount() - t0 < 180000) Sleep(50);
        if (host.loadState() != 2) { std::fprintf(log, "FALHOU: %s nao carregou\n", names[inst]); ++failures; continue; }
        host.engine.render(buf.data(), 480);  // o motor adota o timbre no inicio de um bloco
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
        std::fprintf(log, "%s: %s | %.0f MB, carregado em %.1f s, pico %.3f\n", ok ? "OK" : "FALHOU", names[inst],
                     host.bankMb(), (GetTickCount() - t0) / 1000.0, peak);
        failures += !ok;
    }

    // Pads embutidos: escaneia, carrega o primeiro pacote, toca G e troca para D.
    host.scanPadPacks({});
    const auto packs = host.padPacks();
    std::fprintf(log, "pacotes de pad: %zu\n", packs.size());
    for (const auto& p : packs) std::fprintf(log, "  - %s (%d/12 tons)\n", p.name.c_str(), p.keysFound);
    if (packs.size() < 3) { std::fprintf(log, "FALHOU: esperava 3 pacotes embutidos\n"); ++failures; }
    if (!packs.empty()) {
        host.selectPadPack(0, 7);
        const DWORD t0 = GetTickCount();
        while (host.padKeysLoaded() < 12 && GetTickCount() - t0 < 60000) Sleep(50);
        DronePad& pad = host.engine.pad();
        host.engine.setPadParams({0.8f, 1.f, 1.f, 1.f, 80.f});
        host.engine.setReverbParams(AmbienceReverb::preset(AmbienceReverb::Shimmer));
        pad.requestedKey = 7;
        pad.playing = true;
        float peak = 0.f;
        bool finite = true;
        for (int b = 0; b < 300; ++b) {
            if (b == 150) pad.requestedKey = 2;
            host.engine.render(buf.data(), 480);
            for (float x : buf) { finite &= std::isfinite(x); peak = std::max(peak, std::fabs(x)); }
        }
        const bool ok = finite && peak > 0.005f && peak <= 1.f && pad.soundingKey.load() == 2;
        std::fprintf(log, "%s: pad %s | %d tons carregados em %.1f s, pico %.3f, tom soando %d\n", ok ? "OK" : "FALHOU",
                     packs[0].name.c_str(), host.padKeysLoaded(), (GetTickCount() - t0) / 1000.0, peak,
                     pad.soundingKey.load());
        failures += !ok;
        pad.playing = false;
        for (int b = 0; b < 600; ++b) host.engine.render(buf.data(), 480);
    }
    std::fprintf(log, "presets: %zu\n", listPresets().size());
    std::fprintf(log, "encerrando...\n");
    return failures;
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
            mm->ptMinTrackSize.x = 980;
            mm->ptMinTrackSize.y = 640;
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
    // Pasta "assets" ao lado do .exe.
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring dir(exe);
    dir = dir.substr(0, dir.find_last_of(L"\\/"));
    char assets[MAX_PATH * 3];
    WideCharToMultiByte(CP_UTF8, 0, (dir + L"\\assets").c_str(), -1, assets, sizeof(assets), nullptr, nullptr);

    if (wcsstr(GetCommandLineW(), L"--selftest")) {
        gSelfTestLog = _wfopen((dir + L"\\selftest.log").c_str(), L"w");
        if (!gSelfTestLog) return 2;
        setvbuf(gSelfTestLog, nullptr, _IONBF, 0);
        SetUnhandledExceptionFilter(selfTestCrash);
        std::fprintf(gSelfTestLog, "assets: %s\n", assets);
        const int failures = runSelfTest(assets, gSelfTestLog);
        std::fprintf(gSelfTestLog, "RESULTADO: %s\n", failures ? "FALHOU" : "OK");
        std::fclose(gSelfTestLog);
        return failures ? 1 : 0;
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    timeBeginPeriod(1);
    ImGui_ImplWin32_EnableDpiAwareness();
    const float dpi = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY));
    ui::setScale(dpi);

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int winW = std::min(static_cast<int>(1220 * dpi), static_cast<int>(work.right - work.left));
    const int winH = std::min(static_cast<int>(800 * dpi), static_cast<int>(work.bottom - work.top));
    WNDCLASSEXW wc{sizeof(wc), CS_CLASSDC, wndProc, 0, 0, inst, LoadIconW(inst, L"APPICON"),
                   LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, L"PianoMIDI", nullptr};
    RegisterClassExW(&wc);
    const int winX = work.left + std::max(0, static_cast<int>(work.right - work.left) - winW) / 2;
    const int winY = work.top + std::max(0, static_cast<int>(work.bottom - work.top) - winH) / 2;
    HWND hwnd = CreateWindowW(wc.lpszClassName, L"Piano MIDI", WS_OVERLAPPEDWINDOW, winX, winY, winW, winH, nullptr,
                              nullptr, inst, nullptr);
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
    const ImWchar* ranges = io.Fonts->GetGlyphRangesDefault();
    ImFont* fontBody = nullptr;
    ImFont* fontTitle = nullptr;
    ImFont* fontBig = nullptr;
    if (GetFileAttributesW(L"C:\\Windows\\Fonts\\segoeui.ttf") != INVALID_FILE_ATTRIBUTES) {
        fontBody = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 16.f * dpi, nullptr, ranges);
        const char* bold = GetFileAttributesW(L"C:\\Windows\\Fonts\\seguisb.ttf") != INVALID_FILE_ATTRIBUTES
                               ? "C:\\Windows\\Fonts\\seguisb.ttf" : "C:\\Windows\\Fonts\\segoeui.ttf";
        fontTitle = io.Fonts->AddFontFromFileTTF(bold, 15.f * dpi, nullptr, ranges);
        fontBig = io.Fonts->AddFontFromFileTTF(bold, 26.f * dpi, nullptr, ranges);
    }
    if (!fontBody) {
        fontBody = io.Fonts->AddFontDefault();
        fontTitle = fontBig = fontBody;
        io.FontGlobalScale = dpi;
    }
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.ScaleAllSizes(dpi);
    style.FrameRounding = 5.f * dpi;
    style.GrabRounding = 5.f * dpi;
    style.PopupRounding = 6.f * dpi;
    style.WindowRounding = 0.f;
    style.FramePadding = ImVec2(8 * dpi, 5 * dpi);
    style.ItemSpacing = ImVec2(8 * dpi, 6 * dpi);
    ImVec4* col = style.Colors;
    col[ImGuiCol_WindowBg] = ImVec4(0.085f, 0.088f, 0.10f, 1.f);
    col[ImGuiCol_PopupBg] = ImVec4(0.12f, 0.125f, 0.14f, 1.f);
    col[ImGuiCol_FrameBg] = ImVec4(0.16f, 0.17f, 0.19f, 1.f);
    col[ImGuiCol_FrameBgHovered] = ImVec4(0.22f, 0.23f, 0.26f, 1.f);
    col[ImGuiCol_FrameBgActive] = ImVec4(0.26f, 0.27f, 0.30f, 1.f);
    col[ImGuiCol_Button] = ImVec4(0.17f, 0.18f, 0.21f, 1.f);
    col[ImGuiCol_ButtonHovered] = ImVec4(0.25f, 0.26f, 0.30f, 1.f);
    col[ImGuiCol_ButtonActive] = ImVec4(1.f, 0.62f, 0.f, 1.f);
    col[ImGuiCol_Header] = ImVec4(1.f, 0.70f, 0.f, 0.35f);
    col[ImGuiCol_HeaderHovered] = ImVec4(1.f, 0.70f, 0.f, 0.5f);
    col[ImGuiCol_HeaderActive] = ImVec4(1.f, 0.70f, 0.f, 0.7f);
    col[ImGuiCol_SliderGrab] = ImVec4(1.f, 0.70f, 0.f, 1.f);
    col[ImGuiCol_SliderGrabActive] = ImVec4(1.f, 0.78f, 0.2f, 1.f);
    col[ImGuiCol_CheckMark] = ImVec4(1.f, 0.70f, 0.f, 1.f);
    col[ImGuiCol_PlotHistogram] = ImVec4(1.f, 0.70f, 0.f, 1.f);
    col[ImGuiCol_Separator] = ImVec4(0.25f, 0.26f, 0.29f, 1.f);
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(gDevice, gContext);

    PianoHost host(assets);
    App app(host);
    app.hwnd = hwnd;
    app.fontTitle = fontTitle;
    app.fontBig = fontBig;
    app.s = loadSettings();
    app.presets = listPresets();
    host.scanPadPacks(app.s.padFolders);
    app.packs = host.padPacks();
    host.startAudio(app.s.device, app.s.exclusive, app.s.bufferMs);
    host.scanMidi();
    app.devices = host.outputDevices();
    app.apply();
    DWORD lastScan = GetTickCount();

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
            host.tick();
            lastScan = GetTickCount();
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        ImGui::PushFont(fontBody);
        app.draw();
        ImGui::PopFont();
        if (app.dirty) {
            app.apply();
            app.dirty = false;
        }
        if (app.saveNeeded && !ImGui::IsAnyItemActive()) {
            saveSettings(app.s);
            app.saveNeeded = false;
        }

        ImGui::Render();
        const float clear[4] = {0.085f, 0.088f, 0.10f, 1.f};
        gContext->OMSetRenderTargets(1, &gTarget, nullptr);
        gContext->ClearRenderTargetView(gTarget, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        gSwapChain->Present(1, 0);
    }

    saveSettings(app.s);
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
