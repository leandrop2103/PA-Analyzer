#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace pa::dsp {

enum class GeneratorWaveform {
    PinkNoise,    ///< Stochastic -3 dB/octave Pink Noise (Paul Kellet + 15 Hz HPF)
    PeriodicPink, ///< FFT-synchronized Periodic Pink Noise (P-Noise, zero leakage)
    Sine,         ///< Pure tone (adjustable 20 Hz .. 20 kHz)
    LogSweep      ///< Continuous logarithmic sweep (20 Hz -> 20 kHz)
};

[[nodiscard]] std::string_view generatorWaveformName(GeneratorWaveform wf) noexcept;

/// Internal PA Signal Generator (Pink Noise, Periodic P-Noise, Sine, Log Sweep).
/// Maintains 100% backward compatibility with PinkNoiseGenerator while adding
/// Smaart-style Periodic Pink Noise, pure Sine, and Log Sweep waveforms.
/// Includes safe initial gain (-24 dBFS), 50 ms fade-in/out, 15 ms gain smoother,
/// 15 Hz DC/sub-sonic protection filter, and -0.5 dBFS peak limiter.
class PinkNoiseGenerator {
public:
    static constexpr float kDefaultGainDb = -24.0f; ///< Safe initial PA level
    static constexpr float kMinGainDb = -60.0f;
    static constexpr float kMaxGainDb = -0.5f;

    PinkNoiseGenerator() = default;

    void prepare(double sampleRate,
                 std::uint64_t seed = 0x5EED1234ABCD9876ULL,
                 std::size_t periodicFftSize = 4096);

    /// Rebuilds the FFT-synchronized Periodic Pink Noise table (call outside RT loop if FFT size changes).
    void buildPeriodicPinkTable(std::size_t periodSamples, std::uint64_t seed = 0xA5A5F0F012345678ULL);

    void setWaveform(GeneratorWaveform wf) noexcept { waveform_.store(wf, std::memory_order_relaxed); }
    [[nodiscard]] GeneratorWaveform waveform() const noexcept { return waveform_.load(std::memory_order_relaxed); }

    void setSineFrequencyHz(float hz) noexcept;
    [[nodiscard]] float sineFrequencyHz() const noexcept { return targetSineHz_.load(std::memory_order_relaxed); }

    /// Requests fade-in (true) or fade-out (false). Thread-safe.
    void setEnabled(bool enabled) noexcept;
    [[nodiscard]] bool isEnabled() const noexcept { return enabled_.load(std::memory_order_relaxed); }

    /// True while audio is still ramping down or active.
    [[nodiscard]] bool isOutputActive() const noexcept { return fadeLevel_ > 1e-6f || enabled_.load(std::memory_order_relaxed); }

    /// Sets output gain in dBFS (clamped to [kMinGainDb, kMaxGainDb]). Thread-safe.
    void setGainDb(float gainDb) noexcept;
    [[nodiscard]] float gainDb() const noexcept { return targetGainDb_.load(std::memory_order_relaxed); }

    /// Returns true if the safety limiter engaged during the last block.
    [[nodiscard]] bool limiterEngaged() const noexcept { return limiterEngaged_.load(std::memory_order_relaxed); }

    /// Generates `numFrames` mono samples into `out`. Real-time safe (no locks, no allocs).
    void generateMono(float* out, std::size_t numFrames) noexcept;

    /// Generates `numFrames` interleaved stereo/multi-channel samples into `out`.
    void generateInterleaved(float* out, std::size_t numFrames, std::uint32_t channels) noexcept;

    /// Generates a single sample.
    [[nodiscard]] float nextSample() noexcept;

private:
    [[nodiscard]] float nextStochasticPink() noexcept;

    double sampleRate_{48000.0};
    std::uint64_t rngState_{0x5EED1234ABCD9876ULL};

    // Waveform mode & oscillator states
    std::atomic<GeneratorWaveform> waveform_{GeneratorWaveform::PinkNoise};
    std::atomic<float> targetSineHz_{1000.0f};
    double currentSineHz_{1000.0};
    double sinePhase_{0.0};

    // Log sweep state (20 Hz -> 20 kHz over 4.0 seconds)
    double sweepTimeSec_{0.0};
    double sweepPhase_{0.0};

    // Precomputed Periodic Pink Noise (P-Noise) table
    std::vector<float> periodicTable_;
    std::size_t periodicIdx_{0};

    // Paul Kellet refined pink filter state
    float b0_{0.0f}, b1_{0.0f}, b2_{0.0f}, b3_{0.0f}, b4_{0.0f}, b5_{0.0f}, b6_{0.0f};

    // 2nd-order Butterworth High-Pass (15 Hz) state (Direct Form II Transposed)
    float hpB0_{1.0f}, hpB1_{0.0f}, hpB2_{0.0f};
    float hpA1_{0.0f}, hpA2_{0.0f};
    float hpZ1_{0.0f}, hpZ2_{0.0f};

    // Gain & envelope smoothing
    std::atomic<bool> enabled_{false};
    std::atomic<float> targetGainDb_{kDefaultGainDb};
    std::atomic<bool> limiterEngaged_{false};

    float currentGainLin_{0.0630957f};
    float gainSmoothCoeff_{0.0014f};
    float fadeLevel_{0.0f};
    float fadeStep_{0.0004167f};
};

using SignalGenerator = PinkNoiseGenerator;

} // namespace pa::dsp
