#pragma once

// Grade de estudos: modulos > licoes > paginas (explicacao ou exercicio),
// lidos de arquivos de texto (ver conteudo/FORMATO.md).

#include <string>
#include <vector>

#include "Music.h"

namespace musica {

enum class BlockKind { Text, Item, Tip, Bridge, Score };
struct Block {
    BlockKind kind = BlockKind::Text;
    std::string text;  // aceita **negrito**
    Score score;
};

enum class PageKind { Explain, Play, Rhythm, Drill, Quiz, SightRead };

struct DrillItem {
    std::vector<Pitch> pitches;
    std::string label;  // cifra opcional (acordes)
};
struct Question {
    std::string text;
    std::vector<std::string> options;  // a primeira e a certa (a tela embaralha)
    bool hasScore = false;
    Score score;
};

struct Page {
    PageKind kind = PageKind::Explain;
    std::string title;
    std::vector<Block> blocks;       // explicacao
    std::string instruction;         // exercicios
    Score score;                     // Play, Rhythm
    std::vector<DrillItem> items;    // Drill
    Clef clef = Clef::Sol;           // Drill
    bool bothClefs = false;          // Drill: cada item vai para a clave mais proxima
    int fifths = 0;                  // Drill
    int count = 20;                  // Drill
    bool help = false;               // Drill: mostra o nome e a tecla
    std::vector<Question> questions; // Quiz
    int level = 1;                   // SightRead 1..8
    std::string id;                  // "3.2/4", chave do progresso

    bool exercise() const { return kind != PageKind::Explain; }
};

struct Lesson {
    std::string id, title;
    std::vector<Page> pages;
};

struct Module {
    std::string id, title, summary;
    std::vector<Lesson> lessons;
};

// Acrescenta os modulos do texto. Erros saem como "nome:linha: mensagem".
void parseLessons(const std::string& name, const std::string& text, std::vector<Module>& out,
                  std::vector<std::string>& errors);

}  // namespace musica
