#include "Lessons.h"

#include <algorithm>
#include <sstream>

namespace musica {
namespace {

std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r");
    if (a == std::string::npos) return "";
    return s.substr(a, s.find_last_not_of(" \t\r") - a + 1);
}

std::vector<std::string> splitBar(const std::string& s) {
    std::vector<std::string> out;
    std::stringstream ss(s);
    for (std::string p; std::getline(ss, p, '|');) out.push_back(trim(p));
    return out;
}

struct Parser {
    const std::string& name;
    std::vector<Module>& mods;
    std::vector<std::string>& errors;
    std::vector<std::string> lines;
    size_t at = 0;

    void fail(const std::string& msg, size_t line) {
        errors.push_back(name + ":" + std::to_string(line + 1) + ": " + msg);
    }

    // Le as linhas de uma partitura ate "fim".
    Score readScore(bool rhythm) {
        const size_t begin = at;
        Score s;
        s.rhythm = rhythm;
        std::string md, me, clave = "sol", error;
        bool closed = false;
        for (++at; at < lines.size(); ++at) {
            const std::string l = trim(lines[at]);
            if (l.empty() || l[0] == '#') continue;
            if (l == "fim") { closed = true; break; }
            const size_t c = l.find(':');
            const std::string k = c == std::string::npos ? l : l.substr(0, c);
            const std::string v = c == std::string::npos ? "" : trim(l.substr(c + 1));
            if (k == "clave") clave = v;
            else if (k == "tom") { if (!parseKey(v, s.fifths)) fail("tom desconhecido '" + v + "'", at); }
            else if (k == "compasso") {
                if (std::sscanf(v.c_str(), "%d/%d", &s.num, &s.den) != 2 || s.num < 1 || s.num > 12 ||
                    (s.den != 2 && s.den != 4 && s.den != 8)) fail("compasso invalido '" + v + "'", at);
            }
            else if (k == "bpm") s.bpm = std::atoi(v.c_str());
            else if (k == "anacruse") s.pickup = static_cast<int>(std::atof(v.c_str()) * kTicks);
            else if (k == "swing") s.swing = v == "sim";
            else if (k == "md") md += " " + v + " |";
            else if (k == "me") me += " " + v + " |";
            else fail("linha desconhecida na partitura: '" + k + "'", at);
        }
        if (!closed) { fail("partitura sem 'fim'", begin); return s; }
        if (s.bpm < 30 || s.bpm > 240) fail("bpm fora de 30..240", begin);
        if (clave != "sol" && clave != "fa" && clave != "duas") fail("clave deve ser sol, fa ou duas", begin);
        s.staves = clave == "duas" ? 2 : 1;
        s.clef[0] = clave == "fa" ? Clef::Fa : Clef::Sol;
        if (s.staves == 1 && !me.empty()) {
            if (md.empty()) md = me;  // uma pauta so: tanto faz md ou me
            else fail("md e me juntas exigem 'clave: duas'", begin);
        }
        if (s.staves == 2 && (md.empty() || me.empty())) fail("'clave: duas' precisa de md e me", begin);
        else if (!parseStaff(md, 0, s, error) || (s.staves == 2 && !parseStaff(me, 1, s, error)) || !finishScore(s, error))
            fail(error, begin);
        return s;
    }

    void run(const std::string& text) {
        std::stringstream ss(text);
        for (std::string l; std::getline(ss, l);) lines.push_back(l);
        Module* mod = nullptr;
        Lesson* les = nullptr;
        Page* page = nullptr;
        std::vector<size_t> pageLines;
        for (; at < lines.size(); ++at) {
            const std::string l = trim(lines[at]);
            if (l.empty() || l[0] == '#') continue;
            const size_t c = l.find(':');
            if (c == std::string::npos) { fail("esperava 'chave: valor'", at); continue; }
            const std::string k = trim(l.substr(0, c)), v = trim(l.substr(c + 1));
            if (k == "modulo") {
                const auto p = splitBar(v);
                if (p.size() != 3) { fail("modulo: ID | Titulo | Resumo", at); continue; }
                mods.push_back({p[0], p[1], p[2], {}});
                mod = &mods.back();
                les = nullptr;
                page = nullptr;
                continue;
            }
            if (k == "licao") {
                const auto p = splitBar(v);
                if (!mod || p.size() != 2) { fail("licao: ID | Titulo (dentro de um modulo)", at); continue; }
                mod->lessons.push_back({p[0], p[1], {}});
                les = &mod->lessons.back();
                page = nullptr;
                continue;
            }
            if (k == "pagina" || k == "exercicio") {
                if (!les) { fail("pagina fora de uma licao", at); continue; }
                Page np;
                if (k == "pagina") np.title = v;
                else {
                    const auto p = splitBar(v);
                    if (p.size() != 2) { fail("exercicio: tipo | Titulo", at); continue; }
                    np.title = p[1];
                    if (p[0] == "tocar") np.kind = PageKind::Play;
                    else if (p[0] == "ritmo") np.kind = PageKind::Rhythm;
                    else if (p[0] == "sorteio") np.kind = PageKind::Drill;
                    else if (p[0] == "quiz") np.kind = PageKind::Quiz;
                    else if (p[0] == "leitura") np.kind = PageKind::SightRead;
                    else { fail("tipo de exercicio desconhecido '" + p[0] + "'", at); continue; }
                }
                np.id = les->id + "/" + std::to_string(les->pages.size() + 1);
                les->pages.push_back(np);
                page = &les->pages.back();
                pageLines.push_back(at);
                continue;
            }
            if (!page) { fail("'" + k + "' fora de uma pagina", at); continue; }
            if (k == "partitura") {
                const Score s = readScore(page->kind == PageKind::Rhythm);
                if (page->kind == PageKind::Quiz) {
                    if (page->questions.empty()) fail("partitura do quiz vem depois da pergunta", at);
                    else { page->questions.back().score = s; page->questions.back().hasScore = true; }
                } else if (page->exercise()) page->score = s;
                else page->blocks.push_back({BlockKind::Score, v, s});
            }
            else if (k == "p" || k == "item" || k == "dica" || k == "ponte") {
                if (page->exercise()) { fail("'" + k + "' so vale em pagina; use instrucao", at); continue; }
                page->blocks.push_back({k == "p" ? BlockKind::Text : k == "item" ? BlockKind::Item
                                        : k == "dica" ? BlockKind::Tip : BlockKind::Bridge, v, {}});
            }
            else if (k == "instrucao") page->instruction = v;
            else if (k == "itens") {
                std::stringstream is(v);
                for (std::string t; is >> t;) {
                    DrillItem d;
                    const size_t colon = t.find(':');
                    if (colon != std::string::npos) d.label = t.substr(colon + 1);
                    if (!parsePitches(t.substr(0, colon), d.pitches)) fail("item invalido '" + t + "'", at);
                    else page->items.push_back(d);
                }
            }
            else if (k == "clave") {
                if (v != "sol" && v != "fa" && v != "duas") fail("clave deve ser sol, fa ou duas", at);
                page->clef = v == "fa" ? Clef::Fa : Clef::Sol;
                page->bothClefs = v == "duas";
            }
            else if (k == "tom") { if (!parseKey(v, page->fifths)) fail("tom desconhecido '" + v + "'", at); }
            else if (k == "quantidade") page->count = std::atoi(v.c_str());
            else if (k == "ajuda") page->help = v == "sim";
            else if (k == "nivel") page->level = std::atoi(v.c_str());
            else if (k == "pergunta") page->questions.push_back({v, {}, false, {}});
            else if (k == "certa" || k == "errada") {
                if (page->questions.empty()) { fail("resposta sem pergunta", at); continue; }
                auto& o = page->questions.back().options;
                if (k == "certa") o.insert(o.begin(), v);
                else o.push_back(v);
                if (k == "certa" && std::count(o.begin(), o.end(), v) > 1) fail("resposta repetida", at);
            }
            else fail("chave desconhecida '" + k + "'", at);
        }
        check(pageLines);
    }

    void check(const std::vector<size_t>& pageLines) {
        size_t i = 0;
        for (const auto& m : mods)
            for (const auto& l : m.lessons) {
                if (l.pages.empty()) errors.push_back(name + ": licao " + l.id + " sem paginas");
                for (const auto& p : l.pages) {
                    if (l.id.empty() || i >= pageLines.size()) continue;
                    const size_t line = pageLines[i++];
                    if (p.exercise() && p.instruction.empty()) fail("exercicio sem instrucao", line);
                    if (p.kind == PageKind::Explain && p.blocks.empty()) fail("pagina vazia", line);
                    if ((p.kind == PageKind::Play || p.kind == PageKind::Rhythm) && p.score.measures == 0) fail("exercicio sem partitura", line);
                    if (p.kind == PageKind::Drill && p.items.size() < 2) fail("sorteio precisa de pelo menos 2 itens", line);
                    if (p.kind == PageKind::Drill && (p.count < 5 || p.count > 60)) fail("quantidade fora de 5..60", line);
                    if (p.kind == PageKind::SightRead && (p.level < 1 || p.level > 8)) fail("nivel fora de 1..8", line);
                    if (p.kind == PageKind::Quiz && p.questions.empty()) fail("quiz sem perguntas", line);
                    for (const auto& q : p.questions)
                        if (q.options.size() < 2) fail("pergunta precisa de 'certa' e ao menos uma 'errada'", line);
                }
            }
    }
};

}  // namespace

void parseLessons(const std::string& name, const std::string& text, std::vector<Module>& out,
                  std::vector<std::string>& errors) {
    std::vector<Module> mods;
    Parser{name, mods, errors, {}, 0}.run(text);
    for (auto& m : mods) out.push_back(std::move(m));
}

}  // namespace musica
