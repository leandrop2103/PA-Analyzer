#include "pa_analyzer/dsp/PaAlignmentTools.hpp"

#include "pa_analyzer/dsp/FractionalOctave.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace pa::dsp {

namespace {

constexpr std::array<float, 31> kIso31Centers{
    20.0f, 25.0f, 31.5f, 40.0f, 50.0f, 63.0f, 80.0f, 100.0f, 125.0f, 160.0f,
    200.0f, 250.0f, 315.0f, 400.0f, 500.0f, 630.0f, 800.0f, 1000.0f, 1250.0f, 1600.0f,
    2000.0f, 2500.0f, 3150.0f, 4000.0f, 5000.0f, 6300.0f, 8000.0f, 10000.0f, 12500.0f, 16000.0f, 20000.0f
};

/// Computes average linear power (returned in dB) across [fLowHz, fHighHz].
float bandMeanPowerDb(const float* magDb, std::size_t numBins, double binWidthHz, double fLowHz, double fHighHz) noexcept {
    if (!magDb || numBins < 2 || binWidthHz <= 0.0 || fHighHz <= fLowHz) {
        return -140.0f;
    }
    const std::size_t kLo = std::max<std::size_t>(1, static_cast<std::size_t>(std::ceil(fLowHz / binWidthHz)));
    const std::size_t kHi = std::min<std::size_t>(numBins - 1, static_cast<std::size_t>(std::floor(fHighHz / binWidthHz)));
    if (kHi < kLo) {
        return -140.0f;
    }

    double sumPow = 0.0;
    std::size_t count = 0;
    for (std::size_t k = kLo; k <= kHi; ++k) {
        sumPow += std::pow(10.0, static_cast<double>(magDb[k]) * 0.1);
        ++count;
    }
    if (count == 0 || sumPow <= 1e-14) {
        return -140.0f;
    }
    return static_cast<float>(10.0 * std::log10(sumPow / static_cast<double>(count)));
}

} // namespace

float speedOfSoundMetersPerSec(float temperatureCelsius) noexcept {
    const float t = std::clamp(temperatureCelsius, -20.0f, 55.0f);
    return 331.3f * std::sqrt(1.0f + t / 273.15f);
}

DelayCalculation calculateAcousticDelay(float distanceMeters, float temperatureCelsius) noexcept {
    DelayCalculation out;
    out.distanceMeters = std::max(0.0f, distanceMeters);
    out.temperatureCelsius = std::clamp(temperatureCelsius, -20.0f, 55.0f);
    out.speedOfSoundMps = speedOfSoundMetersPerSec(out.temperatureCelsius);
    out.exactDelayMs = (out.distanceMeters / out.speedOfSoundMps) * 1000.0f;
    out.practicalRule3Ms = out.distanceMeters * 3.0f;
    return out;
}

SubTopDelayAdvice calculateSubTopAlignment(float subInFrontMeters,
                                           float crossoverHz,
                                           float temperatureCelsius) noexcept {
    SubTopDelayAdvice adv;
    const float absDist = std::abs(subInFrontMeters);
    adv.absDistanceMeters = absDist;

    if (absDist < 0.01f) {
        adv.target = DelayTargetChannel::None;
        return adv;
    }

    adv.target = (subInFrontMeters > 0.0f)
        ? DelayTargetChannel::Subwoofer
        : DelayTargetChannel::MainPaTop;

    const DelayCalculation dc = calculateAcousticDelay(absDist, temperatureCelsius);
    adv.exactDelayMs = dc.exactDelayMs;
    adv.practicalRule3Ms = dc.practicalRule3Ms;

    const float safeXo = std::clamp(crossoverHz, 30.0f, 300.0f);
    adv.phaseErrorAtCrossoverDeg = (adv.exactDelayMs * 0.001f) * safeXo * 360.0f;
    return adv;
}

CardioidSubAdvice calculateCardioidSubArray(float spacingMeters, float temperatureCelsius) noexcept {
    CardioidSubAdvice adv;
    adv.depthMeters = std::clamp(spacingMeters, 0.10f, 5.0f);
    const DelayCalculation dc = calculateAcousticDelay(adv.depthMeters, temperatureCelsius);
    adv.rearSubDelayMs = dc.exactDelayMs;
    adv.rearSubRule3Ms = dc.practicalRule3Ms;
    adv.invertRearPolarity = true;
    adv.delayMainPa = false;
    // Quarter-wavelength spacing yields optimal forward summation + rear cancellation
    adv.optimalFreqHz = dc.speedOfSoundMps / (4.0f * adv.depthMeters);
    return adv;
}

PolarityComparisonResult compareSubPolarity(const float* normalMagDb,
                                            const float* invertedMagDb,
                                            std::size_t numBins,
                                            double binWidthHz,
                                            float crossoverHz) noexcept {
    PolarityComparisonResult res;
    if (!normalMagDb || !invertedMagDb || numBins < 8 || binWidthHz <= 0.0) {
        return res;
    }
    const double fXo = std::clamp(static_cast<double>(crossoverHz), 40.0, 250.0);
    // Evaluate 1-octave window centered at crossover [fXo / sqrt(2), fXo * sqrt(2)]
    const double fLo = fXo * 0.70710678;
    const double fHi = fXo * 1.41421356;

    res.normalEnergyDb = bandMeanPowerDb(normalMagDb, numBins, binWidthHz, fLo, fHi);
    res.invertedEnergyDb = bandMeanPowerDb(invertedMagDb, numBins, binWidthHz, fLo, fHi);
    if (res.normalEnergyDb <= -130.0f && res.invertedEnergyDb <= -130.0f) {
        return res;
    }

    res.valid = true;
    res.gainDifferenceDb = res.normalEnergyDb - res.invertedEnergyDb;
    res.recommendInverted = (res.invertedEnergyDb > res.normalEnergyDb + 0.5f);
    return res;
}

CrossoverBoundaryDiagnostic analyzeCrossoverAndBoundary(const float* spectrumDb,
                                                        std::size_t numBins,
                                                        double binWidthHz,
                                                        float crossoverHz) {
    CrossoverBoundaryDiagnostic diag;
    if (!spectrumDb || numBins < 32 || binWidthHz <= 0.0) {
        return diag;
    }

    std::vector<float> smoothed(numBins, -140.0f);
    smoothSpectrumFractionalOctave(spectrumDb, smoothed.data(), numBins, 6, -140.0f);

    const double fXo = std::clamp(static_cast<double>(crossoverHz), 50.0, 200.0);
    const float subBandDb  = bandMeanPowerDb(smoothed.data(), numBins, binWidthHz, 40.0, std::max(55.0, fXo * 0.72));
    const float xoBandDb   = bandMeanPowerDb(smoothed.data(), numBins, binWidthHz, fXo * 0.80, fXo * 1.25);
    const float lowMidDb   = bandMeanPowerDb(smoothed.data(), numBins, binWidthHz, std::min(220.0, fXo * 1.55), 380.0);
    const float midRefDb   = bandMeanPowerDb(smoothed.data(), numBins, binWidthHz, 300.0, 2000.0);
    const float bassShelfDb = bandMeanPowerDb(smoothed.data(), numBins, binWidthHz, 45.0, 115.0);

    if (midRefDb <= -115.0f && subBandDb <= -115.0f) {
        return diag;
    }
    diag.valid = true;

    // 1. Crossover hole: both Sub and Low-Mid active, with a deep valley >= 5 dB right in the transition
    if (subBandDb > -105.0f && lowMidDb > -105.0f) {
        const float neighborRef = std::min(subBandDb, lowMidDb);
        const float dip = neighborRef - xoBandDb;
        diag.crossoverDipDb = std::max(0.0f, dip);
        if (dip >= 5.0f) {
            diag.crossoverHoleDetected = true;
        }
    }

    // 2. Boundary / Wall / Corner bass buildup: bass shelf >= +7.5 dB above midrange reference
    if (midRefDb > -105.0f) {
        const float excess = bassShelfDb - midRefDb;
        diag.bassExcessDb = excess;
        if (excess >= 7.5f) {
            diag.boundaryLoadingSuspected = true;
        }
    }

    return diag;
}

float nearestIsoThirdOctaveCenter(float freqHz) noexcept {
    if (freqHz <= kIso31Centers.front()) return kIso31Centers.front();
    if (freqHz >= kIso31Centers.back()) return kIso31Centers.back();

    const float logF = std::log2(freqHz);
    float bestCenter = 1000.0f;
    float bestDist = 1e9f;
    for (float c : kIso31Centers) {
        const float d = std::abs(std::log2(c) - logF);
        if (d < bestDist) {
            bestDist = d;
            bestCenter = c;
        }
    }
    return bestCenter;
}

std::vector<FeedbackPeak> detectFeedbackPeaks(const float* spectrumDb,
                                              std::size_t numBins,
                                              double binWidthHz,
                                              std::size_t maxPeaks,
                                              float minProminenceDb,
                                              float minLevelDb) {
    std::vector<FeedbackPeak> results;
    if (!spectrumDb || numBins < 32 || binWidthHz <= 0.0 || maxPeaks == 0) {
        return results;
    }

    // Compute smooth 1/2-octave background envelope so narrow ringing peaks stand out sharply
    std::vector<float> background(numBins, -140.0f);
    smoothSpectrumFractionalOctave(spectrumDb, background.data(), numBins, 2, -140.0f);

    const std::size_t kMin = std::max<std::size_t>(2, static_cast<std::size_t>(std::ceil(80.0 / binWidthHz)));
    const std::size_t kMax = std::min<std::size_t>(numBins - 2, static_cast<std::size_t>(std::floor(16000.0 / binWidthHz)));
    if (kMax <= kMin) return results;

    std::vector<FeedbackPeak> candidates;
    for (std::size_t k = kMin; k <= kMax; ++k) {
        const float y = spectrumDb[k];
        if (y < minLevelDb) continue;
        if (y <= spectrumDb[k - 1] || y < spectrumDb[k + 1]) continue;

        const float prom = y - background[k];
        if (prom < minProminenceDb) continue;

        // Parabolic sub-bin interpolation
        const double y1 = spectrumDb[k - 1];
        const double y2 = y;
        const double y3 = spectrumDb[k + 1];
        const double denom = (y1 - 2.0 * y2 + y3);
        double delta = 0.0;
        double peakVal = y2;
        if (std::abs(denom) > 1e-9) {
            delta = std::clamp(0.5 * (y1 - y3) / denom, -0.5, 0.5);
            peakVal = y2 - 0.25 * (y1 - y3) * delta;
        }

        const float exactHz = static_cast<float>((static_cast<double>(k) + delta) * binWidthHz);
        FeedbackPeak fp;
        fp.exactFreqHz = exactHz;
        fp.nearestIsoThirdOctaveHz = nearestIsoThirdOctaveCenter(exactHz);
        fp.levelDb = static_cast<float>(peakVal);
        fp.prominenceDb = prom;
        candidates.push_back(fp);
    }

    // Sort strongest / most prominent ringing peaks first
    std::sort(candidates.begin(), candidates.end(), [](const FeedbackPeak& a, const FeedbackPeak& b) {
        return (a.levelDb + 0.5f * a.prominenceDb) > (b.levelDb + 0.5f * b.prominenceDb);
    });

    // Enforce >= 1/6-octave separation so one feedback ring only generates one clean entry
    constexpr float kMinOctaveSep = 1.0f / 6.0f;
    for (const auto& c : candidates) {
        bool tooClose = false;
        for (const auto& kept : results) {
            if (std::abs(std::log2(c.exactFreqHz / kept.exactFreqHz)) < kMinOctaveSep) {
                tooClose = true;
                break;
            }
        }
        if (!tooClose) {
            results.push_back(c);
            if (results.size() >= maxPeaks) break;
        }
    }

    return results;
}

CoverageUniformityReport analyzeCoverageUniformity(const std::vector<NamedCoverageTrace>& traces) noexcept {
    CoverageUniformityReport rep;
    const NamedCoverageTrace* front = nullptr;
    const NamedCoverageTrace* center = nullptr;
    const NamedCoverageTrace* back = nullptr;
    const NamedCoverageTrace* emptyVenue = nullptr;
    const NamedCoverageTrace* fullVenue = nullptr;

    for (const auto& t : traces) {
        if (t.magnitudeDb.size() < 16 || t.binWidthHz <= 0.0) continue;
        if (t.role == "FRENTE") front = &t;
        else if (t.role == "CENTRO") center = &t;
        else if (t.role == "FUNDO") back = &t;
        else if (t.role == "VAZIO") emptyVenue = &t;
        else if (t.role == "LOTADO") fullVenue = &t;
    }

    if (front && back) {
        const float frontDb = bandMeanPowerDb(front->magnitudeDb.data(), front->magnitudeDb.size(), front->binWidthHz, 250.0, 6000.0);
        const float backDb  = bandMeanPowerDb(back->magnitudeDb.data(), back->magnitudeDb.size(), back->binWidthHz, 250.0, 6000.0);
        if (frontDb > -120.0f && backDb > -120.0f) {
            rep.hasFrontBack = true;
            rep.frontToBackDropDb = frontDb - backDb;
            rep.recommendDelayTowers = (rep.frontToBackDropDb > 6.0f);
        }
    }

    if (front && center) {
        // Intelligibility / vocal presence band 500 Hz .. 4 kHz (Q01, Q05)
        const float frontVoc  = bandMeanPowerDb(front->magnitudeDb.data(), front->magnitudeDb.size(), front->binWidthHz, 500.0, 4000.0);
        const float centerVoc = bandMeanPowerDb(center->magnitudeDb.data(), center->magnitudeDb.size(), center->binWidthHz, 500.0, 4000.0);
        if (frontVoc > -120.0f && centerVoc > -120.0f) {
            rep.hasCenterCheck = true;
            rep.centerHoleDepthDb = frontVoc - centerVoc;
            rep.centerHoleDetected = (rep.centerHoleDepthDb >= 4.5f);
        }
    }

    if (emptyVenue && fullVenue) {
        const float emptyHi = bandMeanPowerDb(emptyVenue->magnitudeDb.data(), emptyVenue->magnitudeDb.size(), emptyVenue->binWidthHz, 1000.0, 8000.0);
        const float fullHi  = bandMeanPowerDb(fullVenue->magnitudeDb.data(), fullVenue->magnitudeDb.size(), fullVenue->binWidthHz, 1000.0, 8000.0);
        if (emptyHi > -120.0f && fullHi > -120.0f) {
            rep.hasOccupancyComparison = true;
            rep.highMidLossOccupiedDb = emptyHi - fullHi;
        }
    }

    return rep;
}

} // namespace pa::dsp
