#pragma once

// Correcao do que o aluno toca, geracao de exercicios e registro do progresso.
// Sem interface nem audio: os tempos entram em segundos.

#include <cstdint>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "Lessons.h"
#include "Music.h"

namespace musica {

enum class Mark : uint8_t { None, Hit, Off, Miss };  // certo, fora do tempo, errado/perdido

// Segundos entre o inicio da musica e 'tick' (com swing, o contratempo atrasa).
double tickSeconds(const Score& s, int tick, double bpm);

// Um ataque: tudo o que comeca junto, nas duas pautas.
struct Step {
    int tick = 0;
    std::vector<int> notes;  // indices em score.notes
    std::vector<int> midi;   // teclas esperadas (sem repeticao)
};
// 'hands' escolhe o que o aluno toca: 1 = pauta de cima, 2 = de baixo, 3 = as duas.
std::vector<Step> buildSteps(const Score& s, int hands = 3);

// Modo "esperar": a musica so anda quando as teclas certas sao tocadas.
class WaitSession {
public:
    explicit WaitSession(const Score& s, int hands = 3);
    bool noteOn(int midi, double now);  // true se a tecla era esperada
    int current() const { return current_; }
    bool done() const { return current_ >= static_cast<int>(steps.size()); }
    int percent() const;                // ataques acertados de primeira
    double averageSeconds() const;      // tempo medio de resposta
    bool pending(int midi) const;       // ainda falta tocar esta tecla no ataque atual

    std::vector<Step> steps;
    std::vector<Mark> marks;            // por nota da partitura
    std::vector<double> seconds;        // resposta de cada ataque
    std::vector<bool> missed;           // ataques com alguma tecla errada

private:
    int current_ = 0;
    std::vector<int> hit_;
    double since_ = -1;
};

// Modo "no tempo": corrige altura e ritmo contra o metronomo.
class TempoSession {
public:
    TempoSession(const Score& s, double bpm, double startTime, int hands = 3);
    bool noteOn(int midi, double now);
    void update(double now);            // marca como perdidas as notas que passaram
    double position(double now) const;  // tick atual (negativo na contagem)
    bool done(double now) const;
    int percent() const;
    double averageOffsetMs() const;     // >0 atrasado, <0 adiantado

    std::vector<Mark> marks;
    int extras = 0;

private:
    struct Expected { int note, midi; double time; Mark mark = Mark::None; };
    void refresh(int note);
    const Score* score_;
    double bpm_, start_;
    std::vector<Expected> expected_;
    double offsetSum_ = 0;
    int offsetCount_ = 0;
};

// Modo "play": a musica anda no andamento, para em cada nota do aluno e segue quando ele a toca.
class FollowSession {
public:
    FollowSession(const Score& s, double bpm, double startTime, int hands = 3);
    enum class Press { Right, Wrong, Early };  // Early: a musica ainda nao chegou na nota (nao conta)
    Press noteOn(int midi, double now);
    double gate() const;                 // segundo da musica em que ela para (infinito: nao falta nota)
    double songTime(double now) const;   // segundos desde o inicio da musica (negativo na contagem)
    double position(double now) const;   // tick do cursor
    bool holding(double now) const { return now - origin >= gate(); }
    bool done(double now) const;

    WaitSession wait;
    double origin;                       // instante do segundo 0; avanca a cada espera
    int holds = 0;                       // vezes em que a musica precisou esperar

private:
    const Score* score_;
    double bpm_;
};

struct NoteStat { int seen = 0, wrong = 0; double seconds = 0; };  // media movel do tempo
struct ExerciseStat { int best = -1, attempts = 0; };

class Progress {
public:
    void load(const std::string& path);
    bool save() const;
    void exerciseDone(const std::string& id, int percent);
    void addPractice(int day, double seconds);
    void learn(const Score& s, const WaitSession& w);
    int streak(int today) const;          // dias seguidos com pelo menos 1 min de estudo
    static std::string noteKey(Clef c, const Pitch& p);

    std::map<std::string, ExerciseStat> exercises;
    std::map<std::string, NoteStat> notes;
    std::map<int, double> days;           // dia (desde 1970) -> segundos
    std::map<std::string, std::string> options;

private:
    std::string path_;
};

constexpr int kPass = 80;  // % para um exercicio contar como dominado

// Linha de notas sorteadas; as que o aluno erra ou demora aparecem mais.
Score makeDrill(const std::vector<DrillItem>& items, Clef clef, bool both, int fifths, int count,
                const Progress& progress, std::mt19937& rng);
// Musica inedita de 8 compassos, nivel 1 (posicao de Do) a 8 (jazz).
Score makeSightReading(int level, std::mt19937& rng);

}  // namespace musica
