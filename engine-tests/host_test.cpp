// Teste do motor no PC (sem Android): parser MIDI, carregamento, latencia de
// ataque, carga de CPU e uma demo renderizada em WAV.
//
//   cmake -S engine-tests -B build-host && cmake --build build-host
//   ./build-host/host_test app/src/main/assets demo.wav

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "../app/src/main/cpp/engine/MidiParser.h"
#include "../app/src/main/cpp/engine/PianoEngine.h"
#include "../app/src/main/cpp/engine/Prefetcher.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FALHOU: %s (linha %d)\n", #cond, __LINE__); ++failures; } } while (0)

static void testParser() {
    MidiParser p;
    std::vector<uint32_t> got;
    auto emit = [&](uint8_t s, uint8_t a, uint8_t b) { got.push_back(s | a << 8 | b << 16); };
    // Note on, running status com clock (F8) intercalado, SysEx no meio e program change.
    const uint8_t bytes[] = {0x90, 60, 100, 0xF8, 62, 0x7F, 0xF0, 1, 2, 3, 0xF7, 0x80, 60, 0, 0xC0, 5, 0xB0, 64, 127};
    p.feed(bytes, 4, emit);
    p.feed(bytes + 4, sizeof(bytes) - 4, emit);
    CHECK(got.size() == 5);
    if (got.size() == 5) {
        CHECK(got[0] == (0x90u | 60 << 8 | 100 << 16));
        CHECK(got[1] == (0x90u | 62 << 8 | 127 << 16));
        CHECK(got[2] == (0x80u | 60 << 8));
        CHECK(got[3] == (0xC0u | 5 << 8));
        CHECK(got[4] == (0xB0u | 64 << 8 | 127 << 16));
    }
}

static void writeWav(const std::string& path, const std::vector<float>& s, int sr) {
    std::ofstream f(path, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<char*>(&v), 2); };
    const uint32_t bytes = static_cast<uint32_t>(s.size() * 2);
    f.write("RIFF", 4); u32(36 + bytes); f.write("WAVEfmt ", 8);
    u32(16); u16(1); u16(2); u32(sr); u32(sr * 4); u16(4); u16(16);
    f.write("data", 4); u32(bytes);
    for (float x : s) { int16_t v = static_cast<int16_t>(std::lround(std::fmax(-1.f, std::fmin(1.f, x)) * 32767)); f.write(reinterpret_cast<char*>(&v), 2); }
}

int main(int argc, char** argv) {
    const std::string assets = argc > 1 ? argv[1] : "app/src/main/assets";
    const std::string wavOut = argc > 2 ? argv[2] : "";
    const int layers = argc > 3 ? std::atoi(argv[3]) : 4;
    const std::string fullCacheDir = argc > 4 ? argv[4] : "";  // vazio: pula o piano completo
    testParser();

    FileReader reader = [&](const std::string& name, std::vector<uint8_t>& out) {
        std::ifstream f(assets + "/" + name, std::ios::binary);
        if (!f) return false;
        out.assign(std::istreambuf_iterator<char>(f), {});
        return true;
    };
    std::atomic<float> progress{0.f};
    std::string err;
    auto t0 = std::chrono::steady_clock::now();
    auto bank = loadSampleBank(layers, reader, &progress, nullptr, &err);
    const double loadS = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    CHECK(bank != nullptr);
    if (!bank) { std::printf("erro: %s\n", err.c_str()); return 1; }
    std::printf("banco %d camadas: %.1f MB, carregado em %.2f s\n", layers, bank->bytes() / 1e6, loadS);

    const int sr = 48000;
    auto engine = std::make_unique<PianoEngine>();
    engine->prepare(sr);
    engine->setBank(bank.get());
    std::vector<float> buf(2 * 4096);
    engine->render(buf.data(), 96);
    CHECK(engine->bankInUse() == bank.get());

    // Latencia de ataque: note-on no inicio do bloco -> primeiro sample audivel.
    for (int vel : {20, 64, 127}) {
        for (int key : {21, 60, 108}) {
            engine->handleMidi(0x90, key, vel);
            std::fill(buf.begin(), buf.end(), 0.f);
            engine->render(buf.data(), 4096);
            int first = -1;
            float peak = 0.f;
            for (int i = 0; i < 4096; ++i) {
                const float a = std::fmax(std::fabs(buf[2 * i]), std::fabs(buf[2 * i + 1]));
                peak = std::fmax(peak, a);
            }
            for (int i = 0; i < 4096 && first < 0; ++i)
                if (std::fmax(std::fabs(buf[2 * i]), std::fabs(buf[2 * i + 1])) > peak * 0.02f) first = i;
            std::printf("  ataque tecla %3d vel %3d: inicio do som em %.2f ms (pico %.3f)\n", key, vel, first * 1000.0 / sr, peak);
            CHECK(first >= 0 && first < sr * 0.003);  // som comeca em menos de 3 ms
            engine->handleMidi(0xB0, 120, 0);
            engine->render(buf.data(), 4096);
        }
    }

    // Velocity monotonica: mais forca => mais volume (sem degraus invertidos).
    {
        float prev = 0.f;
        int inversions = 0;
        for (int vel = 1; vel <= 127; vel += 2) {
            float gain = 0.f;
            const Sample* s = bank->find(60, static_cast<float>(vel), &gain);
            const float level = std::pow(10.f, s->loudnessDb / 20.f) * gain;
            if (level < prev * 0.97f) ++inversions;
            prev = level;
        }
        std::printf("  inversoes de dinamica na curva de velocity: %d\n", inversions);
        CHECK(inversions == 0);
    }

    // Estresse de CPU: pedal abaixado e 88 notas tocadas rapidamente (modo normal e leve).
    for (bool light : {false, true}) {
        engine->lightMode = light;
        engine->handleMidi(0xB0, 64, 127);
        const int seconds = 6;
        double renderTime = 0;
        int key = 21;
        float maxAbs = 0.f;
        bool finite = true;
        for (int b = 0; b < seconds * sr / 192; ++b) {
            if (b % 3 == 0) { engine->handleMidi(0x90, key, 40 + (key * 7) % 87); key = key >= 108 ? 21 : key + 1; }
            auto s = std::chrono::steady_clock::now();
            engine->render(buf.data(), 192);
            renderTime += std::chrono::duration<double>(std::chrono::steady_clock::now() - s).count();
            for (int i = 0; i < 384; ++i) { maxAbs = std::fmax(maxAbs, std::fabs(buf[i])); finite &= std::isfinite(buf[i]); }
        }
        std::printf("  estresse%s: %d vozes ativas, CPU %.2f%% de um nucleo (PC), pico %.3f\n", light ? " (modo leve)" : "",
                    engine->activeVoices.load(), 100.0 * renderTime / seconds, maxAbs);
        if (light) CHECK(engine->activeVoices.load() <= PianoEngine::kMaxActiveVoicesLight + 24);
        CHECK(finite);
        CHECK(maxAbs <= 1.0f);
        CHECK(engine->activeVoices.load() <= PianoEngine::kPoolVoices);
        engine->handleMidi(0xB0, 64, 0);
        engine->handleMidi(0xB0, 123, 0);
        for (int i = 0; i < 6 * sr / 192; ++i) engine->render(buf.data(), 192);  // agudos sem abafador soam ~3,5 s
        std::printf("  vozes apos soltar pedal: %d\n", engine->activeVoices.load());
        CHECK(engine->activeVoices.load() == 0);
    }
    engine->lightMode = false;

    // Troca de banco: vozes antigas sao descartadas.
    engine->handleMidi(0x90, 60, 90);
    engine->setBank(nullptr);
    engine->render(buf.data(), 64);
    CHECK(engine->bankInUse() == nullptr);
    CHECK(engine->activeVoices.load() == 0);
    engine->setBank(bank.get());

    if (!wavOut.empty()) {
        // Demo: escala, acorde com pedal, dinamica pp->ff e notas graves/agudas.
        struct Ev { double t; uint8_t s, a, b; };
        std::vector<Ev> evs;
        const int scale[] = {60, 62, 64, 65, 67, 69, 71, 72};
        for (int i = 0; i < 8; ++i) { evs.push_back({i * 0.25, 0x90, (uint8_t)scale[i], 80}); evs.push_back({i * 0.25 + 0.22, 0x80, (uint8_t)scale[i], 0}); }
        evs.push_back({2.2, 0xB0, 64, 127});
        for (int k : {36, 48, 55, 64, 67, 72}) evs.push_back({2.3 + (k - 36) * 0.004, 0x90, (uint8_t)k, 85});
        for (int k : {36, 48, 55, 64, 67, 72}) evs.push_back({2.9, 0x80, (uint8_t)k, 0});
        evs.push_back({5.5, 0xB0, 64, 0});
        for (int i = 0; i < 8; ++i) { evs.push_back({6.0 + i * 0.3, 0x90, 67, (uint8_t)(10 + i * 16)}); evs.push_back({6.25 + i * 0.3, 0x80, 67, 0}); }
        for (int k : {21, 28, 33}) { evs.push_back({9.0, 0x90, (uint8_t)k, 100}); evs.push_back({11.0, 0x80, (uint8_t)k, 0}); }
        for (int i = 0; i < 12; ++i) { evs.push_back({11.5 + i * 0.09, 0x90, (uint8_t)(96 + i), 70}); evs.push_back({11.58 + i * 0.09, 0x80, (uint8_t)(96 + i), 0}); }
        std::sort(evs.begin(), evs.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
        std::vector<float> out;
        size_t e = 0;
        const int blk = 96;
        for (int f = 0; f < sr * 15; f += blk) {
            while (e < evs.size() && evs[e].t * sr <= f) { engine->handleMidi(evs[e].s, evs[e].a, evs[e].b); ++e; }
            engine->render(buf.data(), blk);
            out.insert(out.end(), buf.begin(), buf.begin() + 2 * blk);
        }
        writeWav(wavOut, out, sr);
        std::printf("demo gravada em %s\n", wavOut.c_str());
    }

    // ---- Nota repetida (self-mask): uma repeticao fraca nao corta a nota forte ----
    {
        engine->setBank(bank.get());
        engine->render(buf.data(), 64);
        engine->handleMidi(0xB0, 123, 0);
        for (int i = 0; i < 4 * sr / 480; ++i) engine->render(buf.data(), 480);
        auto rms = [&](int blocks) {
            double acc = 0;
            for (int b = 0; b < blocks; ++b) {
                engine->render(buf.data(), 480);
                for (int i = 0; i < 960; ++i) acc += buf[i] * buf[i];
            }
            return std::sqrt(acc / (blocks * 960.0));
        };
        // Mesmo trecho com e sem uma repeticao bem fraca aos 0,7 s: o nivel aos 1,2-1,4 s deve ser igual.
        auto run = [&](bool restrike) {
            engine->handleMidi(0xB0, 123, 0);
            for (int i = 0; i < 8 * sr / 480; ++i) engine->render(buf.data(), 480);
            engine->handleMidi(0xB0, 64, 127);
            engine->handleMidi(0x90, 60, 120);
            engine->handleMidi(0x80, 60, 0);
            rms(70);
            if (restrike) { engine->handleMidi(0x90, 60, 15); engine->handleMidi(0x80, 60, 0); }
            rms(50);
            return rms(20);
        };
        const double before = run(false);
        const double after = run(true);
        std::printf("  repeticao fraca com pedal: nivel sem %.4f, com %.4f, vozes %d\n", before, after, engine->activeVoices.load());
        CHECK(after > before * 0.8);              // antes da correcao a nota forte sumia em 0,35 s
        CHECK(engine->activeVoices.load() == 2);
        engine->handleMidi(0x90, 60, 127);        // repeticao mais forte: as anteriores somem devagar
        engine->handleMidi(0x80, 60, 0);
        for (int i = 0; i < 2 * sr / 480; ++i) engine->render(buf.data(), 480);
        std::printf("  repeticao forte: %d voz(es) depois de 2 s\n", engine->activeVoices.load());
        CHECK(engine->activeVoices.load() == 1);
        engine->handleMidi(0xB0, 64, 0);
        engine->handleMidi(0xB0, 123, 0);
        for (int i = 0; i < 6 * sr / 480; ++i) engine->render(buf.data(), 480);
    }

    // ---- Reverb FDN: tempo de decaimento medido x configurado; shimmer estavel ----
    {
        const char* names[] = {"Sala", "Hall", "Catedral", "Plate", "Worship Ambient", "Shimmer"};
        for (int p = 0; p < AmbienceReverb::kNumPresets; ++p) {
            AmbienceReverb rv;
            rv.setSampleRate(static_cast<float>(sr));
            const auto prm = AmbienceReverb::preset(p);
            rv.setParams(prm);
            const int total = static_cast<int>(std::min(prm.decaySec * 1.2f, 14.f) * sr);
            std::vector<float> inL(480, 0.f), inR(480, 0.f), oL(480), oR(480), energy;
            float peak = 0.f;
            bool finite = true;
            for (int f = 0; f < total; f += 480) {
                std::fill(inL.begin(), inL.end(), 0.f);
                if (f < sr / 10)  // rajada de ruido de 100 ms
                    for (int i = 0; i < 480; ++i) inL[i] = inR[i] = ((std::rand() % 2001) - 1000) / 1000.f * 0.5f;
                else std::fill(inR.begin(), inR.end(), 0.f);
                std::fill(oL.begin(), oL.end(), 0.f);
                std::fill(oR.begin(), oR.end(), 0.f);
                rv.process(inL.data(), inR.data(), oL.data(), oR.data(), 480);
                double e = 0;
                for (int i = 0; i < 480; ++i) { e += oL[i] * oL[i] + oR[i] * oR[i]; finite &= std::isfinite(oL[i]); peak = std::fmax(peak, std::fabs(oL[i])); }
                energy.push_back(static_cast<float>(e));
            }
            // T60 pela inclinacao entre -5 dB e -25 dB do pico de energia (por bloco de 10 ms).
            const float maxE = *std::max_element(energy.begin(), energy.end());
            int i5 = -1, i25 = -1;
            const int imax = static_cast<int>(std::max_element(energy.begin(), energy.end()) - energy.begin());
            for (int i = imax; i < static_cast<int>(energy.size()); ++i) {
                const float db = 10.f * std::log10(energy[i] / maxE + 1e-30f);
                if (i5 < 0 && db < -5.f) i5 = i;
                if (i25 < 0 && db < -25.f) { i25 = i; break; }
            }
            const float t60 = (i5 >= 0 && i25 > i5) ? (i25 - i5) * 0.01f * 3.f : -1.f;
            std::printf("  reverb %-16s T60 medido %.1f s (configurado %.1f s), pico %.2f\n", names[p], t60, prm.decaySec, peak);
            CHECK(finite);
            CHECK(peak < 2.f);
            if (p != AmbienceReverb::Shimmer) CHECK(t60 > prm.decaySec * 0.6f && t60 < prm.decaySec * 1.5f);
        }
        // Delay: o eco sai no tempo configurado.
        StereoDelay dl;
        dl.setSampleRate(static_cast<float>(sr));
        dl.setParams({250.f, 0.3f, 1.f});
        std::vector<float> in(sr, 0.f), z(sr, 0.f), oL(sr, 0.f), oR(sr, 0.f);
        in[0] = 1.f;
        dl.process(in.data(), z.data(), oL.data(), oR.data(), sr);
        const int echo = static_cast<int>(std::max_element(oL.begin(), oL.end()) - oL.begin());
        std::printf("  delay 250 ms: primeiro eco em %.1f ms\n", echo * 1000.0 / sr);
        CHECK(std::abs(echo - sr / 4) < 4);
    }

    // ---- Pad de worship (drone por tom) ----
    {
        // Tom pelo nome do arquivo (pacotes de varias marcas).
        const std::pair<const char*, int> names[] = {
            {"Pad - C#.wav", 1}, {"Warm Pad in Bb.mp3", 10}, {"Ambient_Fs.ogg", 6}, {"G#m.wav", 8},
            {"pads/Foundations/Eb Major.wav", 3}, {"Pad 3 - D.mp3", 2}, {"Bass Pad A.wav", 9},
            {"Shimmer Pad Csharp.wav", 1}, {"Ambient Pad.wav", -1}, {"F\xE2\x99\xAF.wav", 6}, {"b.flac", 11}};
        int wrong = 0;
        for (const auto& [n, k] : names) {
            const int got = keyFromFileName(n);
            if (got != k) { std::printf("  tom do arquivo '%s': %d (esperado %d)\n", n, got, k); ++wrong; }
        }
        std::printf("  tom pelo nome do arquivo: %d de %zu certos\n", static_cast<int>(std::size(names)) - wrong, std::size(names));
        CHECK(wrong == 0);

        // Loop sem emenda: um seno de 1 s (numero nao inteiro de ciclos) tocado por 3 s.
        DroneBuffer sine;
        sine.frames = static_cast<uint32_t>(sr);
        sine.sampleRate = static_cast<float>(sr);
        sine.data.resize(2 * sine.frames);
        for (uint32_t i = 0; i < sine.frames; ++i)
            sine.data[2 * i] = sine.data[2 * i + 1] = static_cast<int16_t>(16000 * std::sin(6.2831853 * 220.37 * i / sr));
        DronePack sinePack;
        for (auto& k : sinePack.keys) k = &sine;
        DronePad loopTest;
        loopTest.prepare(static_cast<float>(sr));
        loopTest.setParams({1.f, 0.01f, 0.01f, 1.f, 10.f});
        loopTest.pack = &sinePack;
        loopTest.requestedKey = 0;
        loopTest.playing = true;
        std::vector<float> l(sr * 3, 0.f), r(sr * 3, 0.f);
        loopTest.render(l.data(), r.data(), sr * 3, 1.f);
        float maxStep = 0.f;
        for (int i = sr / 10; i < sr * 3; ++i) maxStep = std::fmax(maxStep, std::fabs(l[i] - l[i - 1]));
        std::printf("  loop do pad: maior salto entre amostras %.4f (o seno varia ate %.4f)\n", maxStep, 0.49f * 6.2831853f * 220.37f / sr);
        CHECK(maxStep < 0.03f);

        // Pacote embutido: fade de entrada, troca de tom sem buraco, seguir o baixo e stop.
        const std::string padsDir = assets + "/../../../../desktop/pads/Orgao Ambiente/";
        DronePack organ;
        const char* keyFiles[12] = {"C", "Cs", "D", "Ds", "E", "F", "Fs", "G", "Gs", "A", "As", "B"};
        int loaded = 0;
        for (int k = 0; k < 12; ++k) {
            std::vector<uint8_t> bytes;
            std::ifstream f(padsDir + keyFiles[k] + ".ogg", std::ios::binary);
            if (!f) continue;
            bytes.assign(std::istreambuf_iterator<char>(f), {});
            organ.owned[k] = std::make_unique<DroneBuffer>();
            if (decodeOggDrone(bytes, *organ.owned[k])) { organ.keys[k] = organ.owned[k].get(); ++loaded; }
        }
        std::printf("  pacote 'Orgao Ambiente': %d de 12 tons\n", loaded);
        CHECK(loaded == 12);
        if (loaded == 12) {
            engine->setBank(nullptr);
            engine->render(buf.data(), 64);
            engine->setPadParams({0.8f, 3.f, 4.f, 1.f, 80.f});
            DronePad& pad = engine->pad();
            pad.pack = &organ;
            pad.requestedKey = 7;  // G
            pad.playing = true;
            auto blockRms = [&]() {
                engine->render(buf.data(), 480);
                double acc = 0;
                for (int i = 0; i < 960; ++i) acc += buf[i] * buf[i];
                return std::sqrt(acc / 960);
            };
            std::vector<double> lv;
            for (int b = 0; b < 6 * sr / 480; ++b) lv.push_back(blockRms());
            const double early = lv[50], late = lv[lv.size() - 1];
            std::printf("  pad G: nivel aos 0,5 s %.4f -> aos 6 s %.4f (fade de entrada), tom soando %d\n", early, late, pad.soundingKey.load());
            CHECK(early < late * 0.5);
            CHECK(pad.soundingKey.load() == 7);
            pad.requestedKey = 2;  // D: crossfade de 3 s
            double minDuring = 1e9;
            for (int b = 0; b < 4 * sr / 480; ++b) minDuring = std::min(minDuring, blockRms());
            std::printf("  troca G -> D: menor nivel durante o crossfade %.4f (antes %.4f), tom soando %d\n", minDuring, late, pad.soundingKey.load());
            CHECK(minDuring > late * 0.4);
            CHECK(pad.soundingKey.load() == 2);
            pad.followBass = true;
            engine->handleMidi(0x90, 40, 80);  // E2 abaixo do ponto de divisao
            engine->handleMidi(0x80, 40, 0);
            std::printf("  seguir o baixo: E2 -> tom pedido %d\n", pad.requestedKey.load());
            CHECK(pad.requestedKey.load() == 4);
            pad.followBass = false;
            pad.playing = false;
            for (int b = 0; b < 6 * sr / 480; ++b) blockRms();
            const double after = blockRms();
            std::printf("  stop: nivel depois do fade %.6f, pad ativo %d\n", after, pad.active());
            CHECK(!pad.active());
            CHECK(after < 1e-3);
            engine->setBank(bank.get());
            engine->render(buf.data(), 64);
        }

        // Demo "worship": piano + pad de orgao seguindo o baixo + Worship Ambient.
        if (!wavOut.empty() && loaded == 12) {
            DronePad& pad = engine->pad();
            engine->setPadParams({0.9f, 3.f, 3.f, 0.85f, 90.f});
            engine->setReverbParams(AmbienceReverb::preset(AmbienceReverb::WorshipAmbient));
            engine->reverbMix = 0.35f;
            engine->padReverb = 0.3f;
            pad.followBass = true;
            pad.requestedKey = 7;
            pad.playing = true;
            struct Ev { double t; uint8_t s, a, b; };
            std::vector<Ev> evs;
            const int chords[4][4] = {{43, 59, 62, 67}, {38, 57, 62, 66}, {40, 59, 64, 67}, {36, 55, 60, 64}};  // G D Em C
            for (int c = 0; c < 4; ++c) {
                const double t = 2.0 + c * 4.0;
                evs.push_back({t - 0.05, 0xB0, 64, 0});
                evs.push_back({t, 0xB0, 64, 127});
                for (int k : chords[c]) { evs.push_back({t, 0x90, (uint8_t)k, 62}); evs.push_back({t + 3.7, 0x80, (uint8_t)k, 0}); }
                const int mel[3] = {chords[c][3] + 12, chords[c][2] + 12, chords[c][1] + 12};
                for (int m = 0; m < 3; ++m) { evs.push_back({t + 1.0 + m * 0.9, 0x90, (uint8_t)mel[m], 50}); evs.push_back({t + 1.8 + m * 0.9, 0x80, (uint8_t)mel[m], 0}); }
            }
            evs.push_back({18.0, 0xB0, 64, 0});
            std::sort(evs.begin(), evs.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
            std::vector<float> out;
            size_t e = 0;
            for (int f = 0; f < sr * 24; f += 96) {
                while (e < evs.size() && evs[e].t * sr <= f) { engine->handleMidi(evs[e].s, evs[e].a, evs[e].b); ++e; }
                if (f == sr * 19) pad.playing = false;
                engine->render(buf.data(), 96);
                out.insert(out.end(), buf.begin(), buf.begin() + 192);
            }
            const std::string path = wavOut.substr(0, wavOut.size() - 4) + "-worship.wav";
            writeWav(path, out, sr);
            std::printf("demo worship gravada em %s\n", path.c_str());
            pad.followBass = false;
            engine->setReverbParams(AmbienceReverb::preset(AmbienceReverb::Hall));
            engine->reverbMix = 0.2f;
            engine->handleMidi(0xB0, 123, 0);
            for (int i = 0; i < 8 * sr / 480; ++i) engine->render(buf.data(), 480);
        }
        engine->pad().pack = nullptr;  // o pacote local sai de escopo
        engine->render(buf.data(), 64);
    }

    // ---- Rhodes (instrumento por zonas com loop) ----
    {
        t0 = std::chrono::steady_clock::now();
        auto rhodes = loadZoneBank("rhodes", 1.4f, reader, &progress, nullptr, &err);
        const double rs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        CHECK(rhodes != nullptr);
        if (!rhodes) { std::printf("erro: %s\n", err.c_str()); return 1; }
        std::printf("rhodes: %zu zonas, %.1f MB, carregado em %.2f s\n", rhodes->zones.size(), rhodes->bytes() / 1e6, rs);
        int looped = 0;
        for (const auto& z : rhodes->zones) looped += z.sample->loopEnd > 0;
        CHECK(looped > 50);

        engine->setBank(rhodes.get());
        engine->render(buf.data(), 64);
        CHECK(engine->bankInUse() == rhodes.get());

        // Nota grave segurada 6 s: o loop precisa sustentar alem do fim do sample.
        float gain = 0.f;
        const Sample* s29 = rhodes->find(29, 60.f, &gain);
        CHECK(s29 && s29->loopEnd > 0);
        engine->handleMidi(0x90, 29, 60);
        float lateRms = 0.f;
        bool finite = true;
        float peak = 0.f;
        for (int b = 0; b < 6 * sr / 480; ++b) {
            engine->render(buf.data(), 480);
            for (int i = 0; i < 960; ++i) { finite &= std::isfinite(buf[i]); peak = std::fmax(peak, std::fabs(buf[i])); }
            if (b == 6 * sr / 480 - 1) {
                for (int i = 0; i < 960; ++i) lateRms += buf[i] * buf[i];
                lateRms = std::sqrt(lateRms / 960);
            }
        }
        const float sampleSec = s29 ? s29->frames / s29->sampleRate : 0.f;
        std::printf("  rhodes F1 segurado 6 s (sample de %.1f s): rms final %.4f, pico %.3f, vozes %d\n",
                    sampleSec, lateRms, peak, engine->activeVoices.load());
        CHECK(finite);
        CHECK(lateRms > 1e-4f);
        CHECK(engine->activeVoices.load() == 1);
        engine->handleMidi(0x80, 29, 0);
        for (int b = 0; b < sr / 480; ++b) engine->render(buf.data(), 480);  // release de 0,3 s
        std::printf("  rhodes apos soltar (1 s): %d vozes\n", engine->activeVoices.load());
        CHECK(engine->activeVoices.load() == 0);

        // Todas as teclas e camadas tem zona.
        int missing = 0;
        for (int k = 21; k <= 108; ++k)
            for (int v : {1, 50, 80, 100, 127}) { float g; missing += rhodes->find(k, static_cast<float>(v), &g) == nullptr; }
        CHECK(missing == 0);

        if (!wavOut.empty()) {
            std::vector<float> out;
            struct Ev { double t; uint8_t s, a, b; };
            std::vector<Ev> evs;
            const int prog[4][4] = {{50, 53, 57, 60}, {55, 59, 62, 65}, {48, 52, 55, 59}, {45, 48, 52, 55}};
            for (int c = 0; c < 4; ++c) {
                for (int k : prog[c]) { evs.push_back({c * 1.6, 0x90, (uint8_t)k, (uint8_t)(60 + c * 15)}); evs.push_back({c * 1.6 + 1.5, 0x80, (uint8_t)k, 0}); }
                evs.push_back({c * 1.6, 0x90, (uint8_t)(prog[c][0] - 24), 90}); evs.push_back({c * 1.6 + 1.5, 0x80, (uint8_t)(prog[c][0] - 24), 0});
            }
            const int mel[] = {72, 74, 76, 79, 81, 79, 76, 74, 72};
            for (int i = 0; i < 9; ++i) { evs.push_back({6.6 + i * 0.22, 0x90, (uint8_t)mel[i], (uint8_t)(40 + i * 10)}); evs.push_back({6.6 + i * 0.22 + 0.2, 0x80, (uint8_t)mel[i], 0}); }
            std::sort(evs.begin(), evs.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
            size_t e = 0;
            for (int f = 0; f < sr * 10; f += 96) {
                while (e < evs.size() && evs[e].t * sr <= f) { engine->handleMidi(evs[e].s, evs[e].a, evs[e].b); ++e; }
                engine->render(buf.data(), 96);
                out.insert(out.end(), buf.begin(), buf.begin() + 192);
            }
            const std::string path = wavOut.substr(0, wavOut.size() - 4) + "-rhodes.wav";
            writeWav(path, out, sr);
            std::printf("demo rhodes gravada em %s\n", path.c_str());
        }
        engine->setBank(nullptr);
        engine->render(buf.data(), 64);
    }

    // ---- Piano completo inteiro em RAM (modo usado na versao PC) ----
    if (!fullCacheDir.empty()) {
        t0 = std::chrono::steady_clock::now();
        auto ram16 = loadSampleBank(16, reader, &progress, nullptr, &err);
        const double rs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        CHECK(ram16 != nullptr);
        if (ram16) {
            int rel = 0;
            for (const Sample* r : ram16->releaseNoise) rel += r != nullptr;
            std::printf("piano completo em RAM: %zu camadas, %.0f MB, %d sons de soltura, carregado em %.1f s\n",
                        ram16->layers.size(), ram16->bytes() / 1e6, rel, rs);
            CHECK(ram16->layers.size() == 16);
            CHECK(rel == 88);
        }
    }

    // ---- Piano completo (16 camadas, streaming de um cache mapeado) ----
    if (!fullCacheDir.empty()) {
        std::atomic<float> prog{0.f};
        t0 = std::chrono::steady_clock::now();
        const bool built = buildFullPianoCache(fullCacheDir, reader, &prog, nullptr, &err);
        const double bs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        CHECK(built);
        if (!built) { std::printf("erro: %s\n", err.c_str()); return 1; }
        CHECK(fullPianoCacheReady(fullCacheDir));
        t0 = std::chrono::steady_clock::now();
        auto full = loadFullPianoBank(fullCacheDir, reader, &prog, nullptr, &err);
        const double ls = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        CHECK(full != nullptr);
        if (!full) { std::printf("erro: %s\n", err.c_str()); return 1; }
        std::printf("piano completo: cache %.0f MB criado em %.1f s; carregado em %.2f s, RAM %.1f MB, %zu camadas\n",
                    full->mappingSize / 1e6, bs, ls, full->bytes() / 1e6, full->layers.size());
        CHECK(full->layers.size() == 16);
        CHECK(full->bytes() < 80u * 1000 * 1000);
        int rel = 0;
        for (const Sample* r : full->releaseNoise) rel += r != nullptr;
        CHECK(rel == 88);

        engine->setBank(full.get());
        engine->render(buf.data(), 64);
        Prefetcher prefetcher(*engine);
        prefetcher.start(static_cast<float>(sr));

        // Grave segurado com pedal por 14 s: a cauda longa vem do streaming.
        engine->handleMidi(0xB0, 64, 127);
        engine->handleMidi(0x90, 36, 100);
        engine->handleMidi(0x80, 36, 0);
        float rmsAt12 = 0.f;
        bool finite = true;
        for (int b = 0; b < 14 * sr / 480; ++b) {
            engine->render(buf.data(), 480);
            for (int i = 0; i < 960; ++i) finite &= std::isfinite(buf[i]);
            if (b == 12 * sr / 480) {
                for (int i = 0; i < 960; ++i) rmsAt12 += buf[i] * buf[i];
                rmsAt12 = std::sqrt(rmsAt12 / 960);
            }
        }
        std::printf("  C2 com pedal: rms aos 12 s %.5f (o piano em RAM corta em 10 s), paginas pre-carregadas %llu\n",
                    rmsAt12, static_cast<unsigned long long>(prefetcher.pagesTouched()));
        CHECK(finite);
        CHECK(rmsAt12 > 1e-5f);
        CHECK(prefetcher.pagesTouched() > 0);
        engine->handleMidi(0xB0, 64, 0);
        for (int b = 0; b < sr / 480; ++b) engine->render(buf.data(), 480);

        // Soltar a tecla sem pedal dispara o som do abafador.
        engine->handleMidi(0xB0, 123, 0);
        for (int b = 0; b < 4 * sr / 480; ++b) engine->render(buf.data(), 480);
        engine->handleMidi(0x90, 60, 90);
        engine->render(buf.data(), 480);
        engine->handleMidi(0x80, 60, 0);
        engine->render(buf.data(), 64);
        std::printf("  vozes logo apos soltar C4 (nota + soltura): %d\n", engine->activeVoices.load());
        CHECK(engine->activeVoices.load() == 2);

        if (!wavOut.empty()) {
            std::vector<float> out;
            struct Ev { double t; uint8_t s, a, b; };
            std::vector<Ev> evs;
            for (int i = 0; i < 16; ++i) { evs.push_back({i * 0.3, 0x90, 60, (uint8_t)(8 * i + 7)}); evs.push_back({i * 0.3 + 0.25, 0x80, 60, 0}); }
            evs.push_back({5.0, 0xB0, 64, 127});
            for (int k : {28, 40, 47, 52, 56, 59, 64}) evs.push_back({5.1 + (k - 28) * 0.01, 0x90, (uint8_t)k, 95});
            for (int k : {28, 40, 47, 52, 56, 59, 64}) evs.push_back({5.8, 0x80, (uint8_t)k, 0});
            evs.push_back({17.0, 0xB0, 64, 0});
            std::sort(evs.begin(), evs.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
            size_t e = 0;
            for (int f = 0; f < sr * 18; f += 96) {
                while (e < evs.size() && evs[e].t * sr <= f) { engine->handleMidi(evs[e].s, evs[e].a, evs[e].b); ++e; }
                engine->render(buf.data(), 96);
                out.insert(out.end(), buf.begin(), buf.begin() + 192);
            }
            const std::string path = wavOut.substr(0, wavOut.size() - 4) + "-completo.wav";
            writeWav(path, out, sr);
            std::printf("demo piano completo gravada em %s\n", path.c_str());
        }
        engine->setBank(nullptr);
        engine->render(buf.data(), 64);
        prefetcher.stop();
        deleteFullPianoCache(fullCacheDir);
    }

    std::printf(failures ? "\n%d FALHA(S)\n" : "\nTODOS OS TESTES PASSARAM\n", failures);
    return failures ? 1 : 0;
}
