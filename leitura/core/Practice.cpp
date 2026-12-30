#include "Practice.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace musica {

double tickSeconds(const Score& s, int tick, double bpm) {
    double t = tick;
    const int inBeat = ((tick % kTicks) + kTicks) % kTicks;
    if (s.swing && inBeat == kTicks / 2) t += kTicks / 6.0;  // colcheia com swing = 2/3 + 1/3
    return t / kTicks * 60.0 / bpm;
}

std::vector<Step> buildSteps(const Score& s, int hands) {
    std::vector<Step> steps;
    for (size_t i = 0; i < s.notes.size(); ++i) {
        const Note& n = s.notes[i];
        if (n.rest() || n.tied || !(hands >> n.staff & 1)) continue;
        if (steps.empty() || steps.back().tick != n.start) steps.push_back({n.start, {}, {}});
        steps.back().notes.push_back(static_cast<int>(i));
        for (const auto& p : n.pitches)
            if (std::find(steps.back().midi.begin(), steps.back().midi.end(), p.midi()) == steps.back().midi.end())
                steps.back().midi.push_back(p.midi());
    }
    return steps;
}

// ---- Esperar ----

WaitSession::WaitSession(const Score& s, int hands)
    : steps(buildSteps(s, hands)), marks(s.notes.size(), Mark::None), seconds(steps.size(), 0), missed(steps.size(), false) {}

bool WaitSession::pending(int midi) const {
    if (done()) return false;
    const auto& want = steps[current_].midi;
    return std::find(want.begin(), want.end(), midi) != want.end() && std::find(hit_.begin(), hit_.end(), midi) == hit_.end();
}

bool WaitSession::noteOn(int midi, double now) {
    if (done()) return false;
    if (since_ < 0) since_ = now;
    if (!pending(midi)) {
        const auto& want = steps[current_].midi;
        if (std::find(want.begin(), want.end(), midi) != want.end()) return true;  // repetiu uma tecla ja certa
        missed[current_] = true;
        return false;
    }
    hit_.push_back(midi);
    if (hit_.size() == steps[current_].midi.size()) {
        for (int n : steps[current_].notes) marks[n] = missed[current_] ? Mark::Off : Mark::Hit;
        seconds[current_] = now - since_;
        since_ = now;
        hit_.clear();
        ++current_;
    }
    return true;
}

int WaitSession::percent() const {
    if (steps.empty()) return 0;
    const auto bad = std::count(missed.begin(), missed.end(), true);
    return static_cast<int>(std::lround(100.0 * (steps.size() - bad) / steps.size()));
}

double WaitSession::averageSeconds() const {
    if (current_ < 2) return 0;  // o primeiro ataque nao conta: o relogio comeca nele
    double sum = 0;
    for (int i = 1; i < current_; ++i) sum += seconds[i];
    return sum / (current_ - 1);
}

// ---- No tempo ----

namespace {
constexpr double kGood = 0.080;    // ate 80 ms conta como no tempo
constexpr double kWindow = 0.220;  // ate 220 ms e a nota certa, mas fora do tempo
}  // namespace

TempoSession::TempoSession(const Score& s, double bpm, double startTime, int hands)
    : marks(s.notes.size(), Mark::None), score_(&s), bpm_(bpm), start_(startTime) {
    for (size_t i = 0; i < s.notes.size(); ++i) {
        const Note& n = s.notes[i];
        if (n.rest() || n.tied || !(hands >> n.staff & 1)) continue;
        const double t = start_ + tickSeconds(s, n.start, bpm);
        if (s.rhythm) expected_.push_back({static_cast<int>(i), -1, t});
        else for (const auto& p : n.pitches) expected_.push_back({static_cast<int>(i), p.midi(), t});
    }
}

void TempoSession::refresh(int note) {
    Mark worst = Mark::Hit;
    for (const auto& e : expected_) {
        if (e.note != note) continue;
        if (e.mark == Mark::None) { marks[note] = Mark::None; return; }
        worst = std::max(worst, e.mark);
    }
    marks[note] = worst;
}

bool TempoSession::noteOn(int midi, double now) {
    Expected* best = nullptr;
    for (auto& e : expected_) {
        if (e.mark != Mark::None || (e.midi >= 0 && e.midi != midi) || std::fabs(e.time - now) > kWindow) continue;
        if (!best || std::fabs(e.time - now) < std::fabs(best->time - now)) best = &e;
    }
    if (!best) {
        // Antes da primeira janela (contagem) o aluno ainda esta se preparando.
        if (!expected_.empty() && now > expected_.front().time - kWindow) ++extras;
        return false;
    }
    const double d = now - best->time;
    const Mark mark = std::fabs(d) <= kGood ? Mark::Hit : Mark::Off;
    const int key = best->midi;
    const double when = best->time;
    offsetSum_ += d;
    ++offsetCount_;
    for (auto& e : expected_)  // as duas maos escritas na mesma tecla: um toque vale pelas duas
        if (e.mark == Mark::None && e.midi == key && e.time == when) { e.mark = mark; refresh(e.note); }
    return true;
}

void TempoSession::update(double now) {
    for (auto& e : expected_)
        if (e.mark == Mark::None && now > e.time + kWindow) { e.mark = Mark::Miss; refresh(e.note); }
}

double TempoSession::position(double now) const { return (now - start_) * bpm_ / 60.0 * kTicks; }

bool TempoSession::done(double now) const {
    return now > start_ + tickSeconds(*score_, score_->totalTicks(), bpm_) + kWindow;
}

int TempoSession::percent() const {
    if (expected_.empty()) return 0;
    double got = 0;
    for (const auto& e : expected_) got += e.mark == Mark::Hit ? 1.0 : e.mark == Mark::Off ? 0.5 : 0.0;
    return static_cast<int>(std::lround(100.0 * std::max(0.0, got - 0.5 * extras) / expected_.size()));
}

double TempoSession::averageOffsetMs() const { return offsetCount_ ? offsetSum_ / offsetCount_ * 1000.0 : 0.0; }

// ---- Play com espera ----

FollowSession::FollowSession(const Score& s, double bpm, double startTime, int hands)
    : wait(s, hands), origin(startTime), score_(&s), bpm_(bpm) {}

double FollowSession::gate() const {
    return wait.done() ? std::numeric_limits<double>::infinity() : tickSeconds(*score_, wait.steps[wait.current()].tick, bpm_);
}
FollowSession::Press FollowSession::noteOn(int midi, double now) {
    constexpr double kEarly = 0.3;  // quem adianta um pouco nao precisa tocar de novo
    const double g = gate(), late = now - origin - g;
    if (wait.done() || late < -kEarly) return Press::Early;
    const int before = wait.current();
    if (!wait.noteOn(midi, now)) return Press::Wrong;
    if (wait.current() != before && late > 0) {
        origin = now - g;  // retoma daqui
        holds += late > kWindow;
    }
    return Press::Right;
}
double FollowSession::songTime(double now) const { return std::min(now - origin, gate()); }
double FollowSession::position(double now) const {
    return holding(now) ? wait.steps[wait.current()].tick : songTime(now) * bpm_ / 60.0 * kTicks;
}
bool FollowSession::done(double now) const {
    return wait.done() && now - origin > tickSeconds(*score_, score_->totalTicks(), bpm_);
}

// ---- Progresso ----

std::string Progress::noteKey(Clef c, const Pitch& p) {
    return std::string(c == Clef::Sol ? "sol:" : "fa:") + pitchName(p, Naming::Letters, true);
}

void Progress::load(const std::string& path) {
    path_ = path;
    std::ifstream f(std::filesystem::u8path(path));
    for (std::string line; std::getline(f, line);) {
        std::vector<std::string> v;
        std::stringstream ss(line);
        for (std::string p; std::getline(ss, p, '|');) v.push_back(p);
        if (v.size() == 4 && v[0] == "ex") exercises[v[1]] = {std::atoi(v[2].c_str()), std::atoi(v[3].c_str())};
        else if (v.size() == 5 && v[0] == "nota") notes[v[1]] = {std::atoi(v[2].c_str()), std::atoi(v[3].c_str()), std::atof(v[4].c_str())};
        else if (v.size() == 3 && v[0] == "dia") days[std::atoi(v[1].c_str())] = std::atof(v[2].c_str());
        else if (v.size() >= 2 && v[0] == "op") options[v[1]] = v.size() > 2 ? v[2] : "";
    }
}

bool Progress::save() const {
    if (path_.empty()) return false;
    // Grava ao lado e troca: uma queda no meio nao apaga o historico.
    const auto target = std::filesystem::u8path(path_);
    auto tmp = target;
    tmp += ".tmp";
    {
        std::ofstream f(tmp);
        for (const auto& [k, e] : exercises) f << "ex|" << k << "|" << e.best << "|" << e.attempts << "\n";
        for (const auto& [k, n] : notes) f << "nota|" << k << "|" << n.seen << "|" << n.wrong << "|" << n.seconds << "\n";
        for (const auto& [d, s] : days) f << "dia|" << d << "|" << s << "\n";
        for (const auto& [k, v] : options) f << "op|" << k << "|" << v << "\n";
        if (!f) return false;
    }
    std::error_code ec;
    std::filesystem::rename(tmp, target, ec);
    return !ec;
}

void Progress::exerciseDone(const std::string& id, int percent) {
    auto& e = exercises[id];
    e.best = std::max(e.best, percent);
    ++e.attempts;
}

void Progress::addPractice(int day, double seconds) { days[day] += seconds; }

int Progress::streak(int today) const {
    auto ok = [&](int d) { const auto it = days.find(d); return it != days.end() && it->second >= 60; };
    int n = 0;
    for (int d = ok(today) ? today : today - 1; ok(d); --d) ++n;  // hoje ainda pode estar por fazer
    return n;
}

void Progress::learn(const Score& s, const WaitSession& w) {
    for (int i = 0; i < std::min<int>(w.current(), static_cast<int>(w.steps.size())); ++i)
        for (int idx : w.steps[i].notes) {
            const Note& n = s.notes[idx];
            if (n.pitches.size() != 1) continue;  // so notas soltas dizem algo sobre cada nota
            NoteStat& st = notes[noteKey(s.clef[n.staff], n.pitches[0])];
            const double sec = std::min(i ? w.seconds[i] : 1.5, 6.0);
            st.seconds = st.seen ? st.seconds * 0.8 + sec * 0.2 : sec;
            ++st.seen;
            st.wrong += w.missed[i];
        }
}

// ---- Sorteio ----

Score makeDrill(const std::vector<DrillItem>& items, Clef clef, bool both, int fifths, int count,
                const Progress& progress, std::mt19937& rng) {
    Score s;
    s.drill = true;
    s.staves = both ? 2 : 1;
    s.clef[0] = both ? Clef::Sol : clef;
    s.fifths = fifths;
    count = (count + 3) / 4 * 4;
    s.measures = count / 4;
    auto staffOf = [&](const DrillItem& d) {
        if (!both) return 0;
        const int mid = d.pitches[d.pitches.size() / 2].midi();
        return mid == 60 ? static_cast<int>(rng() % 2) : mid > 60 ? 0 : 1;
    };
    int last = -1;
    for (int i = 0; i < count; ++i) {
        std::vector<double> weight;
        for (size_t k = 0; k < items.size(); ++k) {
            double w = 1.0;
            if (items[k].pitches.size() == 1) {
                const Clef c = both ? (items[k].pitches[0].midi() >= 60 ? Clef::Sol : Clef::Fa) : clef;
                const auto it = progress.notes.find(Progress::noteKey(c, items[k].pitches[0]));
                if (it == progress.notes.end() || it->second.seen == 0) w = 2.0;
                else w = 1.0 + 4.0 * it->second.wrong / it->second.seen + std::clamp(it->second.seconds - 1.0, 0.0, 2.0);
            }
            weight.push_back(static_cast<int>(k) == last ? 0.0 : w);  // nunca a mesma duas vezes seguidas
        }
        last = std::discrete_distribution<int>(weight.begin(), weight.end())(rng);
        Note n;
        n.pitches = items[last].pitches;
        n.chord = items[last].label;
        n.start = i * kTicks;
        n.measure = i / 4;
        n.staff = staffOf(items[last]);
        s.notes.push_back(n);
    }
    return s;
}

// ---- Leitura a primeira vista ----

namespace {

struct Level {
    std::vector<int> keys;       // armaduras possiveis
    int lo, hi;                  // melodia (graus diatonicos absolutos: 28 = C4)
    int leap;                    // maior salto em graus
    bool together;               // duas maos juntas
};

using Rhythm = std::vector<std::string>;  // tokens "q", "h.", "rq", "et"...

int rhythmTicks(const std::string& t) {
    size_t i = t[0] == 'r';
    int v = t[i] == 'w' ? 192 : t[i] == 'h' ? 96 : t[i] == 'q' ? 48 : t[i] == 'e' ? 24 : 12;
    for (++i; i < t.size(); ++i) v = t[i] == '.' ? v * 3 / 2 : v * 2 / 3;
    return v;
}

const std::vector<Rhythm>& rhythms(int level, bool three) {
    static const std::vector<Rhythm> r4[9] = {
        {},
        {{"q", "q", "q", "q"}, {"q", "q", "h"}, {"h", "q", "q"}, {"h", "h"}},
        {{"q", "q", "q", "q"}, {"q", "q", "h"}, {"h", "q", "q"}, {"h.", "q"}, {"q", "q", "q", "rq"}, {"h", "rq", "q"}},
        {{"e", "e", "q", "q", "q"}, {"q", "e", "e", "q", "q"}, {"q.", "e", "h"}, {"q", "q", "e", "e", "q"}, {"q.", "e", "q", "q"}, {"e", "e", "e", "e", "h"}},
        {{"e", "e", "q", "e", "e", "q"}, {"q.", "e", "q", "q"}, {"q", "e", "e", "h"}, {"h", "q.", "e"}, {"e", "e", "e", "e", "q", "rq"}, {"re", "e", "q", "h"}},
        {{"q", "q", "h"}, {"q.", "e", "h"}, {"q", "e", "e", "q", "q"}, {"h", "e", "e", "q"}, {"q", "q", "q", "q"}},
        {{"e", "e", "q", "q.", "e"}, {"q", "e", "e", "q", "q"}, {"q.", "e", "q.", "e"}, {"e", "e", "e", "e", "h"}, {"re", "e", "e", "e", "h"}},
        {{"e.", "s", "q", "e", "e", "q"}, {"s", "s", "s", "s", "q", "h"}, {"e", "s", "s", "q", "q.", "e"}, {"e", "q", "e", "h"}, {"et", "et", "et", "q", "h"}, {"e", "q", "e", "e", "q", "e"}},
        {{"e", "e", "e", "e", "h"}, {"re", "e", "e", "e", "q.", "e"}, {"q.", "e", "rh"}, {"e", "q", "e", "e", "e", "q"}, {"et", "et", "et", "e", "e", "h"}, {"rq", "e", "e", "e", "e", "q"}}};
    static const std::vector<Rhythm> r3[5] = {
        {}, {},
        {{"q", "q", "q"}, {"h", "q"}, {"q", "h"}, {"h."}},
        {{"q", "q", "q"}, {"h", "q"}, {"q", "e", "e", "q"}, {"q.", "e", "q"}},
        {{"q", "e", "e", "q"}, {"q.", "e", "q"}, {"e", "e", "q", "q"}, {"h", "e", "e"}}};
    return three && level >= 2 && level <= 4 ? r3[level] : r4[level];
}

}  // namespace

Score makeSightReading(int level, std::mt19937& rng) {
    level = std::clamp(level, 1, 8);
    static const Level levels[9] = {
        {{0}, 28, 32, 2, false},
        {{0}, 28, 32, 2, false},                    // posicao de Do
        {{0}, 28, 39, 4, false},                    // C4..G5
        {{0}, 28, 39, 4, false},
        {{1, -1, 2, -2}, 28, 39, 4, false},
        {{0, 1, -1}, 30, 38, 3, true},
        {{0, 1, -1, 2, -2}, 30, 39, 4, true},
        {{1, -1, 2, -2, 3, -3}, 30, 40, 5, true},
        {{0, -1, -2, -3}, 31, 41, 4, true}};
    const Level& L = levels[level];
    auto pick = [&](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };

    Score s;
    s.staves = 2;
    s.fifths = L.keys[pick(static_cast<int>(L.keys.size()))];
    const bool minor = level >= 4 && level != 8 && pick(3) == 0;
    const bool three = level >= 2 && level <= 4 && pick(3) == 0;
    if (three) s.num = 3;
    s.swing = level == 8;
    static const int bpms[9] = {60, 60, 60, 60, 60, 56, 60, 60, 96};
    s.bpm = bpms[level];
    s.measures = 8;
    const int bar = s.measureTicks();
    const int tonic = ((s.fifths * 4) % 7 + 7 + (minor ? 5 : 0)) % 7;  // grau (0 = C) da tonica

    // Progressao: graus 0..6 a partir da tonica, uma por compasso, com cadencia no 4 e no 8.
    static const std::vector<std::vector<int>> major = {{0, 3, 0, 4, 0, 3, 4, 0}, {0, 5, 3, 4, 0, 5, 4, 0}, {0, 4, 5, 3, 0, 3, 4, 0}, {0, 0, 3, 4, 5, 3, 4, 0}};
    static const std::vector<std::vector<int>> minors = {{0, 3, 0, 4, 0, 3, 4, 0}, {0, 5, 3, 4, 0, 5, 4, 0}};
    static const std::vector<std::vector<int>> jazz = {{1, 4, 0, 0, 1, 4, 0, 0}, {0, 5, 1, 4, 2, 5, 4, 0}, {1, 4, 0, 5, 1, 4, 0, 0}};
    const auto& bank = level == 8 ? jazz : minor ? minors : major;
    const std::vector<int> prog = bank[pick(static_cast<int>(bank.size()))];

    auto at = [&](int diatonic, int degree) {  // grau absoluto -> altura no tom
        Pitch p;
        p.step = ((diatonic % 7) + 7) % 7;
        p.octave = (diatonic - p.step) / 7;
        p.alter = keyAlter(s.fifths, p.step);
        if (minor && degree == 4 && p.step == (tonic + 6) % 7) ++p.alter;  // sensivel no V menor
        return p;
    };
    auto rootStep = [&](int degree) { return (tonic + degree) % 7; };
    auto isTone = [&](int diatonic, int degree) {
        const int r = (((diatonic - rootStep(degree)) % 7) + 7) % 7;
        return r == 0 || r == 2 || r == 4 || (level == 8 && r == 6);
    };
    auto symbol = [&](int degree) {
        const int r = 28 + rootStep(degree);
        const Pitch p[4] = {at(r, degree), at(r + 2, degree), at(r + 4, degree), at(r + 6, degree)};
        const int third = p[1].midi() - p[0].midi(), fifth = p[2].midi() - p[0].midi(), seventh = p[3].midi() - p[0].midi();
        std::string n = pitchName(p[0], Naming::Letters);
        if (level < 8) return n + (third == 3 ? (fifth == 6 ? "dim" : "m") : "");
        if (fifth == 6) return n + "m7b5";
        return n + (third == 3 ? "m7" : seventh == 11 ? "maj7" : "7");
    };

    const auto& bankR = rhythms(level, three);
    const Rhythm a = bankR[pick(static_cast<int>(bankR.size()))], b = bankR[pick(static_cast<int>(bankR.size()))];
    int pos = -1;
    for (int m = 0; m < 8; ++m) {
        const int deg = prog[m];
        // Sem maos juntas: frases de 2 compassos, direita e esquerda se alternam.
        const int melodyStaff = !L.together && (m / 2) % 2 == 1 ? 1 : 0;
        const int shift = melodyStaff ? -7 : 0;
        const int lo = L.lo + shift, hi = (level == 1 ? L.hi : std::min(L.hi, melodyStaff ? 42 : 99)) + shift;
        Rhythm r = m % 4 == 0 ? a : m % 4 == 1 ? b : bankR[pick(static_cast<int>(bankR.size()))];  // motivo volta no 5 e 6
        if (m == 7) r = three ? Rhythm{"h."} : Rhythm{"w"};
        if (!L.together && m % 2 == 0) pos = -1;  // outra mao, outra regiao
        int t = 0;
        bool first = true;
        for (const auto& tok : r) {
            Note n;
            n.start = m * bar + t;
            n.measure = m;
            n.staff = melodyStaff;
            const size_t i = tok[0] == 'r';
            n.base = tok[i];
            n.dots = tok.find('.') != std::string::npos;
            n.triplet = tok.back() == 't';
            n.ticks = rhythmTicks(tok);
            if (tok[0] != 'r') {
                const bool strong = first || t % (kTicks * 2) == 0 || n.ticks >= kTicks * 2;
                int best = -1;
                double bestCost = 1e9;
                for (int d = lo; d <= hi; ++d) {
                    if (strong && !isTone(d, deg)) continue;
                    if (m == 7 && ((d - tonic) % 7 + 7) % 7 != 0) continue;  // termina na tonica
                    const int dist = pos < 0 ? std::abs(d - (lo + hi) / 2) : std::abs(d - pos);
                    if (pos >= 0 && dist > L.leap && m != 7 && !(strong && dist <= L.leap + 1)) continue;
                    // Grau conjunto e o mais comum; nota repetida e saltos, menos.
                    const double cost = (pos < 0 ? dist * 0.5 : dist == 0 ? 2.5 : dist * 0.9) + (rng() % 1000) / 330.0;
                    if (cost < bestCost) { bestCost = cost; best = d; }
                }
                if (best < 0) best = std::clamp(pos, lo, hi);
                pos = best;
                n.pitches = {at(best, deg)};
                first = false;
            }
            if (t == 0 && level >= 5) n.chord = symbol(deg);
            t += n.ticks;
            s.notes.push_back(n);
        }

        // A outra pauta: pausa ou acompanhamento.
        auto add = [&](int tick, char base, int dots, std::vector<Pitch> p) {
            Note n;
            n.start = m * bar + tick;
            n.measure = m;
            n.staff = melodyStaff ? 0 : 1;
            n.base = base;
            n.dots = dots;
            n.ticks = rhythmTicks(std::string(1, base) + (dots ? "." : ""));
            n.pitches = std::move(p);
            s.notes.push_back(n);
        };
        if (!L.together) { if (three) add(0, 'h', 1, {}); else add(0, 'w', 0, {}); continue; }
        int root = 21 + rootStep(deg);             // C3..B3
        if (root > 23) root -= 7;                  // baixo entre F2 e E3
        const auto p = [&](int k) { return at(root + k, deg); };
        if (level == 5 || (m == 7 && level < 8)) add(0, 'w', 0, {p(0), p(4)});
        else if (level == 6) { add(0, 'h', 0, {p(0)}); add(96, 'h', 0, {p(4)}); }
        else if (level == 7) { const int alberti[4] = {0, 4, 2, 4}; for (int i = 0; i < 8; ++i) add(i * 24, 'e', 0, {p(alberti[i % 4])}); }
        else {  // shells: 3a e 7a com conducao de vozes (a mais grave entre D3 e C4)
            int x = root + 2, y = root + 6;
            while (x < 22) x += 7;
            while (y < 22) y += 7;
            if (x > 28) x -= 7;
            if (y > 28) y -= 7;
            std::vector<Pitch> v = {at(x, deg), at(y, deg)};
            if (v[0].midi() > v[1].midi()) std::swap(v[0], v[1]);
            add(0, 'w', 0, v);
        }
    }
    std::string error;
    finishScore(s, error);
    return s;
}

}  // namespace musica
