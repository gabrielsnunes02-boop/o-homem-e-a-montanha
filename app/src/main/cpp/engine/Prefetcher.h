#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>

#include "PianoEngine.h"

// Mantem na memoria (page cache) o trecho que cada voz vai tocar no proximo
// segundo, lendo o arquivo mapeado numa thread comum. Assim a thread de audio
// so le paginas que ja estao carregadas e nunca espera pelo armazenamento.
class Prefetcher {
public:
    explicit Prefetcher(const PianoEngine& engine) : engine_(engine) {}
    ~Prefetcher() { stop(); }

    void start(float sampleRate) {
        stop();
        aheadFrames_ = static_cast<uint32_t>(sampleRate * 1.0f);
        running_ = true;
        thread_ = std::thread([this] { loop(); });
    }

    void stop() {
        running_ = false;
        if (thread_.joinable()) thread_.join();
    }

    uint64_t pagesTouched() const { return touched_.load(std::memory_order_relaxed); }

private:
    void loop() {
        constexpr size_t kPage = 4096;
        volatile uint8_t sink = 0;
        while (running_) {
            for (int i = 0; i < PianoEngine::kPoolVoices; ++i) {
                uint32_t frame = 0;
                const Sample* s = engine_.streamState(i, &frame);
                if (!s || frame >= s->frames) continue;
                const uint32_t end = std::min<uint32_t>(s->frames, frame + aheadFrames_);
                const auto* begin = reinterpret_cast<const uint8_t*>(s->data + 2ull * frame);
                const auto* stopAt = reinterpret_cast<const uint8_t*>(s->data + 2ull * end);
                for (const uint8_t* p = begin; p < stopAt; p += kPage) sink = sink + *p;
                touched_.fetch_add(static_cast<uint64_t>((stopAt - begin) / kPage + 1), std::memory_order_relaxed);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        (void)sink;
    }

    const PianoEngine& engine_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<uint64_t> touched_{0};
    uint32_t aheadFrames_ = 48000;
};
