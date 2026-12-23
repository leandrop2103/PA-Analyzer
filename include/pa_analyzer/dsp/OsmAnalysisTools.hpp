#pragma once

#include <complex>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace pa::dsp {

// ============================================================================
// 1. Virtual EQ / Crossover Filter Modeling (applied offline on traces)
// ============================================================================

enum class VirtualFilterType : int {
    Off = 0,
    Peaking = 1,
    HighPass12 = 2,   ///< 12 dB/oct Butterworth HPF
    HighPass24LR = 3, ///< 24 dB/oct Linkwitz-Riley HPF (2 cascaded Butterworth)
    LowPass12 = 4,    ///< 12 dB/oct Butterworth LPF
    LowPass24LR = 5,  ///< 24 dB/oct Linkwitz-Riley LPF (2 cascaded Butterworth)
    LowShelf = 6,
    HighShelf = 7
};

struct VirtualFilterSpec {
    VirtualFilterType type{VirtualFilterType::Off};
    float freqHz{1000.0f};
    float gainDb{0.0f}; ///< Used by Peaking, LowShelf, HighShelf
    float q{1.0f};      ///< Used by Peaking / Shelf (typical: 0.707 .. 8.0)
};

/// Evaluates the exact complex frequency response H(f) of a virtual filter stage
/// at frequency `freqHz` (analog-prototype or bilinear transform @ `sampleRate`).
[[nodiscard]] std::complex<double> evaluateVirtualFilterResponse(const VirtualFilterSpec& spec,
                                                                 double freqHz,
                                                                 double sampleRate = 48000.0) noexcept;

/// Evaluates the cascaded complex response of multiple virtual filter stages.
[[nodiscard]] std::complex<double> evaluateFilterChainResponse(const std::vector<VirtualFilterSpec>& chain,
                                                               double freqHz,
                                                               double sampleRate = 48000.0) noexcept;

// ============================================================================
// 2. Offline Vector Math on Measurement Traces (Virtual Delay / Gain / Polarity / A±B)
// ============================================================================

struct VirtualTraceTransform {
    float delayMs{0.0f};     ///< Virtual delay added offline (ms)
    float gainDb{0.0f};      ///< Virtual gain offset (dB)
    bool invertPolarity{false}; ///< 180-degree polarity inversion
    std::vector<VirtualFilterSpec> eqChain;
};

struct TraceSpectrumData {
    double binWidthHz{11.71875};
    std::vector<float> magnitudeDb;
    std::vector<float> phaseDeg;   ///< Wrapped [-180, +180] deg
    std::vector<float> coherence;  ///< [0, 1]
};

/// Applies virtual delay, gain, polarity inversion, and cascaded EQ/crossover filters
/// to a single trace in the complex frequency domain (preserving exact phase rotation).
[[nodiscard]] TraceSpectrumData applyVirtualTransform(const TraceSpectrumData& input,
                                                      const VirtualTraceTransform& transform,
                                                      double sampleRate = 48000.0);

/// Computes true complex vector sum (A + B) or subtraction (A - B) of two traces,
/// each with its own independent virtual delay, gain, polarity, and EQ chain.
[[nodiscard]] TraceSpectrumData computeVectorSumOrDiff(const TraceSpectrumData& traceA,
                                                       const VirtualTraceTransform& txA,
                                                       const TraceSpectrumData& traceB,
                                                       const VirtualTraceTransform& txB,
                                                       bool subtract = false,
                                                       double sampleRate = 48000.0);

// ============================================================================
// 3. Group Delay (ms), Energy Time Curve (ETC dB) & WAV Impulse Response Export
// ============================================================================

/// Computes Group Delay in milliseconds: tau_g(f) = -(1 / 2pi) * d(unwrapped_phase)/df * 1000.
/// Applies light neighbor smoothing to suppress noise spikes while preserving crossover steps.
[[nodiscard]] std::vector<float> computeGroupDelayMs(const float* wrappedPhaseDeg,
                                                     std::size_t numBins,
                                                     double binWidthHz,
                                                     int smoothRadiusBins = 2);

/// Converts a linear normalized Impulse Response into Energy Time Curve (ETC) in dB
/// relative to its peak (`0.0 dB` at main arrival), clamped to `floorDb`.
[[nodiscard]] std::vector<float> computeEtcDb(const float* irLinear,
                                              std::size_t length,
                                              float floorDb = -80.0f);

/// Writes a normalized linear Impulse Response array to a standard 16-bit PCM mono `.wav` file.
[[nodiscard]] bool exportIrWav(const std::string& filePath,
                               const float* irSamples,
                               std::size_t numSamples,
                               std::uint32_t sampleRate = 48000);

} // namespace pa::dsp
