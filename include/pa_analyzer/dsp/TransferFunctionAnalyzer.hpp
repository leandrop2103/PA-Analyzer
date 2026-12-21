#pragma once

#include "pa_analyzer/dsp/FFTAnalyzer.hpp"
#include "pa_analyzer/dsp/IFFTEngine.hpp"
#include "pa_analyzer/dsp/WindowFunctions.hpp"

#include <algorithm>
#include <array>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace pa::dsp {

constexpr std::size_t kLiveIrPreviewSize = 512;

struct DelayEstimate {
    bool valid{false};
    float totalDelayMs{0.0f};      ///< Total acoustic/system delay (compensated + residual)
    float residualDelayMs{0.0f};   ///< Residual uncompensated delay relative to current reference offset
    float distanceMeters{0.0f};    ///< Equivalent acoustic propagation distance at 20°C (343.2 m/s)
    float confidence{0.0f};        ///< Peak-to-RMS ratio (crest factor of GCC-PHAT peak)
    bool polarityInverted{false};  ///< True if impulse response dominant peak is negative (-180 deg)
};

struct TransferFunctionFrame {
    bool active{false};
    std::size_t numBins{0};
    std::size_t fftSize{4096};
    double sampleRate{48000.0};
    double binWidthHz{48000.0 / 4096.0};

    float compensatedDelayMs{0.0f};
    DelayEstimate delayEstimate{};
    std::uint64_t averagedFrames{0};

    std::array<float, kMaxSpectrumBins> magnitudeDb{};  ///< 20*log10(|H1(f)|), centered at 0 dB
    std::array<float, kMaxSpectrumBins> phaseDeg{};     ///< Wrapped phase [-180, +180] degrees
    std::array<float, kMaxSpectrumBins> coherence{};    ///< Magnitude-squared coherence [0.0, 1.0]
    std::array<float, kLiveIrPreviewSize> liveIr{};     ///< Normalized Live IR centered around arrival
};

/// Smaart-style Dual-Channel Transfer Function Analyzer:
///   - Computes H1(f) = G_xy(f) / G_xx(f) (Magnitude dB & Phase deg)
///   - Computes Magnitude-Squared Coherence gamma^2(f) = |G_xy|^2 / (G_xx * G_yy)
///   - Provides programmable sub-sample/integer Reference Delay compensation up to 500 ms
///   - Includes GCC-PHAT + Live IR automatic Delay Finder (ms, meters, polarity)
class TransferFunctionAnalyzer {
public:
    static constexpr float kSpeedOfSoundMetersPerSec = 343.2f; ///< 20 °C dry air
    static constexpr float kMaxDelayMs = 500.0f;

    explicit TransferFunctionAnalyzer(std::unique_ptr<IFFTEngine> engine = nullptr);

    void prepare(std::size_t fftSize, double sampleRate, WindowType windowType = WindowType::Hann);

    void setAveragingTimeMs(float ms) noexcept { avgTimeMs_ = std::clamp(ms, 50.0f, 10000.0f); }
    [[nodiscard]] float averagingTimeMs() const noexcept { return avgTimeMs_; }

    void setInfiniteAveraging(bool infinite) noexcept { infiniteAvg_ = infinite; }
    [[nodiscard]] bool infiniteAveraging() const noexcept { return infiniteAvg_; }

    /// Sets reference delay compensation in milliseconds (aligns phase trace).
    void setReferenceDelayMs(float delayMs) noexcept;
    [[nodiscard]] float referenceDelayMs() const noexcept { return refDelayMs_; }

    /// Resets cross-spectral accumulators (e.g. after changing delay or starting new measurement).
    void resetAccumulators() noexcept;

    /// Resets both sample histories and accumulators.
    void resetAll() noexcept;

    /// Pushes synchronized measurement (`meas`, mic) and reference (`ref`, console/loopback) samples.
    void pushStereoSamples(const float* meas, const float* ref, std::size_t count) noexcept;

    /// Computes updated H1 magnitude, phase, coherence, Live IR, and GCC-PHAT delay estimate.
    void analyze(TransferFunctionFrame& outFrame, float deltaSec, int smoothingDenom = 0) noexcept;

    /// Measures current propagation delay via GCC-PHAT and automatically applies it
    /// to the reference delay line, resetting phase accumulators cleanly.
    /// Returns the newly locked delay estimate.
    DelayEstimate findAndApplyAutoDelay() noexcept;

private:
    DelayEstimate computeDelayAndLiveIr(std::array<float, kLiveIrPreviewSize>& outIr) noexcept;

    std::unique_ptr<IFFTEngine> engine_;
    std::size_t fftSize_{4096};
    std::size_t numBins_{2049};
    double sampleRate_{48000.0};
    double binWidthHz_{48000.0 / 4096.0};

    WindowData window_;
    float avgTimeMs_{500.0f};
    bool infiniteAvg_{false};
    float refDelayMs_{0.0f};
    std::int32_t refDelaySamples_{0};

    // Circular history buffers (power of 2 >= kMaxFftSize + maxDelaySamples)
    std::size_t historyCap_{131072};
    std::size_t historyMask_{131071};
    std::size_t writePos_{0};
    std::vector<float> measHistory_;
    std::vector<float> refHistory_;

    // Pre-allocated FFT & Cross-Spectral buffers
    std::vector<float> measWin_;
    std::vector<float> refWin_;
    std::vector<std::complex<float>> fftMeas_;
    std::vector<std::complex<float>> fftRef_;

    std::vector<std::complex<double>> gxy_; ///< Cross-spectrum E[Y * conj(X)]
    std::vector<double> gxx_;               ///< Reference auto-spectrum E[|X|^2]
    std::vector<double> gyy_;               ///< Measurement auto-spectrum E[|Y|^2]
    std::uint64_t averagedFrames_{0};

    // Scratch buffers for smoothing, GCC-PHAT, and Live IR (zero runtime alloc)
    std::vector<float> rawMagDb_;
    std::vector<std::complex<float>> phatSpec_;
    std::vector<std::complex<float>> hSpec_;
    std::vector<float> gccTime_;
    std::vector<float> irTime_;
    DelayEstimate lastEstimate_{};
};

} // namespace pa::dsp
