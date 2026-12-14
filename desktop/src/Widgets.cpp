#include "Widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "../third_party/imgui/imgui_internal.h"

namespace ui {
namespace {
float gScale = 1.f;
constexpr float kPi = 3.14159265f;
constexpr float kArcStart = kPi * 0.75f;  // 135 graus
constexpr float kArcEnd = kPi * 2.25f;    // 405 graus
}  // namespace

float gKnobSize = 46.f;

void setScale(float dpi) { gScale = dpi; gKnobSize = 46.f * dpi; }

void fitKnobs(int perRow) {
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float slot = (ImGui::GetContentRegionAvail().x - spacing * (perRow - 1)) / perRow;
    gKnobSize = std::clamp(slot / 1.45f, 26.f * gScale, 46.f * gScale);
}
float scale() { return gScale; }

static bool knobBehavior(const char* label, float* t, float tDef, float size, ImVec2* center, bool* active) {
    ImGuiIO& io = ImGui::GetIO();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float w = size * 1.45f;
    const float h = size + ImGui::GetTextLineHeight() * 2.1f;
    ImGui::PushID(label);
    ImGui::InvisibleButton("##knob", ImVec2(w, h));
    ImGui::PopID();
    bool changed = false;
    *active = ImGui::IsItemActive();
    if (*active && io.MouseDelta.y != 0.f) {
        const float speed = io.KeyShift ? 0.0008f : 0.005f;
        *t = std::clamp(*t - io.MouseDelta.y * speed, 0.f, 1.f);
        changed = true;
    }
    if (ImGui::IsItemHovered() && io.MouseWheel != 0.f) {
        *t = std::clamp(*t + io.MouseWheel * (io.KeyShift ? 0.005f : 0.03f), 0.f, 1.f);
        changed = true;
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
        *t = tDef;
        changed = true;
    }
    if (ImGui::IsItemHovered() || *active) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    *center = ImVec2(pos.x + w * 0.5f, pos.y + size * 0.5f + 2.f);
    return changed;
}

static void knobDraw(const char* label, float t, const char* valueText, float size, ImVec2 c, bool active, bool hovered) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float r = size * 0.5f;
    const float a = kArcStart + (kArcEnd - kArcStart) * t;
    // corpo com leve relevo
    dl->AddCircleFilled(ImVec2(c.x, c.y + 2.f), r * 0.78f, IM_COL32(0, 0, 0, 90), 40);
    dl->AddCircleFilled(c, r * 0.78f, kKnobBody, 40);
    dl->AddCircle(c, r * 0.78f, IM_COL32(80, 82, 92, 255), 40, 1.5f);
    // trilho e valor
    dl->PathArcTo(c, r * 0.95f, kArcStart, kArcEnd, 40);
    dl->PathStroke(kTrack, 0, 3.f * gScale);
    dl->PathArcTo(c, r * 0.95f, kArcStart, a, 40);
    dl->PathStroke(active || hovered ? kAccent : IM_COL32(230, 160, 0, 255), 0, 3.f * gScale);
    // ponteiro
    const ImVec2 p1(c.x + std::cos(a) * r * 0.25f, c.y + std::sin(a) * r * 0.25f);
    const ImVec2 p2(c.x + std::cos(a) * r * 0.68f, c.y + std::sin(a) * r * 0.68f);
    dl->AddLine(p1, p2, kText, 2.5f * gScale);
    // rotulo e valor
    const float lineH = ImGui::GetTextLineHeight();
    ImVec2 ts = ImGui::CalcTextSize(label);
    dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y + r + 2.f), kTextDim, label);
    ts = ImGui::CalcTextSize(valueText);
    dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y + r + 2.f + lineH), active || hovered ? kAccent : kText, valueText);
}

bool Knob(const char* label, float* v, float min, float max, float def, const char* fmt, bool log, float display) {
    const float size = gKnobSize;
    auto toT = [&](float x) {
        return log ? std::log(x / min) / std::log(max / min) : (x - min) / (max - min);
    };
    auto fromT = [&](float t) { return log ? min * std::pow(max / min, t) : min + t * (max - min); };
    float t = std::clamp(toT(*v), 0.f, 1.f);
    ImVec2 c;
    bool active;
    const bool changed = knobBehavior(label, &t, std::clamp(toT(def), 0.f, 1.f), size, &c, &active);
    if (changed) *v = fromT(t);
    char buf[48];
    std::snprintf(buf, sizeof(buf), fmt, *v * display);
    knobDraw(label, t, buf, size, c, active, ImGui::IsItemHovered());
    return changed;
}

bool KnobInt(const char* label, int* v, int min, int max, int def, const char* (*text)(int)) {
    const float size = gKnobSize;
    float t = static_cast<float>(*v - min) / static_cast<float>(max - min);
    ImVec2 c;
    bool active;
    const bool changed = knobBehavior(label, &t, static_cast<float>(def - min) / (max - min), size, &c, &active);
    const int nv = min + static_cast<int>(std::lround(t * (max - min)));
    const bool stepped = nv != *v;
    if (changed) *v = nv;
    knobDraw(label, static_cast<float>(*v - min) / (max - min), text(*v), size, c, active, ImGui::IsItemHovered());
    return stepped;
}

bool Toggle(const char* label, bool on, ImVec2 size) {
    ImGui::PushStyleColor(ImGuiCol_Button, on ? ImVec4(1.f, 0.70f, 0.f, 0.90f) : ImVec4(0.17f, 0.18f, 0.21f, 1.f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, on ? ImVec4(1.f, 0.76f, 0.15f, 1.f) : ImVec4(0.25f, 0.26f, 0.30f, 1.f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1.f, 0.62f, 0.f, 1.f));
    ImGui::PushStyleColor(ImGuiCol_Text, on ? ImVec4(0.08f, 0.08f, 0.09f, 1.f) : ImVec4(0.88f, 0.88f, 0.9f, 1.f));
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopStyleColor(4);
    return pressed;
}

void PanelTitle(const char* title, ImFont* font) {
    ImGui::PushFont(font);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(kAccent));
    ImGui::TextUnformatted(title);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddLine(p, ImVec2(p.x + ImGui::GetContentRegionAvail().x, p.y), kPanelEdge, 1.f);
    ImGui::Dummy(ImVec2(0, 4.f * gScale));
}

void Meter(float level, float width, float height) {
    static float hold = 0.f;
    static float smooth = 0.f;
    smooth = std::max(level, smooth * 0.92f);
    hold = std::max(level, hold * 0.985f);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + width, p.y + height), IM_COL32(15, 15, 17, 255), 3.f);
    auto x = [&](float v) {  // escala em dB: -48..0
        const float db = 20.f * std::log10(std::max(v, 1e-5f));
        return p.x + width * std::clamp((db + 48.f) / 48.f, 0.f, 1.f);
    };
    const float xv = x(smooth);
    const float xYellow = x(0.5f), xRed = x(0.89f);
    dl->AddRectFilled(p, ImVec2(std::min(xv, xYellow), p.y + height), IM_COL32(60, 190, 90, 255), 3.f);
    if (xv > xYellow) dl->AddRectFilled(ImVec2(xYellow, p.y), ImVec2(std::min(xv, xRed), p.y + height), IM_COL32(240, 200, 40, 255));
    if (xv > xRed) dl->AddRectFilled(ImVec2(xRed, p.y), ImVec2(xv, p.y + height), IM_COL32(235, 70, 60, 255));
    const float xh = x(hold);
    dl->AddLine(ImVec2(xh, p.y), ImVec2(xh, p.y + height), kText, 1.5f);
    ImGui::Dummy(ImVec2(width, height));
}

int Keyboard(int firstNote, int lastNote, bool (*held)(int, void*), void* user, int padKey, float height) {
    auto isBlack = [](int n) { const int k = n % 12; return k == 1 || k == 3 || k == 6 || k == 8 || k == 10; };
    int whites = 0;
    for (int n = firstNote; n <= lastNote; ++n) whites += !isBlack(n);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const float ww = width / whites;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::InvisibleButton("##keyboard", ImVec2(width, height));
    const bool clicked = ImGui::IsItemClicked();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    int hit = -1;
    // brancas
    int wi = 0;
    for (int n = firstNote; n <= lastNote; ++n) {
        if (isBlack(n)) continue;
        const ImVec2 a(p.x + wi * ww, p.y), b(p.x + (wi + 1) * ww - 1.f, p.y + height);
        const bool on = held(n, user);
        dl->AddRectFilled(a, b, on ? kAccent : IM_COL32(236, 236, 240, 255), 3.f, ImDrawFlags_RoundCornersBottom);
        if (padKey >= 0 && n % 12 == padKey) dl->AddRectFilled(ImVec2(a.x + 3, b.y - 7 * gScale), ImVec2(b.x - 3, b.y - 3), kAccentDim, 2.f);
        if (n % 12 == 0) {
            char lbl[8];
            std::snprintf(lbl, sizeof(lbl), "C%d", n / 12 - 1);
            dl->AddText(ImVec2(a.x + 3, b.y - 22 * gScale), IM_COL32(120, 120, 130, 255), lbl);
        }
        if (mouse.x >= a.x && mouse.x < b.x && mouse.y >= a.y && mouse.y < b.y) hit = n;
        ++wi;
    }
    // pretas por cima
    wi = 0;
    for (int n = firstNote; n <= lastNote; ++n) {
        if (!isBlack(n)) { ++wi; continue; }
        const float cx = p.x + wi * ww;
        const ImVec2 a(cx - ww * 0.32f, p.y), b(cx + ww * 0.32f, p.y + height * 0.62f);
        const bool on = held(n, user);
        dl->AddRectFilled(a, b, on ? kAccent : IM_COL32(25, 25, 28, 255), 2.f, ImDrawFlags_RoundCornersBottom);
        if (padKey >= 0 && n % 12 == padKey) dl->AddRectFilled(ImVec2(a.x + 2, b.y - 6 * gScale), ImVec2(b.x - 2, b.y - 2), kAccent, 2.f);
        if (mouse.x >= a.x && mouse.x < b.x && mouse.y >= a.y && mouse.y < b.y) hit = n;
    }
    return clicked ? hit : -1;
}

}  // namespace ui
