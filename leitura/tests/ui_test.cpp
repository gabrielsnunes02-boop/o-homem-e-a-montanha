// Usa o app de ponta a ponta com um teclado simulado e desenha as telas em PPM.
// uso: ui_test <pasta fontes> <pasta de saida> modulo01.txt ...
#include <cstdio>
#include <deque>
#include <fstream>
#include <sstream>

#include "../src/App.h"
#include "../src/Fonts.h"
#include "SoftRender.h"

using namespace musica;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FALHOU: %s (linha %d)\n", #c, __LINE__); ++failures; } } while (0)

struct FakeBackend : Backend {
    double t = 100;
    std::deque<KeyEvent> queue;
    std::vector<Cue> cues;
    std::vector<Click> clicks;
    double now() override { return t; }
    std::vector<KeyEvent> events() override {
        std::vector<KeyEvent> r;
        while (!queue.empty() && queue.front().time <= t) { r.push_back(queue.front()); queue.pop_front(); }
        return r;
    }
    void press(int, bool) override {}
    void play(std::vector<Cue> c, std::vector<Click> k) override { cues = c; clicks = k; }
    void add(std::vector<Cue> c, std::vector<Click> k) override { cues.insert(cues.end(), c.begin(), c.end()); clicks.insert(clicks.end(), k.begin(), k.end()); }
    void stop() override { cues.clear(); clicks.clear(); }
    double outputDelay() override { return 0.01; }
    std::string midiStatus() override { return "Samson Carbon61"; }
    std::string audioStatus() override { return "Alto-falantes, 5 ms"; }
    std::string trouble;
    std::string problem() override { return trouble; }
    bool soundLoading() override { return false; }
    std::vector<std::string> outputs() override { return {"Alto-falantes", "Fones"}; }
    void setAudio(const std::string&, int, bool) override {}
    void setInstrument(int) override {}
    void setVolume(float) override {}
    void reconnect() override {}
};

static std::string out;
static void frame(App& app, const char* shot = nullptr) {
    ImGui::GetIO().DeltaTime = 1 / 60.f;
    ImGui::NewFrame();
    app.frame();
    ImGui::Render();
    if (shot) renderToFile(ImGui::GetDrawData(), (out + "/" + shot + ".ppm").c_str(), 0xffffffff);
}

int main(int argc, char** argv) {
    out = argv[2];
    std::vector<Module> mods;
    std::vector<std::string> errors;
    for (int i = 3; i < argc; ++i) { std::ifstream f(argv[i]); std::stringstream s; s << f.rdbuf(); parseLessons(argv[i], s.str(), mods, errors); }
    CHECK(errors.empty() && !mods.empty());
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetIO().DisplaySize = ImVec2(1280, 800);
    const Fonts fonts = loadFonts(argv[1], 1);
    unsigned char* px; int w, h;
    ImGui::GetIO().Fonts->GetTexDataAsAlpha8(&px, &w, &h);
    std::printf("atlas %dx%d\n", w, h);
    ImGui::GetIO().Fonts->SetTexID((ImTextureID)1);

    const std::string file = out + "/progresso.txt";
    std::remove(file.c_str());
    FakeBackend io;
    int plays = 0, waits = 0, follows = 0;
    {
        App app(io, mods, file, fonts, 1);
        frame(app); frame(app, "trilha");
        bool shotLive = false, shotDrill = false, shotDone = false, shotExplain = false, shotQuiz = false, shotFollow = false;
        for (size_t m = 0; m < mods.size(); ++m)
            for (size_t l = 0; l < mods[m].lessons.size(); ++l)
                for (size_t p = 0; p < mods[m].lessons[l].pages.size(); ++p) {
                    const Page& pg = mods[m].lessons[l].pages[p];
                    app.openLesson((int)m, (int)l, (int)p);
                    frame(app); frame(app);
                    if (pg.kind == PageKind::Explain && !shotExplain && pg.blocks.size() > 3) { frame(app, "explicacao"); shotExplain = true; }
                    if (pg.kind == PageKind::Quiz && !shotQuiz) { frame(app, "quiz"); shotQuiz = true; }
                    if (pg.kind == PageKind::Explain || pg.kind == PageKind::Quiz) continue;
                    const auto steps = buildSteps(app.score());
                    CHECK(!steps.empty());
                    if (!app.score().rhythm) {  // sem pressa: tudo certo
                        app.startWait();
                        for (size_t i = 0; i < steps.size(); ++i) {
                            io.t += 0.5;
                            if (i == 3 && !shotDrill && pg.kind == PageKind::Drill) { io.queue.push_back({61, true, io.t}); frame(app); frame(app, "sorteio"); io.queue.push_back({61, false, io.t}); shotDrill = true; }
                            for (int k : steps[i].midi) { io.queue.push_back({k, true, io.t}); io.queue.push_back({k, false, io.t}); }
                            frame(app);
                        }
                        CHECK(app.run() == App::Run::Done);
                        CHECK(app.lastPercent() >= 90);
                        ++waits;
                    }
                    if (pg.kind != PageKind::Drill && !app.score().rhythm) {  // play: demora em toda 3a nota e a musica espera
                        app.startFollow();
                        const auto run = [&](double sec) { for (double e = io.t + sec; io.t < e;) { io.t += 0.01; frame(app); } };
                        while (io.t < app.startTime() - 0.02) run(0.01);
                        double extra = 0;
                        for (size_t i = 0; i < steps.size(); ++i) {
                            const double at = app.startTime() + extra + tickSeconds(app.score(), steps[i].tick, app.bpm());
                            if (at > io.t) run(at - io.t);
                            if (i % 3 == 2) {
                                run(0.8);
                                const double t0 = io.t;
                                for (const auto& c : io.cues) CHECK(c.time < t0);    // nada soa enquanto espera
                                for (const auto& c : io.clicks) CHECK(c.time < t0);
                                if (!shotFollow && m >= 1 && app.score().staves == 2 && i > 7) { frame(app, "play"); shotFollow = true; }
                            }
                            const double t0 = io.t;
                            extra += std::max(0.0, t0 - at);
                            for (int k : steps[i].midi) io.queue.push_back({k, true, t0});
                            for (int k : steps[i].midi) io.queue.push_back({k, false, t0});
                            frame(app);
                        }
                        run(tickSeconds(app.score(), app.score().totalTicks() - steps.back().tick, app.bpm()) + 0.1);
                        CHECK(app.run() == App::Run::Done && app.lastPercent() == 100);
                        if (follows == 0) frame(app, "playfim");
                        ++follows;
                    }
                    if (pg.kind != PageKind::Drill) {  // no tempo: 10 ms atrasado, exceto na foto
                        app.startTempo();
                        CHECK(!io.clicks.empty());
                        const bool photo = !shotLive && m >= 1 && app.score().staves == 2 && steps.size() > 14;
                        for (size_t i = 0; i < steps.size(); ++i) {
                            double at = app.startTime() + tickSeconds(app.score(), steps[i].tick, app.bpm()) + 0.01;
                            if (photo && i == 5) at += 0.13;
                            if (photo && i == 7) continue;
                            for (int k : steps[i].midi) io.queue.push_back({k, true, at});
                            for (int k : steps[i].midi) io.queue.push_back({k, false, at + 0.1});
                        }
                        const double end = app.startTime() + tickSeconds(app.score(), app.score().totalTicks(), app.bpm()) + 1;
                        while (io.t < end) {
                            io.t += 0.05;
                            frame(app);
                            if (photo && !shotLive && io.t > app.startTime() + tickSeconds(app.score(), steps[11].tick, app.bpm())) { frame(app, "aovivo"); shotLive = true; }
                        }
                        io.queue.clear();
                        CHECK(app.run() == App::Run::Done);
                        if (!photo && app.lastPercent() < 95) { std::printf("%s: %d%%\n", pg.id.c_str(), app.lastPercent()); ++failures; }
                        if (photo && !shotDone) { frame(app, "resultado"); shotDone = true; }
                        ++plays;
                    }
                }
        for (int level = 1; level <= 8; ++level) {
            Page p; p.kind = PageKind::SightRead; p.level = level; p.instruction = "teste";
            app.openFree(p); frame(app); frame(app, level == 8 ? "leitura8" : nullptr);
        }
        ImGui::GetIO().DisplaySize = ImVec2(1000, 680);  // menor janela permitida
        for (size_t p = 0; p < (mods.size() > 1 ? mods[1].lessons.back().pages.size() : 0); ++p)
            if (mods[1].lessons.back().pages[p].kind == PageKind::Play && mods[1].lessons.back().pages[p].score.staves == 2) {
                app.openLesson(1, (int)mods[1].lessons.size() - 1, (int)p); app.startWait(); frame(app); frame(app, "pequena");
            }
        ImGui::GetIO().DisplaySize = ImVec2(1280, 800);
        app.go(App::Screen::Trail); frame(app); frame(app, "trilha2");
        app.go(App::Screen::Free); frame(app); frame(app, "livre");
        app.go(App::Screen::Stats); frame(app); frame(app, "progresso");
        io.trouble = "Samson Carbon61 está em uso por outro programa. Feche o Piano MIDI ou o outro programa que usa o teclado: ele volta sozinho.";
        app.go(App::Screen::Settings); frame(app); frame(app, "ajustes");
    }
    Progress p;
    p.load(file);
    CHECK(p.exercises.size() > 0 && p.notes.size() > 0);
    std::printf("%d exercicios no tempo, %d sem pressa, %d com play\n%s\n", plays, waits, follows, failures ? "HA FALHAS" : "INTERFACE OK");
    return failures != 0;
}
