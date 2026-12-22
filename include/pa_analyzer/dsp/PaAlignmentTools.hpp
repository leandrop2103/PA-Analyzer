#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace pa::dsp {

// ============================================================================
// 1. Speed of Sound, Delay Tower, Sub/Top Offset & Cardioid Sub Calculators
// ============================================================================

enum class DelayTargetChannel {
    None,
    Subwoofer,   ///< Sub is physically in front of Main PA -> delay Subwoofer (Q32)
    MainPaTop    ///< Sub is physically behind Main PA -> delay Main PA / Top (Q19)
};

struct DelayCalculation {
    float distanceMeters{0.0f};
    float temperatureCelsius{20.0f};
    float speedOfSoundMps{343.2f};
    float exactDelayMs{0.0f};       ///< Exact physical propagation time (d / c * 1000)
    float practicalRule3Ms{0.0f};   ///< Aguinaldo Ramos practical field rule: 3.0 ms per meter (Q22, Q32)
};

struct SubTopDelayAdvice {
    DelayTargetChannel target{DelayTargetChannel::None};
    float absDistanceMeters{0.0f};
    float exactDelayMs{0.0f};
    float practicalRule3Ms{0.0f};
    float phaseErrorAtCrossoverDeg{0.0f}; ///< Uncompensated phase shift at crossover (Q18, Q28)
};

struct CardioidSubAdvice {
    float depthMeters{0.0f};
    float rearSubDelayMs{0.0f};
    float rearSubRule3Ms{0.0f};
    bool invertRearPolarity{true};        ///< Rear (stage-facing) sub must be polarity-inverted (Q25)
    bool delayMainPa{false};              ///< Always false: never delay Main PA to make cardioid sub! (Q25)
    float optimalFreqHz{80.0f};           ///< Quarter-wavelength frequency where rear cancellation peaks
};

[[nodiscard]] float speedOfSoundMetersPerSec(float temperatureCelsius) noexcept;
[[nodiscard]] DelayCalculation calculateAcousticDelay(float distanceMeters, float temperatureCelsius = 20.0f) noexcept;

/// Positive `subInFrontMeters` = Sub is closer to audience than Main PA (delay Sub).
/// Negative `subInFrontMeters` = Sub is behind Main PA (delay Main PA).
[[nodiscard]] SubTopDelayAdvice calculateSubTopAlignment(float subInFrontMeters,
                                                         float crossoverHz = 90.0f,
                                                         float temperatureCelsius = 20.0f) noexcept;

[[nodiscard]] CardioidSubAdvice calculateCardioidSubArray(float spacingMeters,
                                                          float temperatureCelsius = 20.0f) noexcept;

// ============================================================================
// 2. Sub + Top Polarity Comparator & Crossover / Boundary Diagnostics
// ============================================================================

struct PolarityComparisonResult {
    bool valid{false};
    float normalEnergyDb{-140.0f};
    float invertedEnergyDb{-140.0f};
    float gainDifferenceDb{0.0f};   ///< Positive => Normal sums better; Negative => Inverted sums better
    bool recommendInverted{false};
};

struct CrossoverBoundaryDiagnostic {
    bool valid{false};
    bool crossoverHoleDetected{false};    ///< Dip >= 5 dB in crossover band vs Sub & Low-Mid (Q17, Q21, Q34)
    float crossoverDipDb{0.0f};
    bool boundaryLoadingSuspected{false}; ///< Bass excess >= 7 dB vs Midrange (1 wall +3 dB, corner +9..15 dB, Q11, Q23)
    float bassExcessDb{0.0f};
};

/// Compares band-integrated linear energy in [0.707*fXo, 1.414*fXo] between Normal (0°) and Inverted (180°).
[[nodiscard]] PolarityComparisonResult compareSubPolarity(const float* normalMagDb,
                                                          const float* invertedMagDb,
                                                          std::size_t numBins,
                                                          double binWidthHz,
                                                          float crossoverHz = 90.0f) noexcept;

/// Detects a cancellation "hole" in the Sub/Top crossover region and artificial bass buildup from walls/corners.
[[nodiscard]] CrossoverBoundaryDiagnostic analyzeCrossoverAndBoundary(const float* spectrumDb,
                                                                      std::size_t numBins,
                                                                      double binWidthHz,
                                                                      float crossoverHz = 90.0f);

// ============================================================================
// 3. Pre-Event Feedback Finder / Ring-Out Assistant (Top N Peaks + ISO 1/3 GEQ)
// ============================================================================

struct FeedbackPeak {
    float exactFreqHz{0.0f};
    float nearestIsoThirdOctaveHz{1000.0f}; ///< Exact 31-band GEQ fader to cut!
    float levelDb{-140.0f};
    float prominenceDb{0.0f};               ///< Height above local +-1/3-octave average
};

/// Maps any frequency in [20 Hz .. 20 kHz] to the closest standard 31-band ISO 1/3-octave GEQ center.
[[nodiscard]] float nearestIsoThirdOctaveCenter(float freqHz) noexcept;

/// Detects up to `maxPeaks` narrowband resonant/feedback peaks standing >= `minProminenceDb`
/// above their surrounding 1/3-octave neighborhood (Q09).
[[nodiscard]] std::vector<FeedbackPeak> detectFeedbackPeaks(const float* spectrumDb,
                                                            std::size_t numBins,
                                                            double binWidthHz,
                                                            std::size_t maxPeaks = 5,
                                                            float minProminenceDb = 6.5f,
                                                            float minLevelDb = -85.0f);

// ============================================================================
// 4. Multi-Point Venue Coverage Uniformity Analyzer (Frente / Centro / Fundo / Lotado)
// ============================================================================

struct NamedCoverageTrace {
    std::string role; ///< "FRENTE", "CENTRO", "FUNDO", "VAZIO", "LOTADO"
    double binWidthHz{11.71875};
    std::vector<float> magnitudeDb;
};

struct CoverageUniformityReport {
    bool hasFrontBack{false};
    float frontToBackDropDb{0.0f};        ///< Positive = Fundo is quieter than Frente
    bool recommendDelayTowers{false};     ///< True if drop > 6.0 dB (Q08, Q27)

    bool hasCenterCheck{false};
    float centerHoleDepthDb{0.0f};        ///< Positive = Centro is quieter than Frente/L-R
    bool centerHoleDetected{false};       ///< True if drop >= 4.5 dB in 500 Hz - 4 kHz vocal band (Q05)

    bool hasOccupancyComparison{false};
    float highMidLossOccupiedDb{0.0f};    ///< Positive = Lotado lost 1-8 kHz clarity vs Vazio (Q30, Q35)
};

[[nodiscard]] CoverageUniformityReport analyzeCoverageUniformity(const std::vector<NamedCoverageTrace>& traces) noexcept;

} // namespace pa::dsp
