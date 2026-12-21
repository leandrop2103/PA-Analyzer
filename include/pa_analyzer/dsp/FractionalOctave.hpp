#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace pa::dsp {

enum class RtaMode {
    RawFft,       ///< Narrowband FFT curve
    Octave1_1,    ///< 1/1 Octave RTA bars (10 ISO bands: 31.5 Hz .. 16 kHz)
    Octave1_3,    ///< 1/3 Octave RTA bars (31 ISO bands: 20 Hz .. 20 kHz)
    Smooth1_6,    ///< 1/6 Octave smoothed curve
    Smooth1_12,   ///< 1/12 Octave smoothed curve
    Smooth1_24,   ///< 1/24 Octave smoothed curve
    Smooth1_48    ///< 1/48 Octave smoothed curve
};

struct OctaveBand {
    double nominalFreqHz{1000.0};
    double exactCenterHz{1000.0};
    double lowEdgeHz{707.1};
    double highEdgeHz{1414.2};
    float levelDb{-140.0f};
    float peakDb{-140.0f};
};

[[nodiscard]] std::string_view rtaModeName(RtaMode mode) noexcept;
[[nodiscard]] bool isBarRtaMode(RtaMode mode) noexcept;
[[nodiscard]] int smoothingFractionDenominator(RtaMode mode) noexcept;

/// Builds standard ISO 266 / IEC 61260 1/1-octave (10 bands) or 1/3-octave (31 bands) definitions.
[[nodiscard]] std::vector<OctaveBand> buildIsoOctaveBands(int bandsPerOctave);

/// Integrates narrowband linear power bins into fractional-octave RTA bands.
/// Divides integrated bin power by `enbwBins` so:
///   - A pure full-scale sine inside a band reads 0.0 dBFS.
///   - Pink Noise (-3 dB/octave PSD) reads flat (constant dB across all bands).
void computeOctaveBandsFromDb(const float* narrowbandDb,
                              const float* peakHoldDb,
                              std::size_t numBins,
                              double binWidthHz,
                              double enbwBins,
                              std::vector<OctaveBand>& bands,
                              float floorDb = -140.0f) noexcept;

/// Applies fast O(N) fractional-octave power-domain smoothing (1/N octave)
/// to a dB magnitude array using a cumulative power prefix sum.
void smoothSpectrumFractionalOctave(const float* inDb,
                                    float* outDb,
                                    std::size_t numBins,
                                    int fractionDenominator,
                                    float floorDb = -140.0f);

} // namespace pa::dsp
