#pragma once

// Toca notas agendadas e o metronomo dentro da thread de audio.

#include <algorithm>
#include <cmath>
#include <mutex>
#include <vector>

#include "Backend.h"

class Player {
public:
    void play(std::vector<Cue> cues, std::vector<Click> clicks) {
        sort(cues);
        std::lock_guard<std::mutex> lock(mutex_);
        cues_ = std::move(cues);
        clicks_ = std::move(clicks);
        nextCue_ = nextClick_ = 0;
        release_ = true;
    }
    void stop() { play({}, {}); }
    // Acrescenta eventos sem cortar o que esta soando nem o que ainda falta tocar.
    void add(const std::vector<Cue>& cues, const std::vector<Click>& clicks) {
        std::lock_guard<std::mutex> lock(mutex_);
        cues_.erase(cues_.begin(), cues_.begin() + static_cast<long>(nextCue_));
        clicks_.erase(clicks_.begin(), clicks_.begin() + static_cast<long>(nextClick_));
        cues_.insert(cues_.end(), cues.begin(), cues.end());
        clicks_.insert(clicks_.end(), clicks.begin(), clicks.end());
        sort(cues_);
        nextCue_ = nextClick_ = 0;
    }

    // Thread de audio, antes de renderizar o bloco que comeca em 'start'.
    template <typename Engine>
    void before(Engine& engine, double start, double seconds) {
        std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
        if (!lock.owns_lock()) return;
        if (release_) {
            for (int k = 0; k < 128; ++k) if (on_[k]) { engine.handleMidi(0x80, k, 0); on_[k] = false; }
            release_ = false;
        }
        for (; nextCue_ < cues_.size() && cues_[nextCue_].time < start + seconds; ++nextCue_) {
            const Cue& c = cues_[nextCue_];
            engine.handleMidi(c.status, c.d1, c.d2);
            if ((c.status & 0xF0) == 0x90) on_[c.d1] = true;
            if ((c.status & 0xF0) == 0x80) on_[c.d1] = false;
        }
        for (; nextClick_ < clicks_.size() && clicks_[nextClick_].time < start + seconds; ++nextClick_) {
            clickDelay_ = std::max(0.0, clicks_[nextClick_].time - start);
            clickAge_ = 0;
            accent_ = clicks_[nextClick_].accent;
        }
    }
    // Depois de renderizar: soma o clique (estereo intercalado).
    void after(float* out, int frames, float rate) {
        if (clickAge_ < 0) return;
        for (int i = 0; i < frames; ++i) {
            if (clickDelay_ > 0) { clickDelay_ -= 1.0 / rate; continue; }
            const float env = std::exp(-clickAge_ * 90.f);
            const float v = 0.22f * env * std::sin(6.2831853f * (accent_ ? 1760.f : 1175.f) * clickAge_);
            out[2 * i] += v;
            out[2 * i + 1] += v;
            clickAge_ += 1.f / rate;
            if (env < 1e-3f) { clickAge_ = -1; return; }
        }
    }

private:
    static void sort(std::vector<Cue>& cues) {
        std::sort(cues.begin(), cues.end(), [](const Cue& a, const Cue& b) {
            return a.time != b.time ? a.time < b.time : a.status < b.status;  // note-off antes de note-on
        });
    }
    std::mutex mutex_;
    std::vector<Cue> cues_;
    std::vector<Click> clicks_;
    size_t nextCue_ = 0, nextClick_ = 0;
    bool release_ = false, accent_ = false, on_[128] = {};
    double clickDelay_ = 0;
    float clickAge_ = -1;
};
