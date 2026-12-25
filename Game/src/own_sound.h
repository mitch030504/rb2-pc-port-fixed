// Sounds of mods for the extras, beside the game's own: 48,000 pairs of samples a second.
#pragma once
#include <rex/apu/audio_system.h>
#include <rex/logging/log_category.h>

#include <array>
#include <optional>

class OwnSound {
public:
    // next() gives the samples for left and right. Called in every tick it keeps the queue full, which holds about 40 ms.
    void feed(auto&& next) {
        auto* const audio = failed_ ? nullptr : REX_AUDIO();
        if (!audio) return;
        if (!stream_) {
            auto opened = audio->OpenStream([] {});
            failed_ = !opened;
            if (failed_) {
                REXLOG_WARN("the sound of an extra has no place in the sound system");
                return;
            }
            stream_ = *opened;
        }
        constexpr size_t kSamples = rex::apu::kAudioChannelSamples;
        for (;; waits_ = false) {
            for (size_t i = 0; !waits_ && i < kSamples; ++i) {  // the channels one after another, left and right first
                const std::array<float, 2> sample = next();
                frame_[i] = sample[0], frame_[kSamples + i] = sample[1];
            }
            waits_ = true;
            if (!audio->Submit(*stream_, frame_)) return;  // the queue is full
        }
    }

private:
    std::optional<rex::apu::AudioStreamID> stream_;
    std::array<float, rex::apu::kAudioFrameSamples> frame_{};
    bool failed_ = false, waits_ = false;  // waits_: the frame has not been taken yet
};
