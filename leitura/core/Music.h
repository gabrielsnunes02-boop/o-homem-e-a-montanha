#pragma once

// Modelo de musica do Partitura MIDI: alturas, duracoes e partituras de uma
// ou duas pautas (uma voz por pauta), com um formato de texto simples.

#include <string>
#include <vector>

namespace musica {

constexpr int kTicks = 48;  // ticks por seminima (divide por 3 e por 16)

struct Pitch {
    int step = 0;   // 0..6 = C D E F G A B
    int alter = 0;  // -1 bemol, +1 sustenido
    int octave = 4; // C4 = do central

    int midi() const;
    int diatonic() const { return octave * 7 + step; }
    bool operator==(const Pitch& o) const { return step == o.step && alter == o.alter && octave == o.octave; }
};

enum class Clef { Sol, Fa };
enum class Naming { Both, Solfege, Letters };

struct Note {
    std::vector<Pitch> pitches;  // em ordem crescente; vazio = pausa
    char base = 'q';             // w h q e s
    int dots = 0;
    bool triplet = false;
    bool tie = false;            // ligada a proxima nota da mesma pauta
    bool tied = false;           // continuacao de uma ligadura (nao se toca de novo)
    int finger = 0;
    std::string chord;           // cifra acima da pauta
    int start = 0;               // ticks desde o inicio
    int ticks = kTicks;
    int measure = 0;
    int staff = 0;

    bool rest() const { return pitches.empty(); }
};

struct Score {
    int staves = 1;
    Clef clef[2] = {Clef::Sol, Clef::Fa};
    int fifths = 0;       // armadura: +n sustenidos, -n bemois
    int num = 4, den = 4;
    int pickup = 0;       // anacruse em ticks (0 = nenhuma)
    int bpm = 80;
    bool swing = false;
    bool rhythm = false;  // exercicio de ritmo: a altura nao importa
    bool drill = false;   // linha de notas sorteadas: sem compasso nem pausas
    int measures = 0;
    std::vector<Note> notes;  // ordenadas por inicio

    int measureTicks() const { return kTicks * 4 * num / den; }
    int measureStart(int m) const;
    int measureOf(int tick) const;
    int totalTicks() const { return measureStart(measures); }
};

// Alteracao que a armadura da a cada grau (0..6).
int keyAlter(int fifths, int step);
std::string pitchName(const Pitch& p, Naming naming, bool withOctave = false);
// "C#4" -> Pitch. Retorna false se o texto nao for uma nota.
bool parsePitch(const std::string& text, Pitch& out);
// "C4+E4+G4" (ou uma nota so).
bool parsePitches(const std::string& text, std::vector<Pitch>& out);
bool parseKey(const std::string& text, int& fifths);  // "G", "Bb", "F#m"...
std::string keyName(int fifths, Naming naming);
// Grafia de uma tecla MIDI coerente com a armadura.
Pitch spell(int midi, int fifths);

// Le uma sequencia de notas ("C4q D4q | [compasso]...") para uma pauta.
// Preenche score.notes; em erro devolve false e explica em 'error'.
bool parseStaff(const std::string& text, int staff, Score& score, std::string& error);
// Ordena, resolve ligaduras e confere se todos os compassos fecham.
bool finishScore(Score& score, std::string& error);

}  // namespace musica
