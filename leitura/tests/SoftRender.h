#pragma once
// Rasteriza a saida do Dear ImGui na CPU e grava em PPM: ve a tela do app sem Windows nem GPU.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "../../desktop/third_party/imgui/imgui.h"

inline void renderToFile(ImDrawData* dd, const char* path, ImU32 background) {
    const int W = static_cast<int>(dd->DisplaySize.x), H = static_cast<int>(dd->DisplaySize.y);
    std::vector<float> px(W * H * 3);
    for (int i = 0; i < W * H; ++i) for (int c = 0; c < 3; ++c) px[i * 3 + c] = (background >> (8 * c)) & 255;
    unsigned char* tex; int tw, th;
    ImGui::GetIO().Fonts->GetTexDataAsAlpha8(&tex, &tw, &th);
    for (int l = 0; l < dd->CmdListsCount; ++l) {
        const ImDrawList* dl = dd->CmdLists[l];
        for (const auto& cmd : dl->CmdBuffer) {
            const int cx0 = std::max(0, (int)cmd.ClipRect.x), cy0 = std::max(0, (int)cmd.ClipRect.y);
            const int cx1 = std::min(W, (int)cmd.ClipRect.z), cy1 = std::min(H, (int)cmd.ClipRect.w);
            for (unsigned e = 0; e + 2 < cmd.ElemCount; e += 3) {
                const ImDrawVert* v[3];
                for (int k = 0; k < 3; ++k) v[k] = &dl->VtxBuffer[cmd.VtxOffset + dl->IdxBuffer[cmd.IdxOffset + e + k]];
                const float area = (v[1]->pos.x - v[0]->pos.x) * (v[2]->pos.y - v[0]->pos.y) - (v[2]->pos.x - v[0]->pos.x) * (v[1]->pos.y - v[0]->pos.y);
                if (std::fabs(area) < 1e-6f) continue;
                auto mn = [&](float a, float b, float c) { return (int)std::floor(std::min({a, b, c})); };
                auto mx = [&](float a, float b, float c) { return (int)std::ceil(std::max({a, b, c})); };
                const int x0 = std::max(cx0, mn(v[0]->pos.x, v[1]->pos.x, v[2]->pos.x)), x1 = std::min(cx1, mx(v[0]->pos.x, v[1]->pos.x, v[2]->pos.x));
                const int y0 = std::max(cy0, mn(v[0]->pos.y, v[1]->pos.y, v[2]->pos.y)), y1 = std::min(cy1, mx(v[0]->pos.y, v[1]->pos.y, v[2]->pos.y));
                for (int y = y0; y < y1; ++y)
                    for (int x = x0; x < x1; ++x) {
                        const float fx = x + 0.5f, fy = y + 0.5f;
                        float w[3];
                        bool in = true;
                        for (int k = 0; k < 3; ++k) {
                            const ImVec2 a = v[(k + 1) % 3]->pos, b = v[(k + 2) % 3]->pos;
                            const float ex = (b.x - a.x) * (fy - a.y) - (b.y - a.y) * (fx - a.x);
                            w[k] = ex / area;
                            // regra do canto superior esquerdo: pixel na aresta pertence a um triangulo so
                            const float dx = (b.x - a.x) * (area > 0 ? 1 : -1), dy = (b.y - a.y) * (area > 0 ? 1 : -1);
                            if (w[k] < 0 || (w[k] == 0 && !(dy < 0 || (dy == 0 && dx > 0)))) { in = false; break; }
                        }
                        if (!in) continue;
                        float u = 0, t = 0, c[4] = {};
                        for (int k = 0; k < 3; ++k) {
                            u += w[k] * v[k]->uv.x; t += w[k] * v[k]->uv.y;
                            for (int q = 0; q < 4; ++q) c[q] += w[k] * ((v[k]->col >> (8 * q)) & 255);
                        }
                        const float sx = u * tw - 0.5f, sy = t * th - 0.5f;
                        const int ix = std::clamp((int)std::floor(sx), 0, tw - 2), iy = std::clamp((int)std::floor(sy), 0, th - 2);
                        const float ax = std::clamp(sx - ix, 0.f, 1.f), ay = std::clamp(sy - iy, 0.f, 1.f);
                        const float s = (tex[iy * tw + ix] * (1 - ax) + tex[iy * tw + ix + 1] * ax) * (1 - ay) +
                                        (tex[(iy + 1) * tw + ix] * (1 - ax) + tex[(iy + 1) * tw + ix + 1] * ax) * ay;
                        const float al = c[3] / 255 * s / 255;
                        for (int q = 0; q < 3; ++q) { float& d = px[(y * W + x) * 3 + q]; d += (c[q] - d) * al; }
                    }
            }
        }
    }
    FILE* f = std::fopen(path, "wb");
    std::fprintf(f, "P6 %d %d 255\n", W, H);
    std::vector<unsigned char> out(px.size());
    for (size_t i = 0; i < px.size(); ++i) out[i] = (unsigned char)std::clamp(px[i], 0.f, 255.f);
    std::fwrite(out.data(), 1, out.size(), f);
    std::fclose(f);
}
