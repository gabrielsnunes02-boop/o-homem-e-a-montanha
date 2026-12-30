#include "ScoreView.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "../../desktop/third_party/imgui/imgui_internal.h"

using namespace musica;

ImFont* ScoreView::music = nullptr;
ImFont* ScoreView::text = nullptr;

namespace {
constexpr unsigned kGClef = 0xE050, kFClef = 0xE062, kPercClef = 0xE069, kTimeDigit = 0xE080;
constexpr unsigned kWhole = 0xE0A2, kHalf = 0xE0A3, kBlack = 0xE0A4, kDot = 0xE1E7;
constexpr unsigned kFlag8Up = 0xE240, kFlag8Down = 0xE241, kFlag16Up = 0xE242, kFlag16Down = 0xE243;
constexpr unsigned kRestWhole = 0xE4E3;
constexpr unsigned kAccidental[4] = {0, 0xE260, 0xE261, 0xE262};
constexpr float kHead = 1.18f;       // largura da cabeca de nota (em espacos)
constexpr float kGap = 5.6f;         // entre as duas pautas do sistema

int bottomLine(Clef c) { return c == Clef::Sol ? 30 : 18; }  // E4 e G2

}  // namespace

float ScoreView::staffY(int staff, int diatonic) const {
    if (score_.rhythm) return 2 * s_;
    return 4 * s_ - (diatonic - bottomLine(score_.clef[staff])) * s_ / 2;
}

void ScoreView::layout(const Score& score, float width, float space, bool names, Naming naming) {
    score_ = score;
    s_ = space;
    names_ = names && !score.rhythm;
    naming_ = naming;
    placed_.assign(score.notes.size(), {});
    columns_.clear();
    measures_.clear();
    systems_.clear();

    // Acidentes: a armadura vale por padrao; uma alteracao vale ate o fim do compasso.
    std::map<int, int> state[2];
    int lastMeasure = -1;
    for (size_t i = 0; i < score.notes.size(); ++i) {
        const Note& n = score.notes[i];
        if (n.measure != lastMeasure) { state[0].clear(); state[1].clear(); lastMeasure = n.measure; }
        for (size_t k = 0; k < n.pitches.size(); ++k) {
            const Pitch& p = n.pitches[k];
            Glyph g;
            auto& st = state[n.staff];
            const auto it = st.find(p.diatonic());
            const int now = it != st.end() ? it->second : keyAlter(score.fifths, p.step);
            if (p.alter != now && !n.tied && !score.rhythm) {
                g.accidental = p.alter < 0 ? 1 : p.alter == 0 ? 2 : 3;
                st[p.diatonic()] = p.alter;
            }
            placed_[i].heads.push_back(g);
        }
    }

    // Colunas de cada compasso e a largura natural.
    struct Col { int tick; float before, after; };
    std::vector<std::vector<Col>> cols(score.measures);
    for (size_t i = 0; i < score.notes.size(); ++i) {
        const Note& n = score.notes[i];
        auto& c = cols[n.measure];
        auto it = std::find_if(c.begin(), c.end(), [&](const Col& x) { return x.tick == n.start; });
        if (it == c.end()) { c.push_back({n.start, 0, 0}); it = c.end() - 1; }
        int acc = 0;
        for (const auto& g : placed_[i].heads) acc += g.accidental != 0;
        it->before = std::max(it->before, acc ? s_ * (0.5f + 0.95f * acc) : 0.f);
        float w = 0;
        if (names_ && !n.rest() && n.pitches.size() == 1)
            w = ImGui::CalcTextSize(pitchName(n.pitches[0], naming).c_str()).x / ImGui::GetFontSize() * 1.45f * s_ + 0.6f * s_;
        if (!n.chord.empty()) w = std::max(w, text->CalcTextSizeA(1.9f * s_, 1e9f, 0, n.chord.c_str()).x + 0.9f * s_);
        it->after = std::max(it->after, w);
    }
    std::vector<float> natural(score.measures, 0);
    std::vector<std::vector<float>> rel(score.measures);
    for (int m = 0; m < score.measures; ++m) {
        auto& c = cols[m];
        std::sort(c.begin(), c.end(), [](const Col& a, const Col& b) { return a.tick < b.tick; });
        float x = score.drill ? 0.3f * s_ : 1.1f * s_;
        for (size_t k = 0; k < c.size(); ++k) {
            x += c[k].before;
            rel[m].push_back(x);
            const int next = k + 1 < c.size() ? c[k + 1].tick : score.measureStart(m + 1);
            const float adv = s_ * (1.9f + 1.15f * std::log2(std::max(next - c[k].tick, 6) / 6.f));
            x += std::max(adv, c[k].after);
        }
        natural[m] = std::max(x, 5 * s_);
    }

    // Quebra em sistemas e justifica.
    const float keyW = std::abs(score.fifths) * 1.05f * s_;
    const float clefW = 3.6f * s_ + keyW + (score.fifths ? 0.6f * s_ : 0);
    const float timeW = score.drill ? 0 : 2.6f * s_;
    const float left = score.staves == 2 ? 1.6f * s_ : 0.2f * s_;
    usedWidth_ = 0;
    float y = 0;
    for (int m = 0; m < score.measures;) {
        const float prefix = left + clefW + (m == 0 ? timeW : 0);
        float sum = natural[m];
        int last = m;
        while (last + 1 < score.measures && prefix + sum + natural[last + 1] <= width) sum += natural[++last];
        // Evita um compasso sozinho na ultima linha.
        if (last == score.measures - 2 && last - m >= 2) sum -= natural[last--];
        const float free = (width - prefix) / sum;
        const bool lastLine = last == score.measures - 1;
        const float k = lastLine && free > 1.35f ? std::min(free, m == 0 ? 1.5f : 1.25f) : std::max(free, 0.6f);
        System sys{};
        sys.first = m;
        sys.last = last;
        const int si = static_cast<int>(systems_.size());
        float x = prefix;
        for (int j = m; j <= last; ++j) {
            measures_.push_back({x, natural[j] * k, si});
            for (size_t c = 0; c < cols[j].size(); ++c) columns_.push_back({cols[j][c].tick, x + rel[j][c] * k, si});
            x += natural[j] * k;
        }
        sys.right = x;
        usedWidth_ = std::max(usedWidth_, x);

        // Altura: folga para linhas suplementares, hastes, cifras e nomes.
        float up[2] = {-1.2f * s_, -1.2f * s_}, down[2] = {5.2f * s_, 5.2f * s_};
        bool chords = false, fingers = false;
        for (const auto& n : score.notes) {
            if (n.measure < m || n.measure > last) continue;
            chords |= !n.chord.empty();
            fingers |= n.finger > 0;
            for (const auto& p : n.pitches) {
                const float ny = staffY(n.staff, p.diatonic());
                up[n.staff] = std::min(up[n.staff], ny - (ny > 2 * s_ ? 3.6f : 1.0f) * s_);
                down[n.staff] = std::max(down[n.staff], ny + (ny <= 2 * s_ ? 3.6f : 1.0f) * s_);
            }
        }
        if (fingers) { up[0] -= 1.4f * s_; if (score.staves == 2) down[1] += 1.4f * s_; }
        if (chords || (m == 0 && score.swing)) up[0] -= 2.2f * s_;
        if (names_) down[0] += 2.0f * s_, down[1] += 2.0f * s_;
        sys.top = y;
        sys.y[0] = y - up[0];
        float bottom = sys.y[0] + down[0];
        if (score.staves == 2) {
            sys.y[1] = std::max(sys.y[0] + (4 + kGap) * s_, bottom - up[1] - 1.5f * s_);
            bottom = sys.y[1] + down[1];
        }
        sys.bottom = bottom;
        y = bottom + 1.2f * s_;
        systems_.push_back(sys);
        m = last + 1;
    }
    height_ = y;

    for (size_t i = 0; i < score.notes.size(); ++i) {
        const Note& n = score.notes[i];
        const auto it = std::find_if(columns_.begin(), columns_.end(), [&](const Column& c) { return c.tick == n.start; });
        placed_[i].x = it->x;
        placed_[i].system = it->system;
    }
}

void ScoreView::glyph(ImDrawList* dl, unsigned code, ImVec2 base, ImU32 col, float scale) const {
    // Desenha o quad direto: AddText arredondaria a posicao e a nota sairia da linha.
    const ImFontGlyph* g = music->FindGlyph(static_cast<ImWchar>(code));
    if (!g) return;
    // A cabeca de nota da Bravura mede 1,18 espaco: calibra por ela (o FontSize inclui
    // o ascendente enorme da fonte e nao corresponde ao em).
    const ImFontGlyph* head = music->FindGlyph(static_cast<ImWchar>(kBlack));
    const float k = kHead * s_ * scale / (head->X1 - head->X0);
    const float top = base.y - music->Ascent * k;
    dl->AddImage(music->ContainerAtlas->TexID, ImVec2(base.x + g->X0 * k, top + g->Y0 * k),
                 ImVec2(base.x + g->X1 * k, top + g->Y1 * k), ImVec2(g->U0, g->V0), ImVec2(g->U1, g->V1), col);
}

void ScoreView::draw(ImDrawList* dl, ImVec2 o, const ScoreStyle& st, const Colors& color) const {
    const float thin = std::max(1.f, s_ * 0.12f);
    for (size_t si = 0; si < systems_.size(); ++si) {
        const System& sys = systems_[si];
        const float x0 = o.x + (score_.staves == 2 ? 1.3f * s_ : 0);
        for (int f = 0; f < score_.staves; ++f) {
            const float y0 = o.y + sys.y[f];
            for (int l = 0; l < 5; ++l) {
                if (score_.rhythm && l != 2) continue;
                const float y = std::floor(y0 + l * s_) + 0.5f;
                dl->AddLine(ImVec2(x0, y), ImVec2(o.x + sys.right, y), st.line, thin);
            }
            float x = x0 + 0.6f * s_;
            const bool sol = score_.clef[f] == Clef::Sol;
            if (score_.rhythm) glyph(dl, kPercClef, ImVec2(x, y0 + 2 * s_), st.ink);
            else glyph(dl, sol ? kGClef : kFClef, ImVec2(x, y0 + (sol ? 3 : 1) * s_), st.ink);
            x += 3.0f * s_;
            if (!score_.rhythm) {
                static const int sharps[7] = {38, 35, 39, 36, 33, 37, 34};  // F5 C5 G5 D5 A4 E5 B4
                static const int flats[7] = {34, 37, 33, 36, 32, 35, 31};   // B4 E5 A4 D5 G4 C5 F4
                for (int k = 0; k < std::abs(score_.fifths); ++k) {
                    const int d = (score_.fifths > 0 ? sharps[k] : flats[k]) - (sol ? 0 : 14);
                    glyph(dl, kAccidental[score_.fifths > 0 ? 3 : 1], ImVec2(x, y0 + staffY(f, d)), st.ink);
                    x += 1.05f * s_;
                }
            }
            if (si == 0 && !score_.drill) {
                x += score_.fifths ? 0.6f * s_ : 0;
                auto digits = [&](int v, float y) {
                    const std::string t = std::to_string(v);
                    const float w = 1.7f * s_;
                    float dx = x + (2 - static_cast<int>(t.size())) * w / 2 * (score_.num > 9 || score_.den > 9 ? 1.f : 0.f);
                    for (char c : t) { glyph(dl, kTimeDigit + (c - '0'), ImVec2(dx, y), st.ink); dx += w; }
                };
                digits(score_.num, y0 + s_);
                digits(score_.den, y0 + 3 * s_);
            }
        }
        // Barras
        const float yt = o.y + sys.y[0] + (score_.rhythm ? s_ : 0);
        const float yb = o.y + sys.y[score_.staves - 1] + (score_.rhythm ? 3 : 4) * s_;
        auto bar = [&](float x, float w) { dl->AddLine(ImVec2(std::floor(x) + 0.5f, yt), ImVec2(std::floor(x) + 0.5f, yb), st.ink, w); };
        if (score_.staves == 2) {
            bar(x0, thin);
            const float mid = (yt + yb) / 2, bx = x0 - 0.35f * s_;
            for (int half = 0; half < 2; ++half) {  // chave
                const float e = half ? yb : yt;
                const float d = (e - mid);
                dl->AddBezierCubic(ImVec2(bx, e), ImVec2(bx - 1.3f * s_, e - d * 0.25f), ImVec2(bx + 0.4f * s_, mid + d * 0.3f),
                                   ImVec2(bx - 0.9f * s_, mid), st.ink, s_ * 0.3f);
            }
        }
        if (!score_.drill)
            for (int m = sys.first; m <= sys.last; ++m) {
                const float x = o.x + measures_[m].x + measures_[m].w;
                if (m == score_.measures - 1) { bar(x - 0.75f * s_, thin); bar(x - 0.2f * s_, s_ * 0.45f); }
                else bar(x, thin);
            }
        if (si == 0 && score_.swing)
            dl->AddText(text, 1.6f * s_, ImVec2(x0, o.y + sys.top), st.soft, "Swing");
        if (si > 0 && !score_.drill)
            dl->AddText(text, 1.35f * s_, ImVec2(x0, o.y + sys.y[0] - 1.7f * s_), st.soft, std::to_string(sys.first + (score_.pickup ? 0 : 1)).c_str());
    }
    drawNotes(dl, o, st, color);
}

void ScoreView::drawNotes(ImDrawList* dl, ImVec2 o, const ScoreStyle& st, const Colors& color) const {
    const float stemW = std::max(1.f, s_ * 0.13f);
    const auto& notes = score_.notes;
    auto col = [&](int i, int k) { const ImU32 c = color ? color(i, k) : 0; return c ? c : st.ink; };
    auto ny = [&](int i, int k) {
        const Note& n = notes[i];
        return o.y + systems_[placed_[i].system].y[n.staff] + staffY(n.staff, n.pitches[k].diatonic());
    };

    for (int staff = 0; staff < score_.staves; ++staff) {
        std::vector<int> idx;
        for (size_t i = 0; i < notes.size(); ++i) if (notes[i].staff == staff) idx.push_back(static_cast<int>(i));
        const int beat = score_.den == 8 ? kTicks * 3 / 2 : kTicks;

        for (size_t a = 0; a < idx.size();) {
            const Note& n = notes[idx[a]];
            const float staffTop = o.y + systems_[placed_[idx[a]].system].y[staff];
            if (n.rest()) {
                if (!score_.drill) {
                    const bool full = n.ticks == score_.measureTicks();
                    const unsigned g = full ? kRestWhole : n.base == 'w' ? 0xE4E3 : n.base == 'h' ? 0xE4E4 : n.base == 'q' ? 0xE4E5 : n.base == 'e' ? 0xE4E6 : 0xE4E7;
                    float x = o.x + placed_[idx[a]].x;
                    if (full) x = o.x + measures_[n.measure].x + measures_[n.measure].w / 2 - 0.6f * s_;
                    glyph(dl, g, ImVec2(x, staffTop + (g == kRestWhole ? 1 : 2) * s_), col(idx[a], 0));
                    if (n.dots && !full) glyph(dl, kDot, ImVec2(x + 1.5f * s_, staffTop + 1.5f * s_), col(idx[a], 0));
                }
                ++a;
                continue;
            }
            // Grupo ligado por barra: colcheias e semicolcheias do mesmo tempo.
            size_t b = a + 1;
            if (n.base == 'e' || n.base == 's')
                while (b < idx.size()) {
                    const Note& q = notes[idx[b]];
                    if (q.rest() || (q.base != 'e' && q.base != 's') || q.measure != n.measure ||
                        (q.start - score_.measureStart(q.measure)) / beat != (n.start - score_.measureStart(n.measure)) / beat) break;
                    ++b;
                }
            // Direcao da haste pela nota mais distante da linha do meio.
            float hi = 1e9f, lo = -1e9f;
            for (size_t k = a; k < b; ++k) {
                hi = std::min(hi, ny(idx[k], static_cast<int>(notes[idx[k]].pitches.size()) - 1) - staffTop);
                lo = std::max(lo, ny(idx[k], 0) - staffTop);
            }
            const bool up = score_.rhythm || (lo - 2 * s_) > (2 * s_ - hi) + 0.01f;
            const bool beam = b - a > 1;

            struct Stem { float x, y0, y1; ImU32 c; };
            std::vector<Stem> stems;
            for (size_t k = a; k < b; ++k) {
                const int i = idx[k];
                const Note& q = notes[i];
                const int count = static_cast<int>(q.pitches.size());
                const float x = o.x + placed_[i].x;
                const float headW = (q.base == 'w' ? 1.69f : kHead) * s_;
                // Segundas dentro do acorde: uma das cabecas vai para o outro lado da haste.
                std::vector<bool> flip(count, false);
                if (up) { for (int j = 1; j < count; ++j) flip[j] = !flip[j - 1] && q.pitches[j].diatonic() - q.pitches[j - 1].diatonic() == 1; }
                else for (int j = count - 2; j >= 0; --j) flip[j] = !flip[j + 1] && q.pitches[j + 1].diatonic() - q.pitches[j].diatonic() == 1;
                float accX = x;
                for (int j = count - 1; j >= 0; --j) {
                    const float y = ny(i, j);
                    const float hx = x + (flip[j] ? (up ? headW : -headW) : 0);
                    const ImU32 c = col(i, j);
                    // Linhas suplementares
                    if (!score_.rhythm) {
                        const float rel = y - staffTop;
                        auto ledger = [&](float ly) {
                            const float yy = std::floor(staffTop + ly) + 0.5f;
                            dl->AddLine(ImVec2(hx - 0.4f * s_, yy), ImVec2(hx + headW + 0.4f * s_, yy), st.line, std::max(1.f, s_ * 0.16f));
                        };
                        for (float ly = 5 * s_; ly <= rel + 0.1f; ly += s_) ledger(ly);
                        for (float ly = -s_; ly >= rel - 0.1f; ly -= s_) ledger(ly);
                    }
                    glyph(dl, q.base == 'w' ? kWhole : q.base == 'h' ? kHalf : kBlack, ImVec2(hx, y), c);
                    if (placed_[i].heads[j].accidental) {
                        accX -= (accX == x ? 1.25f : 1.05f) * s_;
                        glyph(dl, kAccidental[placed_[i].heads[j].accidental], ImVec2(accX, y), c);
                    }
                    if (q.dots) {
                        const bool onLine = std::fabs(std::remainder(y - staffTop, s_)) < s_ * 0.2f;
                        glyph(dl, kDot, ImVec2(x + headW + 0.45f * s_, y - (onLine ? 0.5f * s_ : 0)), c);
                    }
                }
                if (q.base != 'w') {
                    const float yLow = ny(i, 0), yHigh = ny(i, count - 1);
                    const float sx = up ? x + kHead * s_ - stemW / 2 : x + stemW / 2;
                    float tip = up ? yHigh - 3.5f * s_ : yLow + 3.5f * s_;
                    if (up) tip = std::min(tip, staffTop + 2 * s_);
                    else tip = std::max(tip, staffTop + 2 * s_);
                    stems.push_back({sx, up ? yLow - 0.15f * s_ : yHigh + 0.15f * s_, tip, col(i, 0)});
                }
                if (q.finger) {
                    const std::string t(1, static_cast<char>('0' + q.finger));
                    const float y = staff == 0 ? std::min(ny(i, count - 1) - (up ? 5.3f : 2.4f) * s_, staffTop - 2.4f * s_)
                                               : std::max(ny(i, 0) + (up ? 1.0f : 4.0f) * s_, staffTop + 5.0f * s_);
                    dl->AddText(text, 1.4f * s_, ImVec2(x + 0.2f * s_, y), st.soft, t.c_str());
                }
                if (names_ && count == 1) {
                    const std::string t = pitchName(q.pitches[0], naming_);
                    const float fs = 1.45f * s_;
                    const float w = text->CalcTextSizeA(fs, 1e9f, 0, t.c_str()).x;
                    const System& sys = systems_[placed_[i].system];
                    const float yy = staff == 0 && score_.staves == 2 ? staffTop + 4 * s_ + 2.4f * s_ : o.y + sys.bottom - 1.9f * s_;
                    dl->AddText(text, fs, ImVec2(x + kHead * s_ / 2 - w / 2, yy), st.soft, t.c_str());
                }
            }

            if (beam) {
                // Barra com inclinacao suave; todas as hastes com pelo menos 2,8 espacos.
                const float xa = stems.front().x, xb = stems.back().x;
                float slope = (stems.back().y1 - stems.front().y1) / (xb - xa);
                slope = std::clamp(slope, -0.9f * s_ / (xb - xa), 0.9f * s_ / (xb - xa));
                float base = stems.front().y1;
                for (const auto& q : stems) {
                    const float want = q.y1 - slope * (q.x - xa) + (up ? 0.6f : -0.6f) * s_;
                    base = up ? std::min(base, want) : std::max(base, want);
                }
                auto at = [&](float x) { return base + slope * (x - xa); };
                auto drawBeam = [&](float x1, float x2, int level) {
                    const float off = (up ? 1 : -1) * level * 0.78f * s_, th = (up ? 1 : -1) * 0.5f * s_;
                    dl->AddQuadFilled(ImVec2(x1 - stemW / 2, at(x1) + off), ImVec2(x2 + stemW / 2, at(x2) + off),
                                      ImVec2(x2 + stemW / 2, at(x2) + off + th), ImVec2(x1 - stemW / 2, at(x1) + off + th), st.ink);
                };
                for (const auto& q : stems) dl->AddLine(ImVec2(q.x, q.y0), ImVec2(q.x, at(q.x)), q.c, stemW);
                drawBeam(xa, xb, 0);
                for (size_t k = a; k < b; ++k) {
                    if (notes[idx[k]].base != 's') continue;
                    const size_t j = k - a;
                    const bool next = k + 1 < b && notes[idx[k + 1]].base == 's', prev = k > a && notes[idx[k - 1]].base == 's';
                    if (next) drawBeam(stems[j].x, stems[j + 1].x, 1);
                    else if (!prev) drawBeam(j ? stems[j].x - 1.1f * s_ : stems[j].x, j ? stems[j].x : stems[j].x + 1.1f * s_, 1);
                }
                for (auto& q : stems) q.y1 = at(q.x);
            } else if (!stems.empty()) {
                const Stem& q = stems[0];
                dl->AddLine(ImVec2(q.x, q.y0), ImVec2(q.x, q.y1), q.c, stemW);
                if (n.base == 'e') glyph(dl, up ? kFlag8Up : kFlag8Down, ImVec2(q.x - stemW / 2, q.y1), q.c);
                if (n.base == 's') glyph(dl, up ? kFlag16Up : kFlag16Down, ImVec2(q.x - stemW / 2, q.y1), q.c);
            }
            // Numero da tercina, no meio do grupo de tres.
            if (n.triplet && !stems.empty()) {
                size_t first = a, last = b;
                if (!beam) {  // colchete implicito: tres notas soltas (ou com pausa)
                    const int unit = n.ticks * 3;
                    const bool starts = (n.start - score_.measureStart(n.measure)) % unit == 0;
                    last = starts ? std::min(a + 3, idx.size()) : a;
                }
                if (last > first) {
                    const float xm = (placed_[idx[first]].x + placed_[idx[last - 1]].x) / 2 + o.x + kHead * s_ / 2;
                    const float ym = beam ? (stems.front().y1 + stems.back().y1) / 2 : stems[0].y1;
                    dl->AddText(text, 1.5f * s_, ImVec2(xm - 0.4f * s_, up ? ym - 1.9f * s_ : ym + 0.3f * s_), st.ink, "3");
                }
            }
            // Ligaduras de duracao
            for (size_t k = a; k < b; ++k) {
                if (!notes[idx[k]].tie || k + 1 >= idx.size()) continue;
                const int i = idx[k], j = idx[k + 1];
                for (size_t v = 0; v < notes[i].pitches.size(); ++v) {
                    const bool over = notes[i].pitches.size() > 1 ? v * 2 >= notes[i].pitches.size() : !up;
                    const float d = (over ? -1 : 1) * s_;
                    const float y = ny(i, static_cast<int>(v)) + 0.75f * d;
                    const float x1 = o.x + placed_[i].x + kHead * s_ * 0.75f;
                    const bool same = placed_[i].system == placed_[j].system;
                    const float x2 = same ? o.x + placed_[j].x + kHead * s_ * 0.25f : o.x + systems_[placed_[i].system].right;
                    dl->AddBezierCubic(ImVec2(x1, y), ImVec2(x1 + s_, y + 0.9f * d), ImVec2(x2 - s_, y + 0.9f * d), ImVec2(x2, y), st.ink, s_ * 0.18f);
                    if (!same) {
                        const float yy = ny(j, static_cast<int>(v)) + 0.75f * d, xx = o.x + placed_[j].x;
                        dl->AddBezierCubic(ImVec2(xx - 1.8f * s_, yy), ImVec2(xx - s_, yy + 0.6f * d), ImVec2(xx - 0.4f * s_, yy + 0.6f * d), ImVec2(xx + 0.2f * s_, yy), st.ink, s_ * 0.18f);
                    }
                }
            }
            a = b;
        }
    }
    // Cifras acima do sistema
    for (size_t i = 0; i < notes.size(); ++i)
        if (!notes[i].chord.empty())
            dl->AddText(text, 1.9f * s_, ImVec2(o.x + placed_[i].x, o.y + systems_[placed_[i].system].top), st.ink, notes[i].chord.c_str());
}

float ScoreView::locate(double tick, int& system) const {
    if (columns_.empty()) { system = 0; return 0; }
    size_t k = 0;
    while (k + 1 < columns_.size() && columns_[k + 1].tick <= tick) ++k;
    const Column& c = columns_[k];
    system = c.system;
    if (tick <= c.tick) return c.x;
    float x2;
    int t2;
    if (k + 1 < columns_.size() && columns_[k + 1].system == c.system) { x2 = columns_[k + 1].x; t2 = columns_[k + 1].tick; }
    else { x2 = systems_[c.system].right; t2 = score_.measureStart(systems_[c.system].last + 1); }
    return c.x + (x2 - c.x) * static_cast<float>(std::min(1.0, (tick - c.tick) / std::max(1, t2 - c.tick)));
}

void ScoreView::drawCursor(ImDrawList* dl, ImVec2 o, double tick, ImU32 color) const {
    if (systems_.empty()) return;
    int si;
    const float x = o.x + locate(tick, si) + kHead * s_ / 2;
    const System& sys = systems_[si];
    dl->AddRectFilled(ImVec2(x - 1.1f * s_, o.y + sys.y[0] - 1.6f * s_), ImVec2(x + 1.1f * s_, o.y + sys.y[score_.staves - 1] + 5.6f * s_), color, s_ * 0.6f);
}

void ScoreView::systemSpan(double tick, float& top, float& bottom) const {
    top = bottom = 0;
    if (systems_.empty()) return;
    int si;
    locate(tick, si);
    top = systems_[si].top;
    bottom = systems_[si].bottom;
}
