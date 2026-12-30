#include "App.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

using namespace musica;

namespace {
constexpr ImU32 kInk = IM_COL32(24, 32, 44, 255), kSoft = IM_COL32(94, 105, 122, 255), kPaper = IM_COL32(255, 255, 255, 255);
constexpr ImU32 kBack = IM_COL32(233, 237, 242, 255), kEdge = IM_COL32(208, 215, 225, 255);
constexpr ImU32 kBlue = IM_COL32(44, 91, 224, 255), kBlueSoft = IM_COL32(44, 91, 224, 40);
constexpr ImU32 kGreen = IM_COL32(24, 150, 84, 255), kAmber = IM_COL32(214, 134, 0, 255), kRed = IM_COL32(210, 52, 52, 255);

ImVec4 v4(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }
int today() { std::time_t t = std::time(nullptr); std::tm l = *std::localtime(&t); l.tm_hour = 12; l.tm_min = l.tm_sec = 0; return static_cast<int>(std::mktime(&l) / 86400); }
int pulseTicks(const Score& s) { return s.den == 8 && s.num % 3 == 0 ? kTicks * 3 / 2 : kTicks * 4 / s.den; }
ImU32 markColor(Mark m) { return m == Mark::Hit ? kGreen : m == Mark::Off ? kAmber : m == Mark::Miss ? kRed : 0; }

const char* const kLevels[9] = {"", "Posição de Dó, uma mão por vez", "Pauta inteira, sem colcheias", "Com colcheias e ponto",
                                "Com armadura", "Mãos juntas, baixo parado", "Mãos juntas, baixo em mínimas",
                                "Semicolcheias e baixo em arpejo", "Jazz: swing, ii–V–I e shells"};
}  // namespace

App::App(Backend& backend, std::vector<Module> modules, const std::string& file, Fonts fonts, float dpi)
    : io_(backend), modules_(std::move(modules)), fonts_(fonts), dpi_(dpi), rng_(std::random_device{}()) {
    progress.load(file);
    loadOptions();
    io_.setAudio(opt.device, opt.bufferMs, opt.exclusive);
    io_.setInstrument(opt.instrument);
    io_.setVolume(opt.volume);
    int l = 0;
    if (!nextLesson(module_, l)) module_ = 0;
    lastFrame_ = io_.now();

    ImGuiStyle& st = ImGui::GetStyle();
    ImGui::StyleColorsLight();
    st.WindowRounding = 0;
    st.ChildRounding = px(10);
    st.FrameRounding = px(7);
    st.PopupRounding = px(8);
    st.GrabRounding = px(7);
    st.ScrollbarRounding = px(7);
    st.WindowBorderSize = 0;
    st.FrameBorderSize = 1;
    st.FramePadding = ImVec2(px(12), px(7));
    st.ItemSpacing = ImVec2(px(10), px(9));
    st.WindowPadding = ImVec2(px(18), px(16));
    st.ScrollbarSize = px(13);
    ImVec4* c = st.Colors;
    c[ImGuiCol_Text] = v4(kInk);
    c[ImGuiCol_WindowBg] = v4(kBack);
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = v4(kPaper);
    c[ImGuiCol_Border] = v4(kEdge);
    c[ImGuiCol_FrameBg] = v4(kPaper);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.93f, 0.95f, 1.f, 1);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.88f, 0.92f, 1.f, 1);
    c[ImGuiCol_SliderGrab] = c[ImGuiCol_SliderGrabActive] = c[ImGuiCol_CheckMark] = v4(kBlue);
    c[ImGuiCol_Header] = c[ImGuiCol_HeaderHovered] = c[ImGuiCol_HeaderActive] = v4(kBlueSoft);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
}

App::~App() {
    saveOptions();
    progress.save();
}

void App::loadOptions() {
    auto& o = progress.options;
    auto i = [&](const char* k, int& v) { if (o.count(k)) v = std::atoi(o[k].c_str()); };
    auto b = [&](const char* k, bool& v) { if (o.count(k)) v = o[k] == "1"; };
    b("live", opt.live); b("guide", opt.guide); b("metronome", opt.metronome); b("names", opt.names);
    i("hint", opt.hint); i("naming", opt.naming); i("latency", opt.latencyMs); i("space", opt.space);
    i("instrument", opt.instrument); i("buffer", opt.bufferMs); b("exclusive", opt.exclusive);
    if (o.count("volume")) opt.volume = static_cast<float>(std::atof(o["volume"].c_str()));
    if (o.count("device")) opt.device = o["device"];
    opt.space = std::clamp(opt.space, 8, 16);
    opt.naming = std::clamp(opt.naming, 0, 2);
    opt.instrument = std::clamp(opt.instrument, 0, 1);
}

void App::saveOptions() {
    auto& o = progress.options;
    auto i = [&](const char* k, int v) { o[k] = std::to_string(v); };
    i("live", opt.live); i("guide", opt.guide); i("metronome", opt.metronome); i("names", opt.names);
    i("hint", opt.hint); i("naming", opt.naming); i("latency", opt.latencyMs); i("space", opt.space);
    i("instrument", opt.instrument); i("buffer", opt.bufferMs); i("exclusive", opt.exclusive);
    o["volume"] = std::to_string(opt.volume);
    o["device"] = opt.device;
}

std::string App::name(int midi) const { return pitchName(spell(midi, score_.fifths), static_cast<Naming>(opt.naming)); }

// ---------------------------------------------------------------------------
// Progresso
// ---------------------------------------------------------------------------

int App::bestOf(const Page& p, bool tempo) const {
    const auto it = progress.exercises.find(p.id + (tempo ? "t" : ""));
    return it == progress.exercises.end() ? -1 : it->second.best;
}

bool App::mastered(const Page& p) const {
    const bool needsTempo = p.kind == PageKind::Play || p.kind == PageKind::Rhythm || p.kind == PageKind::SightRead;
    return bestOf(p, needsTempo) >= kPass;
}

float App::lessonDone(const Lesson& l) const {
    int n = 0, ok = 0;
    for (const auto& p : l.pages) if (p.exercise()) { ++n; ok += mastered(p); }
    return n ? static_cast<float>(ok) / n : 0.f;
}

bool App::nextLesson(int& module, int& lesson) const {
    for (size_t m = 0; m < modules_.size(); ++m)
        for (size_t l = 0; l < modules_[m].lessons.size(); ++l)
            if (lessonDone(modules_[m].lessons[l]) < 1.f) { module = static_cast<int>(m); lesson = static_cast<int>(l); return true; }
    return false;
}

// ---------------------------------------------------------------------------
// Navegacao e exercicios
// ---------------------------------------------------------------------------

void App::go(Screen s) {
    stopRun();
    screen_ = s;
    if (s == Screen::Settings) outputs_ = io_.outputs();
}

void App::openLesson(int module, int lesson, int page) {
    module_ = module;
    lesson_ = lesson;
    free_ = false;
    back_ = Screen::Trail;
    screen_ = Screen::Lesson;
    openPage(page);
}

void App::openFree(const Page& p) {
    freePage_ = p;
    free_ = true;
    back_ = Screen::Free;
    screen_ = Screen::Lesson;
    openPage(0);
}

void App::openPage(int page) {
    page_ = page;
    speed_ = 100;
    hands_ = 3;
    prepare();
}

void App::prepare() {
    stopRun();
    const Page& p = page();
    if (p.kind == PageKind::Play || p.kind == PageKind::Rhythm) score_ = p.score;
    else if (p.kind == PageKind::Drill) score_ = makeDrill(p.items, p.clef, p.bothClefs, p.fifths, p.count, progress, rng_);
    else if (p.kind == PageKind::SightRead) score_ = makeSightReading(p.level, rng_);
    else score_ = Score{};
    question_ = right_ = 0;
    answered_ = -1;
    order_.clear();
    toTop_ = true;
}

void App::stopRun() {
    io_.stop();
    run_ = Run::Idle;
    wait_.reset();
    tempo_.reset();
    follow_.reset();
    early_ = false;
    errorsHere_ = 0;
    lastWrong_ = -1;
    exampleId_ = -1;
    calibrating_ = false;
}

namespace {
// Notas da partitura como eventos de som; 'hands' escolhe as pautas.
void addCues(const Score& s, double start, double bpm, int hands, int velocity, std::vector<Cue>& out) {
    for (size_t i = 0; i < s.notes.size(); ++i) {
        const Note& n = s.notes[i];
        if (n.rest() || n.tied || s.rhythm || !(hands >> n.staff & 1)) continue;
        int end = n.start + n.ticks;
        bool tie = n.tie;
        for (size_t j = i + 1; tie && j < s.notes.size(); ++j)
            if (s.notes[j].staff == n.staff) { end = s.notes[j].start + s.notes[j].ticks; tie = s.notes[j].tie; }
        const double t0 = start + tickSeconds(s, n.start, bpm), t1 = start + tickSeconds(s, end, bpm) - 0.03;
        for (const auto& p : n.pitches) {
            out.push_back({t0, 0x90, static_cast<uint8_t>(p.midi()), static_cast<uint8_t>(n.staff ? velocity - 10 : velocity)});
            out.push_back({t1, 0x80, static_cast<uint8_t>(p.midi()), 0});
        }
    }
}
}  // namespace

void App::startWait() {
    stopRun();
    wait_ = std::make_unique<WaitSession>(score_, hands());
    run_ = Run::Wait;
    lastTempo_ = lastFollow_ = false;
    counted_ = hands() == 3;
}

// Contagem: um compasso inteiro (com anacruse, o que falta para completa-lo).
int App::countIn() const { return score_.measureTicks() + (score_.pickup ? score_.measureTicks() - score_.pickup : 0); }

std::vector<Click> App::clickTrack(int count) const {
    std::vector<Click> clicks;
    for (int t = -count; t < (opt.metronome ? score_.totalTicks() : 0); t += pulseTicks(score_)) {
        const int fromBar = score_.pickup ? t - score_.pickup : t;
        clicks.push_back({t / static_cast<double>(kTicks) * 60.0 / bpm_, ((fromBar % score_.measureTicks()) + score_.measureTicks()) % score_.measureTicks() == 0});
    }
    return clicks;
}

void App::startFollow() {
    stopRun();
    bpm_ = score_.bpm * speed_ / 100.0;
    start_ = io_.now() + 0.4 + countIn() / static_cast<double>(kTicks) * 60.0 / bpm_ + io_.outputDelay();
    songClicks_ = clickTrack(countIn());
    songCues_.clear();
    if (opt.guide) addCues(score_, 0, bpm_, 3, 72, songCues_);
    else if (hands() != 3) addCues(score_, 0, bpm_, 3 - hands(), 72, songCues_);  // o app faz a outra mao
    follow_ = std::make_unique<FollowSession>(score_, bpm_, start_, hands());
    fed_ = -1e9;
    run_ = Run::Follow;
    lastTempo_ = false;
    lastFollow_ = true;
    counted_ = hands() == 3;
    feedFollow();
}

void App::feedFollow() {
    // O que cai junto com a nota do aluno espera por ela; o resto do trecho ja pode ser agendado.
    const double until = follow_->gate() - 1e-6;
    if (until <= fed_) return;
    const double base = follow_->origin - io_.outputDelay();
    std::vector<Cue> cues;
    std::vector<Click> clicks;
    for (Cue c : songCues_) if (c.time >= fed_ && c.time < until) { c.time += base; cues.push_back(c); }
    for (Click c : songClicks_) if (c.time >= fed_ && c.time < until) { c.time += base; clicks.push_back(c); }
    fed_ = until;
    io_.add(std::move(cues), std::move(clicks));
}

void App::startTempo() {
    stopRun();
    bpm_ = score_.bpm * speed_ / 100.0;
    start_ = io_.now() + 0.4 + countIn() / static_cast<double>(kTicks) * 60.0 / bpm_;
    std::vector<Click> clicks = clickTrack(countIn());
    for (Click& c : clicks) c.time += start_;
    std::vector<Cue> cues;
    if (opt.guide) addCues(score_, start_, bpm_, 3, 72, cues);
    else if (hands() != 3) addCues(score_, start_, bpm_, 3 - hands(), 72, cues);  // o app faz a outra mao
    // O som sai um pouco depois de agendado; a correcao e o cursor seguem o que se ouve.
    tempo_ = std::make_unique<TempoSession>(score_, bpm_, start_ + io_.outputDelay() + opt.latencyMs / 1000.0, hands());
    start_ += io_.outputDelay();
    io_.play(std::move(cues), std::move(clicks));
    run_ = Run::Tempo;
    lastTempo_ = true;
    lastFollow_ = false;
    counted_ = hands() == 3 && speed_ >= 75;
}

void App::listen() {
    stopRun();
    bpm_ = score_.bpm * speed_ / 100.0;
    start_ = io_.now() + 0.25;
    std::vector<Cue> cues;
    std::vector<Click> clicks;
    addCues(score_, start_, bpm_, hands(), 80, cues);
    if (score_.rhythm)
        for (const auto& s : buildSteps(score_)) {
            cues.push_back({start_ + tickSeconds(score_, s.tick, bpm_), 0x90, 72, 85});
            cues.push_back({start_ + tickSeconds(score_, s.tick, bpm_) + 0.12, 0x80, 72, 0});
        }
    if (opt.metronome)
        for (int t = 0; t < score_.totalTicks(); t += pulseTicks(score_)) clicks.push_back({start_ + t / static_cast<double>(kTicks) * 60.0 / bpm_, t % score_.measureTicks() == 0});
    start_ += io_.outputDelay();
    io_.play(std::move(cues), std::move(clicks));
    run_ = Run::Listen;
}

void App::finish(int percent, bool tempo) {
    io_.stop();
    percent_ = percent;
    run_ = Run::Done;
    toTop_ = true;  // mostra a correcao desde o comeco
    if (counted_ && !free_) progress.exerciseDone(page().id + (tempo ? "t" : ""), percent);
    progress.save();
}

void App::handleKeys() {
    const double now = io_.now();
    for (const KeyEvent& e : io_.events()) {
        if (e.midi < 0 || e.midi > 127) continue;
        down_[e.midi] = e.on;
        if (!e.on) continue;
        lastKey_ = e.time;
        if (calibrating_) { calHits_.push_back(e.time); continue; }
        if (run_ == Run::Wait && wait_) {
            const int before = wait_->current();
            if (wait_->noteOn(e.midi, e.time)) lastWrong_ = -1;
            else { lastWrong_ = e.midi; ++errorsHere_; }
            if (wait_->current() != before) errorsHere_ = 0;
            if (wait_->done()) { progress.learn(score_, *wait_); finish(wait_->percent(), false); }
        } else if (run_ == Run::Tempo && tempo_) {
            lastWrong_ = tempo_->noteOn(e.midi, e.time) ? -1 : e.midi;
        } else if (run_ == Run::Follow && follow_) {
            const int before = follow_->wait.current();
            const auto r = follow_->noteOn(e.midi, e.time);
            early_ = r == FollowSession::Press::Early && !follow_->wait.done();
            lastWrong_ = r == FollowSession::Press::Wrong ? e.midi : -1;
            errorsHere_ = follow_->wait.current() != before ? 0 : errorsHere_ + (r == FollowSession::Press::Wrong);
            feedFollow();
        }
    }
    if (run_ == Run::Follow && follow_ && follow_->done(now)) finish(follow_->wait.percent(), false);
    if (run_ == Run::Tempo && tempo_) {
        tempo_->update(now);
        if (tempo_->done(now)) finish(tempo_->percent(), true);
    }
    if (run_ == Run::Listen && now > start_ + tickSeconds(score_, score_.totalTicks(), bpm_) + 0.3) stopRun();
    if (exampleId_ >= 0 && now > exampleStart_ + tickSeconds(*example_, example_->totalTicks(), example_->bpm) + 0.3) exampleId_ = -1;

    // Tempo de estudo: enquanto toca ou responde.
    const double dt = std::clamp(now - lastFrame_, 0.0, 1.0);
    lastFrame_ = now;
    if (now - lastKey_ < 15 || run_ == Run::Tempo || run_ == Run::Listen || (run_ == Run::Follow && !follow_->holding(now))) { progress.addPractice(today(), dt); unsaved_ += dt; }
    if (unsaved_ > 30) { progress.save(); unsaved_ = 0; }
}

// ---------------------------------------------------------------------------
// Pecas de desenho
// ---------------------------------------------------------------------------

bool App::button(const char* label, bool primary, ImVec2 size) {
    ImGui::PushStyleColor(ImGuiCol_Button, v4(primary ? kBlue : kPaper));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, primary ? ImVec4(0.12f, 0.29f, 0.78f, 1) : ImVec4(0.92f, 0.94f, 1.f, 1));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, primary ? ImVec4(0.09f, 0.23f, 0.65f, 1) : ImVec4(0.85f, 0.90f, 1.f, 1));
    ImGui::PushStyleColor(ImGuiCol_Text, v4(primary ? kPaper : kInk));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, primary ? 0.f : 1.f);
    const bool r = ImGui::Button(label, size);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(4);
    return r;
}

bool App::choice(const char* label, bool on, ImVec2 size) {
    ImGui::PushStyleColor(ImGuiCol_Button, v4(on ? kInk : kPaper));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, on ? v4(kInk) : ImVec4(0.92f, 0.94f, 1.f, 1));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, v4(kInk));
    ImGui::PushStyleColor(ImGuiCol_Text, v4(on ? kPaper : kInk));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);
    const bool r = ImGui::Button(label, size);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(4);
    return r;
}

void App::richText(const std::string& text, float width, ImU32 color) {
    // Quebra por palavra, alternando para o negrito entre **.
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const float size = fonts_.body->FontSize, lineH = size * 1.42f;
    float x = 0, y = 0;
    bool bold = false;
    size_t i = 0;
    while (i < text.size()) {
        size_t j = text.find(' ', i);
        if (j == std::string::npos) j = text.size();
        // Uma palavra pode trocar de fonte no meio ("**Do**,").
        std::vector<std::pair<std::string, bool>> parts;
        bool b = bold;
        for (size_t k = i; k < j;) {
            const size_t m = std::min(text.find("**", k), j);
            if (m > k) parts.push_back({text.substr(k, m - k), b});
            if (m + 1 < j || (m < j && text.compare(m, 2, "**") == 0)) { b = !b; k = m + 2; } else k = m;
        }
        float w = 0;
        for (const auto& [t, f] : parts) w += (f ? fonts_.bold : fonts_.body)->CalcTextSizeA(size, 1e9f, 0, t.c_str()).x;
        if (x > 0 && x + w > width) { x = 0; y += lineH; }
        for (const auto& [t, f] : parts) {
            ImFont* font = f ? fonts_.bold : fonts_.body;
            dl->AddText(font, size, ImVec2(o.x + x, o.y + y), color, t.c_str());
            x += font->CalcTextSizeA(size, 1e9f, 0, t.c_str()).x;
        }
        x += fonts_.body->CalcTextSizeA(size, 1e9f, 0, " ").x;
        bold = b;
        i = j + 1;
    }
    ImGui::Dummy(ImVec2(width, y + lineH));
}

void App::scoreCard(const Score& s, const std::string& caption, float width, int id) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const float pad = px(18);
    ScoreView v;
    v.layout(s, width - 2 * pad, px(10.5f), opt.names, static_cast<Naming>(opt.naming));
    const float h = v.height() + pad + px(46);
    dl->AddRectFilled(o, ImVec2(o.x + width, o.y + h), kPaper, px(10));
    dl->AddRect(o, ImVec2(o.x + width, o.y + h), kEdge, px(10));
    const ImVec2 so(o.x + pad, o.y + px(48));
    const bool playing = exampleId_ == id;
    if (playing) {
        const double t = io_.now() - exampleStart_;
        if (t >= 0) v.drawCursor(dl, so, t * s.bpm / 60 * kTicks, kBlueSoft);
    }
    v.draw(dl, so, {});
    ImGui::SetCursorScreenPos(ImVec2(o.x + pad, o.y + px(8)));
    ImGui::PushID(id);
    if (button(playing ? "Parar" : "Ouvir")) {
        if (playing) { io_.stop(); exampleId_ = -1; }
        else {
            exampleId_ = id;
            example_ = &s;
            exampleStart_ = io_.now() + 0.2;
            std::vector<Cue> cues;
            std::vector<Click> clicks;
            addCues(s, exampleStart_, s.bpm, 3, 80, cues);
            if (s.rhythm) for (const auto& st : buildSteps(s)) clicks.push_back({exampleStart_ + tickSeconds(s, st.tick, s.bpm), false});
            exampleStart_ += io_.outputDelay();
            io_.play(std::move(cues), std::move(clicks));
        }
    }
    ImGui::PopID();
    if (!caption.empty()) {
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(v4(kSoft), "%s", caption.c_str());
    }
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(ImVec2(width, h));
}

void App::card(const Block& b, float width) {
    // Caixa com faixa colorida: ponte com a cifra (azul) ou dica de estudo (verde).
    const bool bridge = b.kind == BlockKind::Bridge;
    const ImU32 c = bridge ? kBlue : kGreen;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    dl->ChannelsSplit(2);
    dl->ChannelsSetCurrent(1);
    ImGui::SetCursorScreenPos(ImVec2(o.x + px(20), o.y + px(12)));
    ImGui::BeginGroup();
    ImGui::PushFont(fonts_.bold);
    ImGui::TextColored(v4(c), bridge ? "Ponte com a cifra" : "Dica de estudo");
    ImGui::PopFont();
    richText(b.text, width - px(40), kInk);
    ImGui::EndGroup();
    const float h = ImGui::GetItemRectMax().y - o.y + px(8);
    dl->ChannelsSetCurrent(0);
    dl->AddRectFilled(o, ImVec2(o.x + width, o.y + h), (c & 0x00FFFFFF) | (20u << 24), px(8));
    dl->AddRectFilled(o, ImVec2(o.x + px(5), o.y + h), c, px(3));
    dl->ChannelsMerge();
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(ImVec2(width, h));
}

void App::keyboard(float height) {
    constexpr int kFirst = 36, kLast = 96;  // 61 teclas, como o controlador
    auto black = [](int n) { return n % 12 == 1 || n % 12 == 3 || n % 12 == 6 || n % 12 == 8 || n % 12 == 10; };
    const WaitSession* w8 = run_ == Run::Wait ? wait_.get() : run_ == Run::Follow && follow_ && follow_->holding(io_.now()) ? &follow_->wait : nullptr;
    const bool showHint = w8 && (opt.hint == 2 || page().help || (opt.hint == 1 && errorsHere_ > 0));
    auto color = [&](int n, ImU32 normal) {
        if (down_[n]) {
            if (run_ == Run::Follow && early_) return kBlue;
            if (run_ == Run::Wait || ((run_ == Run::Tempo || run_ == Run::Follow) && opt.live)) return n == lastWrong_ ? kRed : kGreen;
            return kBlue;
        }
        if (showHint && w8->pending(n)) return IM_COL32(150, 180, 255, 255);
        return normal;
    };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x, w = width / 36.f;
    ImGui::InvisibleButton("##teclado", ImVec2(width, height));
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    int hit = -1, white = 0;
    for (int n = kFirst; n <= kLast; ++n) {
        if (black(n)) continue;
        const ImVec2 a(o.x + white * w, o.y), b(o.x + (white + 1) * w - 1, o.y + height);
        dl->AddRectFilled(a, b, color(n, kPaper), px(4), ImDrawFlags_RoundCornersBottom);
        dl->AddRect(a, b, kEdge, px(4), ImDrawFlags_RoundCornersBottom);
        if (n % 12 == 0) {
            const std::string t = n == 60 ? "Dó central" : "";
            if (!t.empty()) dl->AddCircleFilled(ImVec2((a.x + b.x) / 2, b.y - px(12)), px(4), kSoft);
        }
        if (mouse.x >= a.x && mouse.x <= b.x && mouse.y >= a.y && mouse.y <= b.y) hit = n;
        ++white;
    }
    white = 0;
    for (int n = kFirst; n <= kLast; ++n) {
        if (!black(n)) { ++white; continue; }
        const ImVec2 a(o.x + white * w - w * 0.31f, o.y), b(o.x + white * w + w * 0.31f, o.y + height * 0.62f);
        dl->AddRectFilled(a, b, color(n, kInk), px(3), ImDrawFlags_RoundCornersBottom);
        if (mouse.x >= a.x && mouse.x <= b.x && mouse.y >= a.y && mouse.y <= b.y) hit = n;
    }
    if (ImGui::IsItemClicked() && hit >= 0) { mouseKey_ = hit; io_.press(hit, true); }
    if (mouseKey_ >= 0 && !ImGui::IsMouseDown(0)) { io_.press(mouseKey_, false); mouseKey_ = -1; }
}

// ---------------------------------------------------------------------------
// Telas
// ---------------------------------------------------------------------------

void App::frame() {
    handleKeys();
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::PushFont(fonts_.body);
    ImGui::Begin("##app", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
    topBar();
    switch (screen_) {
        case Screen::Trail: trail(); break;
        case Screen::Lesson: lesson(); break;
        case Screen::Free: freePractice(); break;
        case Screen::Stats: stats(); break;
        case Screen::Settings: settings(); break;
    }
    ImGui::End();
    ImGui::PopFont();
}

void App::topBar() {
    ImGui::PushFont(fonts_.title);
    ImGui::TextUnformatted("Partitura MIDI");
    ImGui::PopFont();
    ImGui::SameLine(0, px(34));
    const std::pair<const char*, Screen> tabs[] = {{"Trilha", Screen::Trail}, {"Treino livre", Screen::Free}, {"Meu progresso", Screen::Stats}, {"Ajustes", Screen::Settings}};
    for (const auto& [label, s] : tabs) {
        if (choice(label, screen_ == s || (screen_ == Screen::Lesson && back_ == s))) go(s);
        ImGui::SameLine();
    }
    std::string status = io_.midiStatus();
    const bool ok = !status.empty();
    if (!ok) status = "Teclado não conectado";
    if (io_.audioStatus().empty()) status += "  ·  sem som";
    else if (io_.soundLoading()) status += "  ·  carregando o piano...";
    const float w = ImGui::CalcTextSize(status.c_str()).x;
    ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - w - px(38)));
    ImGui::AlignTextToFramePadding();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x - px(12), p.y + px(17)), px(5), ok ? kGreen : kRed);
    ImGui::TextColored(v4(kSoft), "%s", status.c_str());
    // Luz de sinal: acende a cada tecla que chega, em qualquer tela.
    if (io_.now() - lastKey_ < 0.25) ImGui::GetWindowDrawList()->AddCircle(ImVec2(p.x - px(12), p.y + px(17)), px(9), kBlue, 0, px(3));
    const std::string trouble = io_.problem();
    if (!trouble.empty()) {
        const float w2 = ImGui::GetContentRegionAvail().x;
        const ImVec2 o = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddRectFilled(o, ImVec2(o.x + w2, o.y + px(36)), kRed, px(8));
        ImGui::GetWindowDrawList()->AddText(ImVec2(o.x + px(14), o.y + px(7)), kPaper, trouble.c_str());
        ImGui::Dummy(ImVec2(w2, px(36)));
    }
    ImGui::Dummy(ImVec2(0, px(4)));
}

void App::trail() {
    int nm = 0, nl = 0;
    const float leftW = px(330);
    ImGui::BeginChild("modulos", ImVec2(leftW, 0));
    for (size_t m = 0; m < modules_.size(); ++m) {
        const Module& mod = modules_[m];
        if (m == 0 || m == 6 || m == 10) {
            ImGui::PushFont(fonts_.bold);
            ImGui::TextColored(v4(kSoft), m == 0 ? "Base" : m == 6 ? "Leitura fluente" : "Rumo ao jazz");
            ImGui::PopFont();
        }
        float done = 0;
        for (const auto& l : mod.lessons) done += lessonDone(l);
        done = mod.lessons.empty() ? 0 : done / mod.lessons.size();
        const ImVec2 o = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x - px(4), h = px(46);
        ImGui::PushID(static_cast<int>(m));
        if (ImGui::InvisibleButton("mod", ImVec2(w, h))) module_ = static_cast<int>(m);
        ImGui::PopID();
        const bool on = module_ == static_cast<int>(m);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(o, ImVec2(o.x + w, o.y + h), on ? kInk : ImGui::IsItemHovered() ? IM_COL32(246, 249, 255, 255) : kPaper, px(8));
        dl->AddText(fonts_.bold, fonts_.bold->FontSize, ImVec2(o.x + px(14), o.y + px(9)), on ? kPaper : kBlue, mod.id.c_str());
        dl->AddText(fonts_.body, fonts_.body->FontSize, ImVec2(o.x + px(44), o.y + px(9)), on ? kPaper : kInk, mod.title.c_str());
        dl->AddRectFilled(ImVec2(o.x + px(44), o.y + h - px(9)), ImVec2(o.x + w - px(14), o.y + h - px(6)), on ? IM_COL32(80, 92, 110, 255) : kEdge, px(2));
        if (done > 0) dl->AddRectFilled(ImVec2(o.x + px(44), o.y + h - px(9)), ImVec2(o.x + px(44) + (w - px(58)) * done, o.y + h - px(6)), kGreen, px(2));
    }
    ImGui::EndChild();
    ImGui::SameLine(0, px(22));
    ImGui::BeginChild("licoes", ImVec2(0, 0));
    if (nextLesson(nm, nl)) {
        const Lesson& l = modules_[nm].lessons[nl];
        const bool started = !progress.exercises.empty();
        const ImVec2 o = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x, h = px(92);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(o, ImVec2(o.x + w, o.y + h), kBlue, px(12));
        dl->AddText(fonts_.body, fonts_.body->FontSize, ImVec2(o.x + px(22), o.y + px(16)), IM_COL32(214, 224, 255, 255), started ? "Continue de onde parou" : "Comece por aqui");
        dl->AddText(fonts_.title, fonts_.title->FontSize, ImVec2(o.x + px(22), o.y + px(42)), kPaper, (l.id + "  " + l.title).c_str());
        ImGui::SetCursorScreenPos(ImVec2(o.x + w - px(150), o.y + px(26)));
        if (button(started ? "Continuar" : "Começar", false, ImVec2(px(128), px(40)))) {
            int page = 0;
            for (size_t i = 0; i < l.pages.size(); ++i) if (l.pages[i].exercise() && !mastered(l.pages[i])) { page = started && i > 0 && lessonDone(l) > 0 ? static_cast<int>(i) : 0; break; }
            openLesson(nm, nl, page);
        }
        ImGui::SetCursorScreenPos(o);
        ImGui::Dummy(ImVec2(w, h));
    }
    if (screen_ == Screen::Trail && module_ < static_cast<int>(modules_.size())) {
        const Module& mod = modules_[module_];
        ImGui::Dummy(ImVec2(0, px(6)));
        ImGui::PushFont(fonts_.title);
        ImGui::Text("%s. %s", mod.id.c_str(), mod.title.c_str());
        ImGui::PopFont();
        richText(mod.summary, ImGui::GetContentRegionAvail().x, kSoft);
        for (size_t i = 0; i < mod.lessons.size(); ++i) {
            const Lesson& l = mod.lessons[i];
            const ImVec2 o = ImGui::GetCursorScreenPos();
            const float w = ImGui::GetContentRegionAvail().x, h = px(66);
            ImGui::PushID(static_cast<int>(i) + 100);
            const bool open = ImGui::InvisibleButton("licao", ImVec2(w, h));
            ImGui::PopID();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const bool hov = ImGui::IsItemHovered();
            dl->AddRectFilled(o, ImVec2(o.x + w, o.y + h), kPaper, px(10));
            dl->AddRect(o, ImVec2(o.x + w, o.y + h), hov ? kBlue : kEdge, px(10), 0, hov ? 2.f : 1.f);
            dl->AddText(fonts_.bold, fonts_.bold->FontSize, ImVec2(o.x + px(18), o.y + px(12)), kInk, (l.id + "   " + l.title).c_str());
            float x = o.x + px(20);
            for (const auto& p : l.pages) {  // um ponto por pagina: cheio = dominado
                const ImVec2 c(x, o.y + px(48));
                if (!p.exercise()) dl->AddRectFilled(ImVec2(c.x - px(6), c.y - px(2)), ImVec2(c.x + px(6), c.y + px(2)), kEdge, px(2));
                else if (mastered(p)) dl->AddCircleFilled(c, px(6), kGreen);
                else if (std::max(bestOf(p, true), bestOf(p, false)) >= 0) dl->AddCircleFilled(c, px(6), kAmber);
                else dl->AddCircle(c, px(6), kSoft, 0, 1.5f);
                x += px(21);
            }
            const char* right = lessonDone(l) >= 1.f ? "Dominada" : lessonDone(l) > 0 ? "Em andamento" : "Abrir";
            dl->AddText(fonts_.body, fonts_.body->FontSize, ImVec2(o.x + w - ImGui::CalcTextSize(right).x - px(20), o.y + px(22)), lessonDone(l) >= 1.f ? kGreen : kBlue, right);
            if (open) openLesson(module_, static_cast<int>(i), 0);
        }
        ImGui::TextColored(v4(kSoft), "Verde: dominado (80%% ou mais). Amarelo: já tentou. Você pode abrir qualquer lição quando quiser.");
    }
    ImGui::EndChild();
}

void App::lesson() {
    const Lesson* l = free_ ? nullptr : &modules_[module_].lessons[lesson_];
    if (button("Voltar")) { go(back_); return; }
    ImGui::SameLine(0, px(18));
    ImGui::PushFont(fonts_.bold);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(l ? (l->id + "  " + l->title).c_str() : page().title.c_str());
    ImGui::PopFont();
    if (l) {
        // Uma marca por pagina, clicavel.
        const int n = static_cast<int>(l->pages.size());
        const float w = px(38), total = n * (w + px(6));
        ImGui::SameLine(std::max(ImGui::GetCursorPosX() + px(20), ImGui::GetWindowWidth() - total - px(22)));
        for (int i = 0; i < n; ++i) {
            const ImVec2 o = ImGui::GetCursorScreenPos();
            ImGui::PushID(i);
            const bool click = ImGui::InvisibleButton("pg", ImVec2(w, px(34)));
            ImGui::PopID();
            const Page& p = l->pages[i];
            const ImU32 c = i == page_ ? kBlue : p.exercise() && mastered(p) ? kGreen : i < page_ ? kSoft : IM_COL32(190, 199, 212, 255);
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(o.x, o.y + px(14)), ImVec2(o.x + w, o.y + px(p.exercise() ? 22 : 18)), c, px(4));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", p.title.c_str());
            if (i + 1 < n) ImGui::SameLine(0, px(6));
            if (click) { openPage(i); l = &modules_[module_].lessons[lesson_]; }
        }
    }
    const Page& p = page();
    if (p.kind == PageKind::Explain) explain(p);
    else if (p.kind == PageKind::Quiz) quiz(p);
    else exercise(p);
    footer();
}

void App::footer() {
    if (free_ || screen_ != Screen::Lesson) return;
    const Lesson& l = modules_[module_].lessons[lesson_];
    const float w = px(150), h = px(40);
    ImGui::SetCursorPosY(ImGui::GetWindowHeight() - h - px(14));
    ImGui::BeginDisabled(page_ == 0);
    if (button("Anterior", false, ImVec2(w, h))) openPage(page_ - 1);
    ImGui::EndDisabled();
    ImGui::SameLine(ImGui::GetWindowWidth() - w - px(18));
    const bool last = page_ + 1 >= static_cast<int>(l.pages.size());
    const bool primary = page().kind == PageKind::Explain || run_ == Run::Done;
    if (button(last ? "Concluir lição" : "Próximo", primary, ImVec2(w, h))) {
        if (!last) openPage(page_ + 1);
        else {
            int m = module_, k = lesson_ + 1;
            if (k >= static_cast<int>(modules_[m].lessons.size())) { ++m; k = 0; }
            if (m < static_cast<int>(modules_.size())) { module_ = m; go(Screen::Trail); } else go(Screen::Trail);
        }
    }
}

void App::explain(const Page& p) {
    const float kbd = px(92), foot = px(64);
    ImGui::BeginChild("explica", ImVec2(0, ImGui::GetContentRegionAvail().y - kbd - foot));
    if (toTop_) { ImGui::SetScrollY(0); toTop_ = false; }
    const float width = std::min(ImGui::GetContentRegionAvail().x, px(980));
    const float x = (ImGui::GetContentRegionAvail().x - width) / 2;
    ImGui::Indent(std::max(x, 0.1f));
    ImGui::PushFont(fonts_.title);
    ImGui::TextUnformatted(p.title.c_str());
    ImGui::PopFont();
    int id = 0;
    for (const auto& b : p.blocks) {
        ++id;
        switch (b.kind) {
            case BlockKind::Text: richText(b.text, width, kInk); break;
            case BlockKind::Item: {
                const ImVec2 o = ImGui::GetCursorScreenPos();
                ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(o.x + px(10), o.y + px(13)), px(3), kBlue);
                ImGui::Indent(px(24));
                richText(b.text, width - px(24), kInk);
                ImGui::Unindent(px(24));
                break;
            }
            case BlockKind::Score: scoreCard(b.score, b.text, width, id); break;
            default: card(b, width);
        }
    }
    ImGui::Unindent(std::max(x, 0.1f));
    ImGui::EndChild();
    keyboard(kbd - px(10));
}

void App::exercise(const Page& p) {
    const bool play = p.kind != PageKind::Drill;
    ImGui::PushFont(fonts_.title);
    ImGui::TextUnformatted(free_ ? (p.kind == PageKind::SightRead ? "Leitura à primeira vista" : "Notas sorteadas") : p.title.c_str());
    ImGui::PopFont();
    richText(p.instruction, ImGui::GetContentRegionAvail().x, kSoft);

    // Controles
    const bool running = run_ != Run::Idle && run_ != Run::Done;
    if (running) { if (button("Parar", true)) stopRun(); }
    else {
        if (play && !score_.rhythm) {
            if (button("Play", true, ImVec2(px(92), 0))) startFollow();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("A música toca e para em cada nota sua.\nQuando você acerta, ela segue.");
            ImGui::SameLine();
        }
        if (play && button(run_ == Run::Done && lastTempo_ ? "De novo no tempo" : "Tocar no tempo", score_.rhythm)) startTempo();
        if (play && ImGui::IsItemHovered()) ImGui::SetTooltip("A música não espera: vale nota certa na hora certa.");
        if (play) ImGui::SameLine();
        if (!score_.rhythm) {
            if (button(play ? "Sem pressa" : run_ == Run::Done ? "Outra rodada" : "Começar", !play)) {
                if (!play && run_ == Run::Done) prepare();
                startWait();
            }
            if (play && ImGui::IsItemHovered()) ImGui::SetTooltip("Sem relógio: só acertar cada nota, no seu ritmo");
            ImGui::SameLine();
        }
        if (play && button("Ouvir")) listen();
        if (p.kind == PageKind::SightRead) { ImGui::SameLine(); if (button("Outra música")) prepare(); }
    }
    ImGui::SameLine(0, px(26));
    if (play) {
        if (ImGui::Checkbox("Correção ao vivo", &opt.live)) saveOptions();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Pinta cada nota na hora: verde certo, amarelo fora do tempo, vermelho errado.\nDesligada, você vê a correção só no final.");
        ImGui::SameLine();
        if (!score_.rhythm) { if (ImGui::Checkbox("Ouvir a música junto", &opt.guide)) saveOptions(); ImGui::SameLine(); }
        if (ImGui::Checkbox("Metrônomo", &opt.metronome)) saveOptions();
        ImGui::SameLine();
    }
    if (!score_.rhythm && ImGui::Checkbox("Nomes", &opt.names)) saveOptions();
    if (play) {
        ImGui::BeginDisabled(running);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(v4(kSoft), "Andamento");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(px(190));
        char fmt[48];
        std::snprintf(fmt, sizeof(fmt), "%%d%%%%  (%d bpm)", static_cast<int>(std::lround(score_.bpm * speed_ / 100.0)));
        ImGui::SliderInt("##vel", &speed_, 50, 130, fmt);
        if (score_.staves == 2) {
            ImGui::SameLine(0, px(26));
            const std::pair<const char*, int> h[] = {{"Duas mãos", 3}, {"Só a direita", 1}, {"Só a esquerda", 2}};
            for (const auto& [label, v] : h) { if (choice(label, hands_ == v)) hands_ = v; ImGui::SameLine(0, px(4)); }
        }
        ImGui::EndDisabled();
        ImGui::NewLine();
    }

    // Partitura
    const float kbd = px(92), foot = free_ ? px(8) : px(64), status = px(40);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, v4(kPaper));
    ImGui::BeginChild("partitura", ImVec2(0, ImGui::GetContentRegionAvail().y - kbd - foot - status - px(12)), ImGuiChildFlags_Borders);
    if (toTop_) { ImGui::SetScrollY(0); toTop_ = false; }
    const bool names = opt.names || (p.help && run_ != Run::Done);
    view_.layout(score_, ImGui::GetContentRegionAvail().x - px(6), px(static_cast<float>(opt.space)), names, static_cast<Naming>(opt.naming));
    // Tela baixa: encolhe ate as duas pautas caberem inteiras.
    float top0, bottom0;
    view_.systemSpan(0, top0, bottom0);
    const float room = ImGui::GetWindowHeight() - px(24);
    if (score_.staves == 2 && bottom0 - top0 > room)
        view_.layout(score_, ImGui::GetContentRegionAvail().x - px(6), std::max(px(6), px(static_cast<float>(opt.space)) * room / (bottom0 - top0)), names, static_cast<Naming>(opt.naming));
    const ImVec2 o = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    double tick = -1;
    if (run_ == Run::Wait && wait_ && !wait_->done()) tick = wait_->steps[wait_->current()].tick;
    if (run_ == Run::Tempo || run_ == Run::Listen) tick = (io_.now() - start_) * bpm_ / 60 * kTicks;
    if (run_ == Run::Follow && follow_) tick = follow_->position(io_.now());
    if (tick >= 0) {
        view_.drawCursor(dl, o, tick, (run_ == Run::Wait || run_ == Run::Follow) && errorsHere_ ? IM_COL32(210, 52, 52, 40) : kBlueSoft);
        // Mantem o sistema atual visivel (e o seguinte, se couber).
        float top, bottom;
        view_.systemSpan(tick, top, bottom);
        const float view = ImGui::GetWindowHeight() - px(30), s = ImGui::GetScrollY();
        const float want = top < s || bottom > s + view ? std::max(0.f, top - px(6)) : s;
        if (want != s) ImGui::SetScrollY(want);
    }
    const auto& marks = tempo_ ? tempo_->marks : follow_ ? follow_->wait.marks : wait_ ? wait_->marks : std::vector<Mark>();
    const bool show = run_ == Run::Done || (run_ == Run::Wait) || ((run_ == Run::Tempo || run_ == Run::Follow) && opt.live);
    const int mask = hands();
    view_.draw(dl, o, {}, [&](int i, int) -> ImU32 {
        if (!(mask >> score_.notes[i].staff & 1)) return IM_COL32(150, 160, 175, 255);  // a mao que o app toca
        if (!show || static_cast<size_t>(i) >= marks.size()) return 0;
        return markColor(marks[i]);
    });
    ImGui::Dummy(ImVec2(view_.width(), view_.height()));
    ImGui::EndChild();
    ImGui::PopStyleColor();

    // Linha de situacao
    ImGui::BeginChild("situacao", ImVec2(0, status));
    ImGui::AlignTextToFramePadding();
    if (run_ == Run::Done) result(p);
    else if (run_ == Run::Follow && follow_ && tick >= 0) {
        if (lastWrong_ >= 0 && opt.live) ImGui::TextColored(v4(kRed), "Você tocou %s. A música está esperando a nota do cursor.", name(lastWrong_).c_str());
        else if (follow_->holding(io_.now())) { ImGui::PushFont(fonts_.bold); ImGui::TextColored(v4(kBlue), "Sua vez: toque a nota do cursor"); ImGui::PopFont(); }
        else if (early_) ImGui::TextColored(v4(kAmber), "Cedo demais: espere o cursor chegar na nota.");
        else ImGui::TextColored(v4(kSoft), "%d de %d", follow_->wait.current(), static_cast<int>(follow_->wait.steps.size()));
    } else if (run_ == Run::Tempo || run_ == Run::Follow) {
        if (tick < 0) {
            const int beats = static_cast<int>(std::ceil(-tick / pulseTicks(score_)));
            ImGui::PushFont(fonts_.bold);
            ImGui::TextColored(v4(kBlue), "Prepare-se: entra em %d", beats);
            ImGui::PopFont();
        } else if (opt.live && tempo_) {
            const auto n = [&](Mark m) { return static_cast<int>(std::count(tempo_->marks.begin(), tempo_->marks.end(), m)); };
            ImGui::TextColored(v4(kGreen), "Certas %d", n(Mark::Hit)); ImGui::SameLine(0, px(22));
            ImGui::TextColored(v4(kAmber), "Fora do tempo %d", n(Mark::Off)); ImGui::SameLine(0, px(22));
            ImGui::TextColored(v4(kRed), "Perdidas %d", n(Mark::Miss)); ImGui::SameLine(0, px(22));
            ImGui::TextColored(v4(kSoft), "Teclas a mais %d", tempo_->extras);
        } else ImGui::TextColored(v4(kSoft), "A correção aparece no final.");
    } else if (run_ == Run::Wait && wait_) {
        if (lastWrong_ >= 0) ImGui::TextColored(v4(kRed), "Você tocou %s. Olhe a posição na pauta e tente de novo.", name(lastWrong_).c_str());
        else ImGui::TextColored(v4(kSoft), "%d de %d", wait_->current(), static_cast<int>(wait_->steps.size()));
    } else if (run_ == Run::Idle && !free_) {
        const int t = bestOf(p, true), w = bestOf(p, false);
        std::string s;
        if (play && t >= 0) s += "Melhor no tempo: " + std::to_string(t) + "%   ";
        if (w >= 0) s += (play ? "Com espera: " : "Melhor: ") + std::to_string(w) + "%";
        ImGui::TextColored(v4(kSoft), "%s", s.empty() ? (play ? "Para dominar: 80%% ou mais no tempo." : "Para dominar: 80%% ou mais.") : s.c_str());
    }
    ImGui::EndChild();
    keyboard(kbd - px(10));
}

void App::result(const Page& p) {
    const bool good = percent_ >= kPass;
    ImGui::PushFont(fonts_.title);
    ImGui::TextColored(v4(good ? kGreen : kAmber), "%d%%", percent_);
    ImGui::PopFont();
    ImGui::SameLine(0, px(16));
    ImGui::AlignTextToFramePadding();
    std::string msg;
    if (tempo_) {
        const double ms = tempo_->averageOffsetMs();
        const int miss = static_cast<int>(std::count(tempo_->marks.begin(), tempo_->marks.end(), Mark::Miss));
        if (std::fabs(ms) > 45) msg = ms > 0 ? "Você está tocando um pouco atrasado: leia uma nota à frente." : "Você está adiantando: espere o clique do metrônomo.";
        else if (miss > static_cast<int>(tempo_->marks.size()) / 4) msg = "Muitas notas perdidas. Baixe o andamento ou toque sem pressa antes.";
        else if (tempo_->extras > 3) msg = "Várias teclas a mais. Reveja a posição da mão antes de começar.";
        else msg = good ? "Notas e tempo no lugar." : "Quase lá. Repita os compassos em amarelo e vermelho.";
        if (!counted_) msg += speed_ < 75 ? " (Abaixo de 75% do andamento não conta como dominado.)" : " (Uma mão só: treino, não conta como dominado.)";
    } else if (follow_) {
        const int h = follow_->holds;
        msg = h == 0 ? "A música não precisou esperar. " : "A música esperou você " + std::to_string(h) + (h == 1 ? " vez. " : " vezes. ");
        msg += !good ? "Repita com calma, olhando a nota seguinte." : h * 5 <= static_cast<int>(follow_->wait.steps.size()) ? "Pronto para \"Tocar no tempo\"." : "Repita até ela quase não parar.";
    } else if (wait_) {
        char t[96];
        std::snprintf(t, sizeof(t), "Média de %.1f s por nota. ", wait_->averageSeconds());
        msg = t;
        msg += p.kind == PageKind::Drill ? (good ? (wait_->averageSeconds() > 2 ? "Certo; agora busque velocidade." : "Leitura firme.") : "As notas que você errou vão aparecer mais na próxima.")
                                         : (good ? "Agora toque no tempo." : "Repita com calma antes de ir para o tempo.");
    }
    ImGui::TextUnformatted(msg.c_str());
}

void App::quiz(const Page& p) {
    const float foot = px(64);
    ImGui::PushFont(fonts_.title);
    ImGui::TextUnformatted(p.title.c_str());
    ImGui::PopFont();
    richText(p.instruction, ImGui::GetContentRegionAvail().x, kSoft);
    ImGui::BeginChild("quiz", ImVec2(0, ImGui::GetContentRegionAvail().y - foot));
    if (question_ >= static_cast<int>(p.questions.size())) {
        ImGui::PushFont(fonts_.huge);
        ImGui::TextColored(v4(percent_ >= kPass ? kGreen : kAmber), "%d%%", percent_);
        ImGui::PopFont();
        ImGui::Text("%d de %d respostas certas.", right_, static_cast<int>(p.questions.size()));
        if (button("Refazer")) prepare();
        ImGui::EndChild();
        return;
    }
    const Question& q = p.questions[question_];
    if (order_.empty()) {
        for (size_t i = 0; i < q.options.size(); ++i) order_.push_back(static_cast<int>(i));
        std::shuffle(order_.begin(), order_.end(), rng_);
    }
    const float width = std::min(ImGui::GetContentRegionAvail().x, px(860));
    ImGui::TextColored(v4(kSoft), "Pergunta %d de %d", question_ + 1, static_cast<int>(p.questions.size()));
    ImGui::PushFont(fonts_.bold);
    ImGui::PushTextWrapPos(width);
    ImGui::TextWrapped("%s", q.text.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
    if (q.hasScore) scoreCard(q.score, "", width, 900 + question_);
    for (int i : order_) {
        ImGui::PushID(i);
        const bool done = answered_ >= 0;
        const bool good = done && i == 0, bad = done && i == answered_ && i != 0;
        if (good || bad) {
            ImGui::PushStyleColor(ImGuiCol_Button, v4(good ? kGreen : kRed));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, v4(good ? kGreen : kRed));
            ImGui::PushStyleColor(ImGuiCol_Text, v4(kPaper));
            ImGui::Button(q.options[i].c_str(), ImVec2(width, px(42)));
            ImGui::PopStyleColor(3);
        } else if (button(q.options[i].c_str(), false, ImVec2(width, px(42))) && !done) {
            answered_ = i;
            right_ += i == 0;
        }
        ImGui::PopID();
    }
    if (answered_ >= 0) {
        ImGui::TextColored(v4(answered_ == 0 ? kGreen : kRed), answered_ == 0 ? "Certo." : "A resposta certa está em verde.");
        ImGui::SameLine();
        if (button("Continuar", true)) {
            answered_ = -1;
            order_.clear();
            if (exampleId_ >= 0) { io_.stop(); exampleId_ = -1; }
            if (++question_ == static_cast<int>(p.questions.size())) {
                counted_ = true;
                finish(static_cast<int>(std::lround(100.0 * right_ / p.questions.size())), false);
            }
        }
    }
    ImGui::EndChild();
}

void App::freePractice() {
    ImGui::BeginChild("livre");
    const float w = std::min(ImGui::GetContentRegionAvail().x, px(1000));
    auto title = [&](const char* t, const char* sub) {
        ImGui::Dummy(ImVec2(0, px(6)));
        ImGui::PushFont(fonts_.title);
        ImGui::TextUnformatted(t);
        ImGui::PopFont();
        richText(sub, w, kSoft);
    };
    title("Leitura à primeira vista", "Uma música inédita a cada vez, no nível que você escolher. É o treino que mais ensina a ler: toque uma vez sem parar, veja a correção e passe para a próxima.");
    const float bw = (w - px(10)) / 2;
    for (int i = 1; i <= 8; ++i) {
        char label[96];
        std::snprintf(label, sizeof(label), "%d.  %s", i, kLevels[i]);
        ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.04f, 0.5f));
        if (choice(label, freeLevel_ == i, ImVec2(bw, px(40)))) freeLevel_ = i;
        ImGui::PopStyleVar();
        if (i % 2) ImGui::SameLine();
    }
    if (button("Gerar música", true)) {
        Page p;
        p.kind = PageKind::SightRead;
        p.level = freeLevel_;
        p.title = "Treino livre";
        p.instruction = std::string("Nível ") + std::to_string(freeLevel_) + ": " + kLevels[freeLevel_] + ". Olhe tom, compasso e o ritmo mais difícil antes de começar.";
        openFree(p);
        ImGui::EndChild();
        return;
    }

    title("Notas sorteadas", "Reconhecimento rápido. As notas que você erra ou demora a achar aparecem mais vezes.");
    const char* clefs[] = {"Clave de sol", "Clave de fá", "As duas"};
    for (int i = 0; i < 3; ++i) { if (choice(clefs[i], freeClef_ == i)) freeClef_ = i; ImGui::SameLine(); }
    ImGui::SameLine(0, px(26));
    const char* ranges[] = {"Dentro da pauta", "Com linhas suplementares"};
    for (int i = 0; i < 2; ++i) { ImGui::PushID(i + 50); if (choice(ranges[i], freeRange_ == i)) freeRange_ = i; ImGui::PopID(); ImGui::SameLine(); }
    ImGui::NewLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Tom");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(px(220));
    if (ImGui::BeginCombo("##tom", keyName(freeKey_ - 6, static_cast<Naming>(opt.naming)).c_str())) {
        for (int i = 0; i < 13; ++i) if (ImGui::Selectable(keyName(i - 6, static_cast<Naming>(opt.naming)).c_str(), i == freeKey_)) freeKey_ = i;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    auto openDrill = [&](Page p) {
        p.kind = PageKind::Drill;
        p.title = "Treino livre";
        p.count = 24;
        p.instruction = "Leia e toque cada nota. O cursor só anda quando você acerta.";
        openFree(p);
    };
    if (button("Sortear notas", true)) {
        Page p;
        p.clef = freeClef_ == 1 ? Clef::Fa : Clef::Sol;
        p.bothClefs = freeClef_ == 2;
        p.fifths = freeKey_ - 6;
        const int extra = freeRange_ ? 4 : 0;
        auto add = [&](int lo, int hi) {
            for (int d = lo - extra; d <= hi + extra; ++d) {
                const Pitch x{d % 7, keyAlter(p.fifths, d % 7), d / 7};
                if (x.midi() < 36 || x.midi() > 96) continue;
                if (p.bothClefs && (lo == 18 ? x.midi() > 60 : x.midi() < 60)) continue;
                p.items.push_back({{x}, ""});
            }
        };
        if (freeClef_ != 1) add(30, 38);  // E4..F5
        if (freeClef_ != 0) add(18, 26);  // G2..A3
        openDrill(p);
        ImGui::EndChild();
        return;
    }
    // Pontos fracos, tirados do historico
    std::vector<std::pair<double, std::string>> weak;
    for (const auto& [k, n] : progress.notes) if (n.seen >= 3) weak.push_back({static_cast<double>(n.wrong) / n.seen * 3 + n.seconds, k});
    std::sort(weak.rbegin(), weak.rend());
    ImGui::SameLine();
    ImGui::BeginDisabled(weak.size() < 4);
    if (button("Só minhas notas fracas")) {
        Page p;
        p.bothClefs = true;
        for (size_t i = 0; i < weak.size() && i < 8; ++i) {
            DrillItem d;
            if (parsePitches(weak[i].second.substr(weak[i].second.find(':') + 1), d.pitches)) p.items.push_back(d);
        }
        ImGui::EndDisabled();
        openDrill(p);
        ImGui::EndChild();
        return;
    }
    ImGui::EndDisabled();
    if (weak.size() < 4 && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Faça alguns exercícios primeiro: o app ainda está conhecendo a sua leitura.");
    ImGui::EndChild();
}

void App::stats() {
    ImGui::BeginChild("progresso");
    const int day = today();
    int lessons = 0, done = 0;
    for (const auto& m : modules_) for (const auto& l : m.lessons) { ++lessons; done += lessonDone(l) >= 1.f; }
    const int streak = progress.streak(day);
    auto big = [&](const std::string& v, const char* t) {
        ImGui::BeginGroup();
        ImGui::PushFont(fonts_.huge);
        ImGui::TextUnformatted(v.c_str());
        ImGui::PopFont();
        ImGui::TextColored(v4(kSoft), "%s", t);
        ImGui::EndGroup();
        ImGui::SameLine(0, px(60));
    };
    big(std::to_string(done) + "/" + std::to_string(lessons), "lições dominadas");
    big(std::to_string(streak), streak == 1 ? "dia seguido de estudo" : "dias seguidos de estudo");
    const auto it = progress.days.find(day);
    big(std::to_string(it == progress.days.end() ? 0 : static_cast<int>(it->second / 60)) + " min", "hoje");
    ImGui::NewLine();
    ImGui::Dummy(ImVec2(0, px(10)));
    ImGui::PushFont(fonts_.bold);
    ImGui::TextUnformatted("Últimos 14 dias (minutos)");
    ImGui::PopFont();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    double most = 20;
    for (int i = 0; i < 14; ++i) { const auto d = progress.days.find(day - i); if (d != progress.days.end()) most = std::max(most, d->second / 60); }
    for (int i = 0; i < 14; ++i) {
        const auto d = progress.days.find(day - 13 + i);
        const double min = d == progress.days.end() ? 0 : d->second / 60;
        const float x = o.x + i * px(46), h = static_cast<float>(min / most) * px(110);
        dl->AddRectFilled(ImVec2(x, o.y + px(130) - std::max(h, 2.f)), ImVec2(x + px(34), o.y + px(130)), min > 0 ? kBlue : kEdge, px(4));
        if (min >= 1) {
            const std::string t = std::to_string(static_cast<int>(min));
            dl->AddText(ImVec2(x + px(17) - ImGui::CalcTextSize(t.c_str()).x / 2, o.y + px(106) - h), kSoft, t.c_str());
        }
    }
    ImGui::Dummy(ImVec2(px(660), px(146)));
    ImGui::PushFont(fonts_.bold);
    ImGui::TextUnformatted("Suas notas, da mais difícil para a mais fácil");
    ImGui::PopFont();
    std::vector<std::pair<double, std::string>> rank;
    for (const auto& [k, n] : progress.notes) if (n.seen) rank.push_back({static_cast<double>(n.wrong) / n.seen * 3 + n.seconds, k});
    std::sort(rank.rbegin(), rank.rend());
    if (rank.empty()) ImGui::TextColored(v4(kSoft), "Aparecem aqui depois do primeiro exercício de notas.");
    else if (ImGui::BeginTable("notas", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchSame, ImVec2(px(720), 0))) {
        ImGui::TableSetupColumn("Nota"); ImGui::TableSetupColumn("Clave"); ImGui::TableSetupColumn("Acertos"); ImGui::TableSetupColumn("Tempo de leitura");
        ImGui::TableHeadersRow();
        for (size_t i = 0; i < rank.size() && i < 20; ++i) {
            const std::string& k = rank[i].second;
            const NoteStat& n = progress.notes[k];
            Pitch p;
            parsePitch(k.substr(k.find(':') + 1), p);
            ImGui::TableNextColumn(); ImGui::Text("%s, oitava %d", pitchName(p, static_cast<Naming>(opt.naming)).c_str(), p.octave);
            ImGui::TableNextColumn(); ImGui::TextUnformatted(k[0] == 's' ? "Sol" : "Fá");
            ImGui::TableNextColumn(); ImGui::Text("%d%%", 100 - 100 * n.wrong / n.seen);
            ImGui::TableNextColumn(); ImGui::Text("%.1f s", n.seconds);
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();
}

void App::settings() {
    ImGui::BeginChild("ajustes");
    bool changed = false, audio = false;
    auto head = [&](const char* t) { ImGui::Dummy(ImVec2(0, px(6))); ImGui::PushFont(fonts_.bold); ImGui::TextUnformatted(t); ImGui::PopFont(); };
    head("Leitura");
    const char* namings[] = {"Dó (C)", "Dó", "C"};
    for (int i = 0; i < 3; ++i) { ImGui::PushID(i); if (choice(namings[i], opt.naming == i)) { opt.naming = i; changed = true; } ImGui::PopID(); ImGui::SameLine(); }
    ImGui::AlignTextToFramePadding(); ImGui::TextColored(v4(kSoft), "nomes das notas");
    const char* hints[] = {"Nunca", "Depois de errar", "Sempre"};
    for (int i = 0; i < 3; ++i) { ImGui::PushID(i + 10); if (choice(hints[i], opt.hint == i)) { opt.hint = i; changed = true; } ImGui::PopID(); ImGui::SameLine(); }
    ImGui::AlignTextToFramePadding(); ImGui::TextColored(v4(kSoft), "mostrar a tecla certa no teclado da tela");
    ImGui::SetNextItemWidth(px(260));
    changed |= ImGui::SliderInt("Tamanho da partitura", &opt.space, 8, 16);

    head("Som");
    const char* inst[] = {"Piano", "Rhodes"};
    for (int i = 0; i < 2; ++i) { if (choice(inst[i], opt.instrument == i) && opt.instrument != i) { opt.instrument = i; io_.setInstrument(i); changed = true; } ImGui::SameLine(); }
    ImGui::SetNextItemWidth(px(220));
    if (ImGui::SliderFloat("Volume", &opt.volume, 0.f, 1.5f, "%.2f")) { io_.setVolume(opt.volume); changed = true; }
    ImGui::SetNextItemWidth(px(420));
    if (ImGui::BeginCombo("Saída de áudio", opt.device.empty() ? "Padrão do Windows" : opt.device.c_str())) {
        if (ImGui::Selectable("Padrão do Windows", opt.device.empty())) { opt.device.clear(); audio = true; }
        for (const auto& d : outputs_) if (ImGui::Selectable(d.c_str(), d == opt.device)) { opt.device = d; audio = true; }
        ImGui::EndCombo();
    }
    for (int ms : {2, 3, 5, 10, 20}) {
        char l[16];
        std::snprintf(l, sizeof(l), "%d ms", ms);
        if (choice(l, opt.bufferMs == ms)) { opt.bufferMs = ms; audio = true; }
        ImGui::SameLine();
    }
    ImGui::AlignTextToFramePadding(); ImGui::TextColored(v4(kSoft), "buffer: se estalar, aumente");
    if (ImGui::Checkbox("Modo exclusivo (menor atraso; os outros programas ficam mudos)", &opt.exclusive)) audio = true;
    if (button("Reconectar teclado e áudio")) { io_.reconnect(); audio = true; }
    if (audio) { io_.setAudio(opt.device, opt.bufferMs, opt.exclusive); changed = true; }
    ImGui::TextColored(v4(kSoft), "%s", io_.audioStatus().empty() ? "Sem saída de áudio." : io_.audioStatus().c_str());

    head("Calibrar o tempo");
    richText("Se o app diz que você está sempre atrasado, mas você toca junto com o clique, calibre: toque qualquer tecla junto com os 12 cliques.", std::min(ImGui::GetContentRegionAvail().x, px(860)), kSoft);
    if (!calibrating_) {
        if (button("Calibrar")) {
            stopRun();
            calibrating_ = true;
            calHits_.clear();
            calResult_.clear();
            calStart_ = io_.now() + 0.8;
            std::vector<Click> clicks;
            for (int i = 0; i < 12; ++i) clicks.push_back({calStart_ + i * 0.6, i % 4 == 0});
            calStart_ += io_.outputDelay();
            io_.play({}, std::move(clicks));
        }
    } else {
        ImGui::TextColored(v4(kBlue), "Toque junto com o clique... %d", static_cast<int>(calHits_.size()));
        if (io_.now() > calStart_ + 12 * 0.6 + 0.3) {
            calibrating_ = false;
            std::vector<double> d;
            for (double t : calHits_) {
                const double beat = std::round((t - calStart_) / 0.6);
                if (beat >= 2 && beat < 12) d.push_back(t - calStart_ - beat * 0.6);  // os 2 primeiros sao aquecimento
            }
            if (d.size() < 6) calResult_ = "Poucas batidas. Tente de novo, uma por clique.";
            else {
                std::sort(d.begin(), d.end());
                opt.latencyMs = std::clamp(static_cast<int>(std::lround(d[d.size() / 2] * 1000)), -150, 250);
                changed = true;
                calResult_ = "Pronto: correção ajustada.";
            }
        }
    }
    ImGui::SetNextItemWidth(px(260));
    changed |= ImGui::SliderInt("Ajuste fino", &opt.latencyMs, -150, 250, "%d ms");
    if (!calResult_.empty()) ImGui::TextUnformatted(calResult_.c_str());
    ImGui::Dummy(ImVec2(0, px(10)));
    ImGui::TextColored(v4(kSoft), "Piano: Salamander Grand Piano V3, Alexander Holm (CC-BY 3.0). Rhodes: jRhodes3c, Jeff Learman (CC BY-NC-SA 4.0, uso não comercial).");
    ImGui::TextColored(v4(kSoft), "Notação: Bravura, Steinberg (OFL). Texto: IBM Plex Sans (OFL).");
    if (changed) { saveOptions(); progress.save(); }
    ImGui::EndChild();
}
