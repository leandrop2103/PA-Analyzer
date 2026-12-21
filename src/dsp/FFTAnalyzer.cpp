#include "pa_analyzer/dsp/FFTAnalyzer.hpp"

#include "pa_analyzer/dsp/BuiltInFFTEngine.hpp"

#include <algorithm>
#include <cmath>

namespace pa::dsp {

FFTAnalyzer::FFTAnalyzer(std::unique_ptr<IFFTEngine> engine)
    : engine_(engine ? std::move(engine) : std::make_unique<BuiltInFFTEngine>()) {}

void FFTAnalyzer::prepare(std::size_t fftSize, double sampleRate, WindowType windowType) {
    fftSize_ = std::clamp<std::size_t>(fftSize, 2048, kMaxFftSize);
    sampleRate_ = (sampleRate > 1000.0) ? sampleRate : 48000.0;
    numBins_ = fftSize_ / 2 + 1;
    binWidthHz_ = sampleRate_ / static_cast<double>(fftSize_);

    engine_->prepare(fftSize_);
    window_ = generateWindow(windowType, fftSize_);
    windowSum_ = window_.coherentGain * static_cast<double>(fftSize_);

    slidingHistory_.assign(kMaxFftSize, 0.0f);
    historyWritePos_ = 0;

    windowedInput_.assign(fftSize_, 0.0f);
    fftOutput_.assign(numBins_, std::complex<float>(0.0f, 0.0f));
    avgPower_.assign(numBins_, 0.0);
    currentDb_.assign(numBins_, kSpectrumFloorDb);

    rebuildWeightingOffsets();
    peakHold_.prepare(numBins_, kSpectrumFloorDb);
    sequence_ = 0;
}

void FFTAnalyzer::setAveragingTimeMs(float ms) noexcept {
    avgTimeMs_ = std::clamp(ms, 0.0f, 5000.0f);
}

void FFTAnalyzer::setWeighting(filters::WeightingCurve curve) {
    if (weighting_ != curve) {
        weighting_ = curve;
        rebuildWeightingOffsets();
    }
}

void FFTAnalyzer::rebuildWeightingOffsets() {
    weightingOffsetsDb_.resize(numBins_, 0.0f);
    for (std::size_t k = 0; k < numBins_; ++k) {
        weightingOffsetsDb_[k] = filters::weightingOffsetDb(weighting_, binFrequencyHz(k));
    }
}

void FFTAnalyzer::resetState() noexcept {
    std::fill(slidingHistory_.begin(), slidingHistory_.end(), 0.0f);
    historyWritePos_ = 0;
    std::fill(avgPower_.begin(), avgPower_.end(), 0.0);
    std::fill(currentDb_.begin(), currentDb_.end(), kSpectrumFloorDb);
    infiniteCount_ = 0;
    peakHold_.reset();
}

void FFTAnalyzer::pushSamples(const float* samples, std::size_t count) noexcept {
    if (samples == nullptr || count == 0 || slidingHistory_.empty()) {
        return;
    }

    const std::size_t cap = slidingHistory_.size();
    for (std::size_t i = 0; i < count; ++i) {
        slidingHistory_[historyWritePos_] = samples[i];
        historyWritePos_ = (historyWritePos_ + 1) & (cap - 1);
    }
}

void FFTAnalyzer::analyzeBlock(const float* block, std::size_t count, SpectrumFrame& outFrame, float deltaSec) noexcept {
    std::fill(slidingHistory_.begin(), slidingHistory_.end(), 0.0f);
    historyWritePos_ = 0;
    const std::size_t toPush = std::min(count, fftSize_);
    pushSamples(block, toPush);
    analyze(outFrame, deltaSec);
}

void FFTAnalyzer::analyze(SpectrumFrame& outFrame, float deltaSec) noexcept {
    if (fftSize_ == 0 || numBins_ == 0 || windowSum_ <= 0.0) {
        return;
    }

    // Extract the most recent `fftSize_` samples chronologically and apply window
    const std::size_t cap = slidingHistory_.size();
    const std::size_t mask = cap - 1;
    const std::size_t startIdx = (historyWritePos_ + cap - fftSize_) & mask;

    for (std::size_t i = 0; i < fftSize_; ++i) {
        windowedInput_[i] = slidingHistory_[(startIdx + i) & mask] * window_.coefficients[i];
    }

    // Execute real-to-complex forward FFT
    engine_->forward(windowedInput_.data(), fftOutput_.data());

    // Exponential or cumulative infinite averaging in linear power domain
    const float dt = std::max(0.001f, deltaSec);
    double alpha = 0.0;
    if (infiniteAvg_) {
        ++infiniteCount_;
        alpha = (infiniteCount_ > 1)
            ? (static_cast<double>(infiniteCount_ - 1) / static_cast<double>(infiniteCount_))
            : 0.0;
    } else if (avgTimeMs_ > 0.5f) {
        const double tauSec = static_cast<double>(avgTimeMs_) * 0.001;
        alpha = std::exp(-static_cast<double>(dt) / tauSec);
    }
    const double oneMinusAlpha = 1.0 - alpha;

    // Single-sided peak amplitude scaling with exact coherent gain compensation:
    //   A[k] = 2 * |X[k]| / sum(w[n])  for 0 < k < N/2
    //   A[k] =     |X[k]| / sum(w[n])  for k == 0 or k == N/2
    // So a full-scale (peak 1.0) sine centered on a bin reads exactly 0.00 dBFS.
    const double invWinSum = 1.0 / windowSum_;
    constexpr double kPowerFloor = 1e-14; // -140 dBFS

    std::size_t maxBin = 1;
    float maxDb = kSpectrumFloorDb;

    for (std::size_t k = 0; k < numBins_; ++k) {
        const double re = static_cast<double>(fftOutput_[k].real());
        const double im = static_cast<double>(fftOutput_[k].imag());
        const double mag = std::hypot(re, im);

        const double scale = (k == 0 || k == numBins_ - 1) ? invWinSum : (2.0 * invWinSum);
        const double amp = mag * scale;
        const double power = amp * amp;

        if (alpha > 0.0) {
            avgPower_[k] = alpha * avgPower_[k] + oneMinusAlpha * power;
        } else {
            avgPower_[k] = power;
        }

        const double safePower = std::max(avgPower_[k], kPowerFloor);
        const float db = static_cast<float>(10.0 * std::log10(safePower))
                       + weightingOffsetsDb_[k]
                       + visualGainDb_;
        currentDb_[k] = db;

        if (k >= 1 && k < numBins_ - 1) {
            const double freq = binFrequencyHz(k);
            if (freq >= 20.0 && freq <= 20000.0 && db > maxDb) {
                maxDb = db;
                maxBin = k;
            }
        }
    }

    // Parabolic interpolation around the dominant peak for sub-bin frequency accuracy
    float domFreq = static_cast<float>(binFrequencyHz(maxBin));
    float domLevel = maxDb;
    if (maxBin > 1 && maxBin + 1 < numBins_ - 1 && maxDb > kSpectrumFloorDb + 1.0f) {
        const double y1 = static_cast<double>(currentDb_[maxBin - 1]);
        const double y2 = static_cast<double>(currentDb_[maxBin]);
        const double y3 = static_cast<double>(currentDb_[maxBin + 1]);
        const double denom = (y1 - 2.0 * y2 + y3);
        if (std::abs(denom) > 1e-9) {
            const double delta = std::clamp(0.5 * (y1 - y3) / denom, -0.5, 0.5);
            domFreq = static_cast<float>((static_cast<double>(maxBin) + delta) * binWidthHz_);
            domLevel = static_cast<float>(y2 - 0.25 * (y1 - y3) * delta);
        }
    }

    // Update peak hold
    peakHold_.update(currentDb_.data(), numBins_, dt);

    // Populate lock-free output snapshot
    outFrame.numBins = numBins_;
    outFrame.fftSize = fftSize_;
    outFrame.sampleRate = sampleRate_;
    outFrame.binWidthHz = binWidthHz_;
    outFrame.enbwBins = window_.enbwBins;
    outFrame.visualGainDb = visualGainDb_;
    outFrame.dominantFreqHz = domFreq;
    outFrame.dominantLevelDb = domLevel;
    outFrame.sequence = ++sequence_;

    std::copy_n(currentDb_.data(), numBins_, outFrame.currentDb.data());
    std::copy_n(peakHold_.values().data(), numBins_, outFrame.peakHoldDb.data());
}

} // namespace pa::dsp
