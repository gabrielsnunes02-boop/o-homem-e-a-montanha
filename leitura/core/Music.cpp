#include "Music.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <sstream>

namespace musica {
namespace {
constexpr int kSemitone[7] = {0, 2, 4, 5, 7, 9, 11};
constexpr const char* kLetters = "CDEFGAB";
constexpr const char* kSolfege[7] = {"Dó", "Ré", "Mi", "Fá", "Sol", "Lá", "Si"};
constexpr int kSharpOrder[7] = {3, 0, 4, 1, 5, 2, 6};  // F C G D A E B

int baseTicks(char c) {
    switch (c) {
        case 'w': return kTicks * 4;
        case 'h': return kTicks * 2;
        case 'q': return kTicks;
        case 'e': return kTicks / 2;
        case 's': return kTicks / 4;
        default: return 0;
    }
}
}  // namespace

int Pitch::midi() const { return 12 * (octave + 1) + kSemitone[step] + alter; }

int Score::measureStart(int m) const {
    if (m <= 0) return 0;
    return pickup > 0 ? pickup + (m - 1) * measureTicks() : m * measureTicks();
}

int Score::measureOf(int tick) const {
    if (pickup > 0) return tick < pickup ? 0 : 1 + (tick - pickup) / measureTicks();
    return tick / measureTicks();
}

int keyAlter(int fifths, int step) {
    for (int i = 0; i < std::min(std::abs(fifths), 7); ++i)
        if (kSharpOrder[fifths > 0 ? i : 6 - i] == step) return fifths > 0 ? 1 : -1;
    return 0;
}

std::string pitchName(const Pitch& p, Naming naming, bool withOctave) {
    const std::string acc = p.alter > 0 ? "#" : p.alter < 0 ? "b" : "";
    const std::string oct = withOctave ? std::to_string(p.octave) : "";
    const std::string letter = std::string(1, kLetters[p.step]) + acc + oct;
    const std::string sol = std::string(kSolfege[p.step]) + acc;
    if (naming == Naming::Letters) return letter;
    if (naming == Naming::Solfege) return sol;
    return sol + " (" + letter + ")";
}

bool parsePitch(const std::string& t, Pitch& out) {
    if (t.size() < 2) return false;
    const char* at = std::find(kLetters, kLetters + 7, t[0]);
    if (at == kLetters + 7) return false;
    out.step = static_cast<int>(at - kLetters);
    size_t i = 1;
    out.alter = 0;
    if (t[i] == '#') { out.alter = 1; ++i; }
    else if (t[i] == 'b') { out.alter = -1; ++i; }
    if (i + 1 != t.size() || t[i] < '0' || t[i] > '8') return false;
    out.octave = t[i] - '0';
    return true;
}

bool parsePitches(const std::string& text, std::vector<Pitch>& out) {
    out.clear();
    std::stringstream ss(text);
    for (std::string part; std::getline(ss, part, '+');) {
        Pitch p;
        if (!parsePitch(part, p)) return false;
        out.push_back(p);
    }
    std::sort(out.begin(), out.end(), [](const Pitch& a, const Pitch& b) { return a.midi() < b.midi(); });
    return !out.empty();
}

bool parseKey(const std::string& text, int& fifths) {
    static const std::map<std::string, int> keys = {
        {"C", 0}, {"G", 1}, {"D", 2}, {"A", 3}, {"E", 4}, {"B", 5}, {"F#", 6}, {"F", -1}, {"Bb", -2}, {"Eb", -3},
        {"Ab", -4}, {"Db", -5}, {"Gb", -6}, {"Am", 0}, {"Em", 1}, {"Bm", 2}, {"F#m", 3}, {"C#m", 4}, {"G#m", 5},
        {"Dm", -1}, {"Gm", -2}, {"Cm", -3}, {"Fm", -4}, {"Bbm", -5}, {"Ebm", -6}};
    const auto it = keys.find(text);
    if (it == keys.end()) return false;
    fifths = it->second;
    return true;
}

std::string keyName(int fifths, Naming naming) {
    static const Pitch major[13] = {{4, -1, 4}, {1, -1, 4}, {5, -1, 4}, {2, -1, 4}, {6, -1, 4}, {3, 0, 4}, {0, 0, 4},
                                    {4, 0, 4},  {1, 0, 4},  {5, 0, 4},  {2, 0, 4},  {6, 0, 4},  {3, 1, 4}};
    return pitchName(major[std::clamp(fifths, -6, 6) + 6], naming);
}

Pitch spell(int midi, int fifths) {
    Pitch best;
    int bestCost = 99;
    for (int step = 0; step < 7; ++step)
        for (int alter = -1; alter <= 1; ++alter) {
            const int rest = midi - kSemitone[step] - alter;
            if (rest % 12) continue;
            const int inKey = keyAlter(fifths, step);
            int cost = alter == inKey ? 0 : alter == 0 ? 1 : (alter > 0) == (fifths >= 0) ? 2 : 3;
            if (cost < bestCost) { bestCost = cost; best = {step, alter, rest / 12 - 1}; }
        }
    return best;
}

// Nota: [ "cifra" ] ALTURAS DURACAO [.] [t] [~] [_dedo]   ex.: C4+E4q. | rq | "Am7" A3h~ | G4et_5
bool parseStaff(const std::string& text, int staff, Score& score, std::string& error) {
    int tick = 0, measureBegin = 0, measure = 0;
    bool first = true;
    std::string chord;
    size_t i = 0;
    auto closeMeasure = [&]() {
        const int len = tick - measureBegin;
        const int want = first && score.pickup > 0 ? score.pickup : score.measureTicks();
        if (len != want) {
            error = "compasso " + std::to_string(measure + 1) + (staff ? " (mao esquerda)" : "") + " soma " +
                    std::to_string(len / double(kTicks)).substr(0, 5) + " tempos de seminima; o certo e " +
                    std::to_string(want / double(kTicks)).substr(0, 5);
            return false;
        }
        measureBegin = tick;
        ++measure;
        first = false;
        return true;
    };
    while (i < text.size()) {
        if (std::isspace(static_cast<unsigned char>(text[i]))) { ++i; continue; }
        if (text[i] == '|') {
            if (tick > measureBegin && !closeMeasure()) return false;
            ++i;
            continue;
        }
        if (text[i] == '"') {
            const size_t end = text.find('"', i + 1);
            if (end == std::string::npos) { error = "cifra sem aspas de fechamento"; return false; }
            chord = text.substr(i + 1, end - i - 1);
            i = end + 1;
            continue;
        }
        size_t j = i;
        while (j < text.size() && !std::isspace(static_cast<unsigned char>(text[j])) && text[j] != '|') ++j;
        const std::string tok = text.substr(i, j - i);
        i = j;

        Note n;
        size_t k = 0;
        if (tok[0] == 'r') {
            k = 1;
        } else {
            // as alturas terminam no ultimo digito de oitava antes da duracao
            while (k < tok.size() && !baseTicks(tok[k])) ++k;
            if (!parsePitches(tok.substr(0, k), n.pitches)) { error = "nota invalida '" + tok + "'"; return false; }
        }
        if (k >= tok.size() || !baseTicks(tok[k])) { error = "falta a duracao (w h q e s) em '" + tok + "'"; return false; }
        n.base = tok[k++];
        n.ticks = baseTicks(n.base);
        if (k < tok.size() && tok[k] == '.') { n.dots = 1; n.ticks += n.ticks / 2; ++k; }
        if (k < tok.size() && tok[k] == 't') { n.triplet = true; n.ticks = n.ticks * 2 / 3; ++k; }
        if (k < tok.size() && tok[k] == '~') { n.tie = true; ++k; }
        if (k + 1 < tok.size() && tok[k] == '_' && tok[k + 1] >= '1' && tok[k + 1] <= '5') { n.finger = tok[k + 1] - '0'; k += 2; }
        if (k != tok.size()) { error = "nao entendi o final de '" + tok + "'"; return false; }
        n.chord = chord;
        chord.clear();
        n.start = tick;
        n.staff = staff;
        n.measure = measure;
        tick += n.ticks;
        score.notes.push_back(n);
    }
    if (tick > measureBegin && !closeMeasure()) return false;
    if (measure == 0) { error = "pauta vazia"; return false; }
    if (staff > 0 && measure != score.measures) {
        error = "a mao esquerda tem " + std::to_string(measure) + " compassos e a direita " + std::to_string(score.measures);
        return false;
    }
    score.measures = measure;
    return true;
}

bool finishScore(Score& score, std::string& error) {
    for (int staff = 0; staff < score.staves; ++staff) {
        Note* prev = nullptr;
        for (auto& n : score.notes) {
            if (n.staff != staff) continue;
            if (prev && prev->tie) {
                if (n.pitches != prev->pitches) { error = "ligadura (~) entre notas diferentes"; return false; }
                n.tied = true;
            }
            for (const auto& p : n.pitches)
                if (p.midi() < 21 || p.midi() > 108) { error = "nota fora do piano"; return false; }
            prev = &n;
        }
        if (prev && prev->tie) { error = "ligadura (~) sem nota seguinte"; return false; }
    }
    std::stable_sort(score.notes.begin(), score.notes.end(), [](const Note& a, const Note& b) {
        return a.start != b.start ? a.start < b.start : a.staff < b.staff;
    });
    return true;
}

}  // namespace musica
