// Valida os arquivos de conteudo:  validar conteudo/*.txt
#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>

#include "../core/Lessons.h"

using namespace musica;

int main(int argc, char** argv) {
    std::vector<Module> mods;
    std::vector<std::string> errors;
    for (int i = 1; i < argc; ++i) {
        std::ifstream f(argv[i], std::ios::binary);
        parseLessons(argv[i], {std::istreambuf_iterator<char>(f), {}}, mods, errors);
    }
    std::set<std::string> ids;
    int lessons = 0, pages = 0, exercises = 0;
    for (const auto& m : mods) {
        std::printf("Modulo %s: %s (%zu licoes)\n", m.id.c_str(), m.title.c_str(), m.lessons.size());
        for (const auto& l : m.lessons) {
            ++lessons;
            if (!ids.insert(l.id).second) errors.push_back("licao repetida: " + l.id);
            for (const auto& p : l.pages) { ++pages; exercises += p.exercise(); }
        }
    }
    for (const auto& e : errors) std::printf("ERRO %s\n", e.c_str());
    std::printf("%zu modulos, %d licoes, %d paginas, %d exercicios, %zu erro(s)\n", mods.size(), lessons, pages, exercises, errors.size());
    return errors.empty() ? 0 : 1;
}
