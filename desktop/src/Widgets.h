#pragma once

// Controles no estilo de plugin VST desenhados com Dear ImGui.

#include "../third_party/imgui/imgui.h"

namespace ui {

// Cores do tema.
inline const ImU32 kAccent = IM_COL32(255, 179, 0, 255);
inline const ImU32 kAccentDim = IM_COL32(255, 179, 0, 90);
inline const ImU32 kPanel = IM_COL32(28, 29, 33, 255);
inline const ImU32 kPanelEdge = IM_COL32(52, 54, 60, 255);
inline const ImU32 kText = IM_COL32(225, 225, 230, 255);
inline const ImU32 kTextDim = IM_COL32(140, 142, 150, 255);
inline const ImU32 kKnobBody = IM_COL32(44, 46, 52, 255);
inline const ImU32 kTrack = IM_COL32(64, 66, 74, 255);

void setScale(float dpi);
float scale();

// Ajusta o tamanho dos knobs para caber 'perRow' na largura disponivel do painel.
void fitKnobs(int perRow);

// Knob: arraste para cima/baixo (Shift = ajuste fino), roda do mouse, duplo clique volta ao padrao.
// 'display' multiplica o valor so na exibicao (ex.: 100 para mostrar 0..1 como porcentagem).
bool Knob(const char* label, float* v, float min, float max, float def, const char* fmt, bool log = false,
          float display = 1.f);
bool KnobInt(const char* label, int* v, int min, int max, int def, const char* (*text)(int));

// Botao que fica aceso quando 'on'.
bool Toggle(const char* label, bool on, ImVec2 size = ImVec2(0, 0));

// Cabecalho de painel (titulo em destaque com linha).
void PanelTitle(const char* title, ImFont* font);

// Medidor de nivel horizontal (0..1, com pico).
void Meter(float level, float width, float height);

// Teclado: destaca as teclas tocadas e o tom do pad. Retorna a nota clicada (ou -1).
int Keyboard(int firstNote, int lastNote, bool (*held)(int, void*), void* user, int padKey, float height);

}  // namespace ui
