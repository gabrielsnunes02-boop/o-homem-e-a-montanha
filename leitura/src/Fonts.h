#pragma once

#include <string>

#include "App.h"

// Carrega os textos e a fonte de notacao no tamanho certo para o monitor.
inline Fonts loadFonts(const std::string& dir, float dpi) {
    static const ImWchar latin[] = {0x20, 0xFF, 0x2010, 0x2026, 0x2190, 0x2193, 0};
    static const ImWchar notation[] = {0xE050, 0xE050, 0xE062, 0xE062, 0xE069, 0xE069, 0xE080, 0xE089, 0xE0A2, 0xE0A4, 0xE1E7, 0xE1E7,
                                       0xE240, 0xE243, 0xE260, 0xE262, 0xE4E3, 0xE4E7, 0};
    ImFontAtlas* a = ImGui::GetIO().Fonts;
    const std::string regular = dir + "/IBMPlexSans-Regular.ttf", semi = dir + "/IBMPlexSans-SemiBold.ttf";
    Fonts f{};
    f.body = a->AddFontFromFileTTF(regular.c_str(), 18 * dpi, nullptr, latin);
    f.bold = a->AddFontFromFileTTF(semi.c_str(), 18 * dpi, nullptr, latin);
    f.title = a->AddFontFromFileTTF(semi.c_str(), 25 * dpi, nullptr, latin);
    f.huge = a->AddFontFromFileTTF(semi.c_str(), 44 * dpi, nullptr, latin);
    ScoreView::text = f.title;
    ScoreView::music = a->AddFontFromFileTTF((dir + "/Bravura.otf").c_str(), 200 * dpi, nullptr, notation);
    return f;
}
