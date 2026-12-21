#include "pa_analyzer/dsp/FractionalOctave.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace pa::dsp {

std::string_view rtaModeName(RtaMode mode) noexcept {
    switch (mode) {
    case RtaMode::RawFft:     return "FFT Pura";
    case RtaMode::Octave1_1:  return "RTA 1/1 Oitava (Barras)";
    case RtaMode::Octave1_3:  return "RTA 1/3 Oitava (Barras)";
    case RtaMode::Smooth1_6:  return "Suavizado 1/6 Oitava";
    case RtaMode::Smooth1_12: return "Suavizado 1/12 Oitava";
    case RtaMode::Smooth1_24: return "Suavizado 1/24 Oitava";
    case RtaMode::Smooth1_48: return "Suavizado 1/48 Oitava";
    }
    return "FFT Pura";
}

bool isBarRtaMode(RtaMode mode) noexcept {
    return mode == RtaMode::Octave1_1 || mode == RtaMode::Octave1_3;
}

int smoothingFractionDenominator(RtaMode mode) noexcept {
    switch (mode) {
    case RtaMode::Smooth1_6:  return 6;
    case RtaMode::Smooth1_12: return 12;
    case RtaMode::Smooth1_24: return 24;
    case RtaMode::Smooth1_48: return 48;
    default:                  return 0;
    }
}

std::vector<OctaveBand> buildIsoOctaveBands(int bandsPerOctave) {
    std::vector<OctaveBand> bands;

    if (bandsPerOctave == 1) {
        constexpr std::array<double, 10> kNom1{
            31.5, 63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0
        };
        const double edgeFactor = std::pow(2.0, 0.5);
        bands.reserve(kNom1.size());
        for (std::size_t i = 0; i < kNom1.size(); ++i) {
            const int idxFrom1k = static_cast<int>(i) - 5;
            const double fc = 1000.0 * std::pow(2.0, static_cast<double>(idxFrom1k));
            OctaveBand b;
            b.nominalFreqHz = kNom1[i];
            b.exactCenterHz = fc;
            b.lowEdgeHz = fc / edgeFactor;
            b.highEdgeHz = fc * edgeFactor;
            bands.push_back(b);
        }
        return bands;
    }

    // 1/3 Octave: 31 ISO 266 bands from 20 Hz to 20 kHz
    constexpr std::array<double, 31> kNom3{
        20.0, 25.0, 31.5, 40.0, 50.0, 63.0, 80.0, 100.0, 125.0, 160.0,
        200.0, 250.0, 315.0, 400.0, 500.0, 630.0, 800.0, 1000.0, 1250.0, 1600.0,
        2000.0, 2500.0, 3150.0, 4000.0, 5000.0, 6300.0, 8000.0, 10000.0, 12500.0, 16000.0, 20000.0
    };
    const double edgeFactor = std::pow(2.0, 1.0 / 6.0);
    bands.reserve(kNom3.size());
    for (std::size_t i = 0; i < kNom3.size(); ++i) {
        const int idxFrom1k = static_cast<int>(i) - 17; // kNom3[17] == 1000 Hz
        const double fc = 1000.0 * std::pow(2.0, static_cast<double>(idxFrom1k) / 3.0);
        OctaveBand b;
        b.nominalFreqHz = kNom3[i];
        b.exactCenterHz = fc;
        b.lowEdgeHz = fc / edgeFactor;
        b.highEdgeHz = fc * edgeFactor;
        bands.push_back(b);
    }
    return bands;
}

void computeOctaveBandsFromDb(const float* narrowbandDb,
                              const float* peakHoldDb,
                              std::size_t numBins,
                              double binWidthHz,
                              double enbwBins,
                              std::vector<OctaveBand>& bands,
                              float floorDb) noexcept {
    if (!narrowbandDb || numBins < 2 || binWidthHz <= 0.0) {
        return;
    }

    const double safeEnbw = std::max(1.0, enbwBins);
    const double nyquist = static_cast<double>(numBins - 1) * binWidthHz;

    for (auto& band : bands) {
        if (band.lowEdgeHz >= nyquist) {
            band.levelDb = floorDb;
            band.peakDb = floorDb;
            continue;
        }

        const double kLoF = band.lowEdgeHz / binWidthHz;
        const double kHiF = std::min(band.highEdgeHz, nyquist) / binWidthHz;

        const std::size_t kLo = std::max<std::size_t>(1, static_cast<std::size_t>(std::floor(kLoF)));
        const std::size_t kHi = std::min<std::size_t>(numBins - 1, static_cast<std::size_t>(std::ceil(kHiF)));

        double sumPower = 0.0;
        double sumPeakPower = 0.0;
        double weightTotal = 0.0;

        for (std::size_t k = kLo; k <= kHi; ++k) {
            const double binLo = (static_cast<double>(k) - 0.5) * binWidthHz;
            const double binHi = (static_cast<double>(k) + 0.5) * binWidthHz;
            const double overlap = std::max(0.0, std::min(binHi, band.highEdgeHz) - std::max(binLo, band.lowEdgeHz));
            const double frac = overlap / binWidthHz;
            if (frac <= 0.0) continue;

            const double p = std::pow(10.0, static_cast<double>(narrowbandDb[k]) * 0.1);
            sumPower += p * frac;
            if (peakHoldDb) {
                const double pp = std::pow(10.0, static_cast<double>(peakHoldDb[k]) * 0.1);
                sumPeakPower += pp * frac;
            }
            weightTotal += frac;
        }

        if (weightTotal > 1e-6 && sumPower > 1e-14) {
            // Divide summed bin energy by ENBW so coherent tones preserve exact dBFS
            // while broadband Pink Noise integrates proportionally to bandwidth (flat RTA!).
            const double bandEnergy = sumPower / safeEnbw;
            band.levelDb = std::max(floorDb, static_cast<float>(10.0 * std::log10(bandEnergy)));
            if (peakHoldDb && sumPeakPower > 1e-14) {
                band.peakDb = std::max(floorDb, static_cast<float>(10.0 * std::log10(sumPeakPower / safeEnbw)));
            } else {
                band.peakDb = band.levelDb;
            }
        } else {
            band.levelDb = floorDb;
            band.peakDb = floorDb;
        }
    }
}

void smoothSpectrumFractionalOctave(const float* inDb,
                                    float* outDb,
                                    std::size_t numBins,
                                    int fractionDenominator,
                                    float floorDb) {
    if (!inDb || !outDb || numBins == 0) return;
    if (fractionDenominator <= 0 || numBins < 4) {
        std::copy_n(inDb, numBins, outDb);
        return;
    }

    // Build prefix sum of linear power so each fractional-octave window takes O(1)
    thread_local std::vector<double> prefix;
    prefix.resize(numBins + 1);
    prefix[0] = 0.0;
    for (std::size_t k = 0; k < numBins; ++k) {
        prefix[k + 1] = prefix[k] + std::pow(10.0, static_cast<double>(inDb[k]) * 0.1);
    }

    const double halfOctFactor = std::pow(2.0, 0.5 / static_cast<double>(fractionDenominator));
    outDb[0] = inDb[0];

    for (std::size_t k = 1; k < numBins; ++k) {
        const double kCenter = static_cast<double>(k);
        const std::size_t kLo = std::max<std::size_t>(
            1, static_cast<std::size_t>(std::floor(kCenter / halfOctFactor + 0.5)));
        const std::size_t kHi = std::min<std::size_t>(
            numBins - 1, static_cast<std::size_t>(std::floor(kCenter * halfOctFactor + 0.5)));

        if (kHi <= kLo) {
            outDb[k] = inDb[k];
            continue;
        }

        const std::size_t count = (kHi - kLo) + 1;
        const double avgPower = (prefix[kHi + 1] - prefix[kLo]) / static_cast<double>(count);
        outDb[k] = (avgPower > 1e-14)
            ? std::max(floorDb, static_cast<float>(10.0 * std::log10(avgPower)))
            : floorDb;
    }
}

} // namespace pa::dsp
