#pragma once

#include "pa_analyzer/audio/AudioTypes.hpp"
#include "pa_analyzer/core/LockFreeRingBuffer.hpp"
#include "pa_analyzer/dsp/PinkNoiseGenerator.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

namespace pa::audio {

using RenderStatusCallback = std::function<void(bool active, const std::string& message)>;

/// Independent WASAPI Render engine for internal Signal Generator playback
/// (Pink Noise, Periodic P-Noise, Sine, Log Sweep).
/// Runs on its own MMCSS "Pro Audio" thread and optionally taps generated samples
/// into a lock-free ring buffer for 1-mic internal Transfer Function testing.
class AudioOutput {
public:
    AudioOutput() = default;
    ~AudioOutput();

    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    void setLoopbackTapBuffer(core::LockFreeRingBuffer<float>* tap) noexcept { loopbackTap_ = tap; }

    bool startPinkNoise(const std::string& deviceId,
                        float initialGainDb = dsp::PinkNoiseGenerator::kDefaultGainDb,
                        std::size_t periodicFftSize = 4096);
    void stopPinkNoise();

    void setWaveform(dsp::GeneratorWaveform wf) noexcept { generator_.setWaveform(wf); }
    [[nodiscard]] dsp::GeneratorWaveform waveform() const noexcept { return generator_.waveform(); }

    void setSineFrequencyHz(float hz) noexcept { generator_.setSineFrequencyHz(hz); }
    [[nodiscard]] float sineFrequencyHz() const noexcept { return generator_.sineFrequencyHz(); }

    void setGainDb(float gainDb) noexcept { generator_.setGainDb(gainDb); }
    [[nodiscard]] float gainDb() const noexcept { return generator_.gainDb(); }

    [[nodiscard]] bool isActive() const noexcept { return running_.load(std::memory_order_acquire); }
    [[nodiscard]] bool limiterEngaged() const noexcept { return generator_.limiterEngaged(); }

    void setStatusCallback(RenderStatusCallback cb) { statusCallback_ = std::move(cb); }

private:
    void renderThreadMain(std::string deviceId, std::size_t periodicFftSize);
    void reportStatus(bool active, const std::string& msg);

    dsp::PinkNoiseGenerator generator_;
    core::LockFreeRingBuffer<float>* loopbackTap_{nullptr};
    RenderStatusCallback statusCallback_;

    std::thread worker_;
    std::atomic<bool> stopRequested_{false};
    std::atomic<bool> running_{false};
};

} // namespace pa::audio
