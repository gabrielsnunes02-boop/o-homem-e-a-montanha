// Testes do nucleo: notacao, correcao (esperar / no tempo), sorteio, gerador e progresso.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

#include "../src/Player.h"
#include "../core/Practice.h"

using namespace musica;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FALHOU: %s (linha %d)\n", #c, __LINE__); ++failures; } } while (0)

static Score score(const std::string& body) {
    std::vector<Module> mods;
    std::vector<std::string> errors;
    parseLessons("t", "modulo: 1|a|b\nlicao: 1.1|t\nexercicio: tocar|x\ninstrucao: i\npartitura:\n" + body + "\nfim\n", mods, errors);
    for (const auto& e : errors) std::printf("  %s\n", e.c_str());
    CHECK(errors.empty());
    return mods[0].lessons[0].pages[0].score;
}

int main() {
    // Notacao
    Pitch p;
    CHECK(parsePitch("C4", p) && p.midi() == 60);
    CHECK(parsePitch("Bb3", p) && p.midi() == 58 && pitchName(p, Naming::Both) == "Sib (Bb)");
    CHECK(!parsePitch("H4", p) && !parsePitch("C", p));
    CHECK(keyAlter(2, 3) == 1 && keyAlter(2, 0) == 1 && keyAlter(2, 4) == 0 && keyAlter(-2, 6) == -1 && keyAlter(-2, 2) == -1);
    CHECK(pitchName(spell(66, 1), Naming::Letters) == "F#" && pitchName(spell(70, -1), Naming::Letters) == "Bb");
    CHECK(keyName(2, Naming::Letters) == "D" && keyName(-3, Naming::Letters) == "Eb");

    // Esperar: ligadura nao se toca de novo, acorde exige todas, erro nao avanca
    Score s = score("clave: duas\nmd: C4+E4q D4q E4h~ | E4w\nme: C3w | rw");
    WaitSession w(s);
    CHECK(w.steps.size() == 3 && w.steps[0].midi.size() == 3);
    CHECK(w.noteOn(60, 1) && w.noteOn(48, 1.1) && w.current() == 0);
    CHECK(w.noteOn(64, 1.2) && w.current() == 1);
    CHECK(!w.noteOn(65, 2) && w.current() == 1);
    CHECK(w.noteOn(62, 2.2) && w.noteOn(64, 3) && w.done());
    CHECK(w.percent() == 67 && w.marks[0] == Mark::Hit);

    CHECK(WaitSession(s, 1).steps[0].midi.size() == 2 && WaitSession(s, 2).steps.size() == 1);  // uma mao so

    // No tempo: 60 bpm, uma nota por segundo
    s = score("bpm: 60\nmd: C4q D4q E4q F4q");
    TempoSession t(s, 60, 10);
    CHECK(t.noteOn(60, 10.03));
    CHECK(t.noteOn(62, 11.15));               // certo, mas atrasado
    CHECK(!t.noteOn(67, 12.0) && t.extras == 1);
    t.update(12.5);
    CHECK(t.marks[2] == Mark::Miss && t.marks[1] == Mark::Off && t.marks[0] == Mark::Hit);
    CHECK(t.noteOn(65, 12.95) && t.done(14.3) && !t.done(13.9));
    CHECK(t.percent() == 50);                 // (1 + 0,5 + 0 + 1 - 0,5) / 4
    CHECK(std::fabs(t.averageOffsetMs() - (30 + 150 - 50) / 3.0) < 1);
    s = score("clave: duas\nmd: C4w\nme: C4w");
    TempoSession same(s, 60, 0);
    CHECK(same.noteOn(60, 0) && same.percent() == 100);  // as duas maos na mesma tecla
    s = score("swing: sim\nmd: C4e D4e E4q F4h");
    CHECK(std::fabs(tickSeconds(s, 24, 60) - 2.0 / 3) < 1e-9 && tickSeconds(s, 48, 60) == 1.0);

    // Sorteio: quantidade, sem repeticao seguida, notas fracas aparecem mais
    std::mt19937 rng(1);
    Progress prog;
    std::vector<DrillItem> items;
    for (const char* n : {"C4", "D4", "E4", "F4"}) { DrillItem d; parsePitches(n, d.pitches); items.push_back(d); prog.notes[std::string("sol:") + n] = {20, 0, 1.0}; }
    prog.notes["sol:F4"] = {20, 15, 3.0};
    int f4 = 0, total = 0;
    for (int k = 0; k < 50; ++k) {
        const Score d = makeDrill(items, Clef::Sol, false, 0, 20, prog, rng);
        CHECK(d.notes.size() == 20 && d.measures == 5);
        for (size_t i = 0; i < d.notes.size(); ++i) {
            if (i) CHECK(!(d.notes[i].pitches == d.notes[i - 1].pitches));
            f4 += d.notes[i].pitches[0].step == 3;
            ++total;
        }
    }
    std::printf("nota fraca sorteada em %.0f%% das vezes (25%% seria uniforme)\n", 100.0 * f4 / total);
    CHECK(f4 > total * 0.35);

    // Gerador: 8 niveis x 400 musicas; compassos fecham, extensao do teclado, maos sem cruzar
    for (int level = 1; level <= 8; ++level) {
        std::set<std::string> different;
        for (int k = 0; k < 400; ++k) {
            const Score g = makeSightReading(level, rng);
            std::vector<int> sum(16, 0);
            std::string sig;
            for (const auto& n : g.notes) {
                sum[n.measure * 2 + n.staff] += n.ticks;
                for (const auto& x : n.pitches) { CHECK(x.midi() >= 36 && x.midi() <= 96); sig += std::to_string(x.midi()) + " "; }
                if (n.pitches.size() > 1) CHECK(n.pitches.back().midi() - n.pitches[0].midi() <= 12 && n.pitches[0].midi() < n.pitches.back().midi());
            }
            for (int x : sum) CHECK(x == g.measureTicks());
            for (const auto& st : buildSteps(g)) {
                int lowRight = 200, highLeft = 0;
                for (int i : st.notes) for (const auto& x : g.notes[i].pitches)
                    (g.notes[i].staff ? highLeft : lowRight) = g.notes[i].staff ? std::max(highLeft, x.midi()) : std::min(lowRight, x.midi());
                CHECK(highLeft < lowRight);
            }
            different.insert(sig);
        }
        std::printf("nivel %d: %zu musicas diferentes em 400\n", level, different.size());
        CHECK(different.size() > 200);
    }

    // Play com espera: para na nota, ignora teclas adiantadas e retoma dali
    {
        std::vector<Module> ms; std::vector<std::string> er;
        parseLessons("t", "modulo: 1 | a | b\nlicao: 1.1 | a\nexercicio: tocar | a\ninstrucao: a\npartitura:\nbpm: 60\nmd: C4q D4q E4h\nfim\n", ms, er);
        CHECK(!ms.empty() && !ms[0].lessons.empty());
        const Score& s = ms[0].lessons[0].pages[0].score;
        using P = FollowSession::Press;
        FollowSession f(s, 60, 10);
        CHECK(f.noteOn(60, 9) == P::Early && f.songTime(9) == -1);
        CHECK(f.noteOn(60, 9.9) == P::Right && f.origin == 10);       // pouco adiantado: nao para
        CHECK(!f.holding(10.5) && f.position(10.5) == kTicks / 2);
        CHECK(f.noteOn(62, 10.3) == P::Early);
        CHECK(f.holding(15) && f.songTime(15) == 1 && f.position(15) == kTicks);
        CHECK(f.noteOn(61, 15) == P::Wrong && f.noteOn(62, 16) == P::Right);
        CHECK(f.origin == 15 && f.holds == 1 && f.songTime(16.5) == 1.5);
        CHECK(f.noteOn(64, 17) == P::Right && f.holds == 1);
        CHECK(!f.done(18.9) && f.done(19.1) && f.wait.percent() == 67);
    }
    // O trecho seguinte entra sem cortar o que soa nem perder o que falta
    {
        struct Fake { std::vector<int> got; void handleMidi(int st, int k, int) { got.push_back((st == 0x90 ? 1 : -1) * k); } } e;
        Player p;
        p.play({{1, 0x90, 60, 80}, {3, 0x80, 60, 0}}, {});
        p.before(e, 1, 0.1);
        p.add({{2, 0x90, 64, 80}}, {});
        p.before(e, 2, 0.1);
        CHECK((e.got == std::vector<int>{60, 64}));
        p.before(e, 3, 0.1);
        CHECK((e.got == std::vector<int>{60, 64, -60}));
        p.stop();
        p.before(e, 4, 0.1);
        CHECK(e.got.back() == -64);
    }

    // Progresso
    const std::string path = "/tmp/partitura_teste.txt";
    std::remove(path.c_str());
    Progress a;
    a.load(path);
    a.exerciseDone("1.1/2", 70); a.exerciseDone("1.1/2", 90); a.exerciseDone("1.1/2", 85);
    a.addPractice(100, 90); a.addPractice(101, 70); a.addPractice(103, 200);
    a.options["bpm"] = "80";
    CHECK(a.save());
    Progress b;
    b.load(path);
    CHECK(b.exercises["1.1/2"].best == 90 && b.exercises["1.1/2"].attempts == 3 && b.options["bpm"] == "80");
    CHECK(b.streak(103) == 1 && b.streak(102) == 2 && b.streak(105) == 0);

    std::printf(failures ? "%d FALHA(S)\n" : "TODOS OS TESTES PASSARAM\n", failures);
    return failures ? 1 : 0;
}
