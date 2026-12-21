#pragma once

#include "pa_analyzer/dsp/IFFTEngine.hpp"
#include "pa_analyzer/dsp/PeakHold.hpp"
#include "pa_analyzer/dsp/WindowFunctions.hpp"
#include "pa_analyzer/dsp/filters/WeightingCurves.hpp"

#include <array>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace pa::dsp {

constexpr std::size_t kMaxFftSize = 16384;
constexpr std::size_t kMaxSpectrumBins = kMaxFftSize / 2 + 1;
constexpr float kSpectrumFloorDb = -140.0f;

/// Pre-allocated snapshot transferred lock-free to the UI via TripleBuffer.
struct SpectrumFrame {
    std::size_t numBins{0};
    std::size_t fftSize{4096};
    double sampleRate{48000.0};
    double binWidthHz{48000.0 / 4096.0};
    double enbwBins{1.5};
    float visualGainDb{0.0f};
    float dominantFreqHz{0.0f};
    float dominantLevelDb{kSpectrumFloorDb};
    std::uint64_t sequence{0};

    std::array<float, kMaxSpectrumBins> currentDb{};
    std::array<float, kMaxSpectrumBins> peakHoldDb{};
};

/// Real-time STFT Spectrum Analyzer with sliding window, coherent-gain-compensated
/// single-sided dBFS calibration, power-domain exponential averaging (EMA),
/// optional IEC weighting hook (default Z/Flat), and parabolic dominant peak estimation.
class FFTAnalyzer {
public:
    explicit FFTAnalyzer(std::unique_ptr<IFFTEngine> engine = nullptr);

    void prepare(std::size_t fftSize, double sampleRate, WindowType windowType = WindowType::Hann);

    [[nodiscard]] std::size_t fftSize() const noexcept { return fftSize_; }
    [[nodiscard]] std::size_t numBins() const noexcept { return numBins_; }
    [[nodiscard]] double sampleRate() const noexcept { return sampleRate_; }
    [[nodiscard]] double binWidthHz() const noexcept { return binWidthHz_; }
    [[nodiscard]] WindowType windowType() const noexcept { return window_.type; }

    /// Sets exponential averaging time constant in milliseconds (0 = no averaging).
    void setAveragingTimeMs(float ms) noexcept;
    [[nodiscard]] float averagingTimeMs() const noexcept { return avgTimeMs_; }

    /// Enables cumulative infinite linear-power averaging (Smaart Infinite RTA preset).
    void setInfiniteAveraging(bool infinite) noexcept {
        if (infiniteAvg_ != infinite) {
            infiniteAvg_ = infinite;
            infiniteCount_ = 0;
        }
    }
    [[nodiscard]] bool infiniteAveraging() const noexcept { return infiniteAvg_; }

    /// Sets display-only gain offset in dB (does not affect raw audio or clipping).
    void setVisualGainDb(float db) noexcept { visualGainDb_ = db; }
    [[nodiscard]] float visualGainDb() const noexcept { return visualGainDb_; }

    /// Sets acoustic weighting curve (default Z = Flat).
    void setWeighting(filters::WeightingCurve curve);

    /// Peak hold configuration.
    PeakHold& peakHold() noexcept { return peakHold_; }
    const PeakHold& peakHold() const noexcept { return peakHold_; }

    /// Resets sliding history, linear power averager, and peak hold.
    void resetState() noexcept;

    /// Appends new mono audio samples into the internal sliding window buffer.
    void pushSamples(const float* samples, std::size_t count) noexcept;

    /// Computes spectrum from the latest `fftSize` samples in the sliding window,
    /// updates peak hold, and populates `outFrame`. Real-time safe (zero allocs).
    void analyze(SpectrumFrame& outFrame, float deltaSec) noexcept;

    /// Convenience helper for unit tests: analyzes a contiguous block directly.
    void analyzeBlock(const float* block, std::size_t count, SpectrumFrame& outFrame, float deltaSec = 0.016f) noexcept;

    /// Returns the center frequency (Hz) of FFT bin `k`.
    [[nodiscard]] double binFrequencyHz(std::size_t k) const noexcept {
        return static_cast<double>(k) * binWidthHz_;
    }

private:
    void rebuildWeightingOffsets();

    std::unique_ptr<IFFTEngine> engine_;
    std::size_t fftSize_{4096};
    std::size_t numBins_{2049};
    double sampleRate_{48000.0};
    double binWidthHz_{48000.0 / 4096.0};
    double windowSum_{1.0};

    WindowData window_;
    filters::WeightingCurve weighting_{filters::WeightingCurve::Z};
    float avgTimeMs_{80.0f};
    bool infiniteAvg_{false};
    std::uint64_t infiniteCount_{0};
    float visualGainDb_{0.0f};
    std::uint64_t sequence_{0};

    // Pre-allocated internal DSP buffers
    std::vector<float> slidingHistory_;
    std::size_t historyWritePos_{0};
    std::vector<float> windowedInput_;
    std::vector<std::complex<float>> fftOutput_;
    std::vector<double> avgPower_;
    std::vector<float> currentDb_;
    std::vector<float> weightingOffsetsDb_;

    PeakHold peakHold_;
};

} // namespace pa::dsp
