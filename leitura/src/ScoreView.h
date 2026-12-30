#pragma once

// Desenha uma partitura (musica::Score) com Dear ImGui e a fonte Bravura (SMuFL).

#include <functional>
#include <string>
#include <vector>

#include "../../desktop/third_party/imgui/imgui.h"
#include "../core/Music.h"

struct ScoreStyle {
    ImU32 ink = IM_COL32(24, 32, 44, 255);
    ImU32 line = IM_COL32(120, 130, 145, 255);
    ImU32 soft = IM_COL32(110, 120, 136, 255);
};

class ScoreView {
public:
    static ImFont* music;  // Bravura
    static ImFont* text;   // cifras, dedilhado, nomes

    // Calcula posicoes para a largura dada; 'space' = distancia entre duas linhas da pauta.
    void layout(const musica::Score& score, float width, float space, bool names, musica::Naming naming);
    float height() const { return height_; }
    float width() const { return usedWidth_; }

    // color(nota, altura) devolve a cor da nota (0 = tinta normal).
    using Colors = std::function<ImU32(int, int)>;
    void draw(ImDrawList* dl, ImVec2 origin, const ScoreStyle& st, const Colors& color = nullptr) const;
    // Faixa vertical na posicao 'tick' (fracionaria).
    void drawCursor(ImDrawList* dl, ImVec2 origin, double tick, ImU32 color) const;
    // Topo e base (relativos a origem) do sistema que contem 'tick'.
    void systemSpan(double tick, float& top, float& bottom) const;

private:
    struct Glyph { float x = 0; int accidental = 0; bool flip = false; };  // 1 = bemol, 2 = bequadro, 3 = sustenido
    struct Placed { float x = 0; int system = 0; std::vector<Glyph> heads; };
    struct Column { int tick; float x; int system; };
    struct Measure { float x, w; int system; };
    struct System { float top, bottom, y[2], right; int first, last; };

    float staffY(int staff, int diatonic) const;  // relativo ao topo da pauta
    void glyph(ImDrawList* dl, unsigned code, ImVec2 baseline, ImU32 col, float scale = 1.f) const;
    void drawNotes(ImDrawList* dl, ImVec2 o, const ScoreStyle& st, const Colors& color) const;
    float locate(double tick, int& system) const;

    musica::Score score_;
    std::vector<Placed> placed_;
    std::vector<Column> columns_;
    std::vector<Measure> measures_;
    std::vector<System> systems_;
    float s_ = 10, height_ = 0, usedWidth_ = 0;
    bool names_ = false;
    musica::Naming naming_ = musica::Naming::Both;
};
