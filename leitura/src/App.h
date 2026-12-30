#pragma once

// Interface do Partitura MIDI (Dear ImGui, sem nada de Windows).

#include <memory>
#include <random>
#include <string>
#include <vector>

#include "../core/Practice.h"
#include "Backend.h"
#include "ScoreView.h"

struct Fonts { ImFont *body, *bold, *title, *huge; };

class App {
public:
    App(Backend& backend, std::vector<musica::Module> modules, const std::string& progressFile, Fonts fonts, float dpi);
    ~App();
    void frame();  // uma tela, dentro de NewFrame/Render

    enum class Screen { Trail, Lesson, Free, Stats, Settings };
    enum class Run { Idle, Listen, Wait, Tempo, Follow, Done };
    // Navegacao (tambem usada nos testes).
    void openLesson(int module, int lesson, int page);
    void openFree(const musica::Page& page);
    void go(Screen s);
    void startWait();
    void startTempo();
    void startFollow();          // play: anda sozinha e espera nas notas do aluno
    const musica::Score& score() const { return score_; }
    Run run() const { return run_; }
    double startTime() const { return start_; }
    double bpm() const { return bpm_; }
    int lastPercent() const { return percent_; }
    musica::Progress progress;

    struct Options {
        bool live = true;        // correcao ao vivo
        bool guide = false;      // ouvir a musica junto
        bool metronome = true;
        bool names = false;      // nomes embaixo das notas
        int hint = 1;            // tecla certa no teclado: 0 nunca, 1 depois de errar, 2 sempre
        int naming = 0;          // Both, Solfege, Letters
        int latencyMs = 0;
        int space = 11;          // tamanho da partitura
        int instrument = 0;
        float volume = 0.9f;
        std::string device;
        int bufferMs = 5;
        bool exclusive = false;
    } opt;

private:
    // Telas
    void topBar();
    void trail();
    void lesson();
    void freePractice();
    void stats();
    void settings();
    void explain(const musica::Page& p);
    void exercise(const musica::Page& p);
    void quiz(const musica::Page& p);
    void result(const musica::Page& p);
    void footer();
    void keyboard(float height);

    // Exercicio
    void openPage(int page);
    void prepare();              // monta a partitura do exercicio
    void listen();
    std::vector<Click> clickTrack(int countTicks) const;  // tempos em segundos da musica
    int countIn() const;         // ticks de contagem antes do inicio
    void feedFollow();           // manda ao som o trecho ate a proxima espera
    void finish(int percent, bool tempo);
    void stopRun();
    void handleKeys();
    void loadOptions();
    void saveOptions();
    int hands() const { return score_.staves == 2 ? hands_ : 3; }

    // Progresso
    int bestOf(const musica::Page& p, bool tempo) const;
    bool mastered(const musica::Page& p) const;
    float lessonDone(const musica::Lesson& l) const;
    bool nextLesson(int& module, int& lesson) const;

    // Desenho
    bool button(const char* label, bool primary = false, ImVec2 size = ImVec2(0, 0));
    bool choice(const char* label, bool on, ImVec2 size = ImVec2(0, 0));
    void richText(const std::string& text, float width, ImU32 color);
    void card(const musica::Block& b, float width);
    void scoreCard(const musica::Score& s, const std::string& caption, float width, int id);
    std::string name(int midi) const;
    float px(float v) const { return v * dpi_; }

    Backend& io_;
    std::vector<musica::Module> modules_;
    Fonts fonts_;
    float dpi_;
    std::mt19937 rng_;

    Screen screen_ = Screen::Trail, back_ = Screen::Trail;
    int module_ = 0, lesson_ = 0, page_ = 0;
    bool free_ = false;
    musica::Page freePage_;
    const musica::Page& page() const { return free_ ? freePage_ : modules_[module_].lessons[lesson_].pages[page_]; }

    // Exercicio em andamento
    musica::Score score_;
    ScoreView view_;
    Run run_ = Run::Idle;
    bool lastTempo_ = false, lastFollow_ = false;
    std::unique_ptr<musica::WaitSession> wait_;
    std::unique_ptr<musica::TempoSession> tempo_;
    std::unique_ptr<musica::FollowSession> follow_;
    std::vector<Cue> songCues_;  // acompanhamento do play, em segundos da musica
    std::vector<Click> songClicks_;
    double fed_ = 0;             // ate onde ja foi mandado ao som
    bool early_ = false;         // a ultima tecla veio antes da hora
    double start_ = 0, bpm_ = 80;
    int speed_ = 100, hands_ = 3, percent_ = 0, errorsHere_ = 0, lastWrong_ = -1;
    bool toTop_ = false;
    bool counted_ = true;        // o resultado vale para o progresso
    int exampleId_ = -1;         // exemplo tocando na pagina de explicacao
    double exampleStart_ = 0;
    const musica::Score* example_ = nullptr;

    // Quiz
    int question_ = 0, answered_ = -1, right_ = 0;
    std::vector<int> order_;

    // Teclado na tela
    bool down_[128] = {};
    int mouseKey_ = -1;
    double lastKey_ = -100, lastFrame_ = 0, unsaved_ = 0;

    // Calibracao do atraso
    bool calibrating_ = false;
    double calStart_ = 0;
    std::vector<double> calHits_;
    std::string calResult_;

    // Treino livre
    int freeLevel_ = 1, freeClef_ = 2, freeRange_ = 0, freeKey_ = 6;
    std::vector<std::string> outputs_;
};
