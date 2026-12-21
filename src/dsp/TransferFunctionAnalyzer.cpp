#include "pa_analyzer/dsp/TransferFunctionAnalyzer.hpp"

#include "pa_analyzer/dsp/BuiltInFFTEngine.hpp"
#include "pa_analyzer/dsp/FractionalOctave.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>

namespace pa::dsp {

TransferFunctionAnalyzer::TransferFunctionAnalyzer(std::unique_ptr<IFFTEngine> engine)
    : engine_(engine ? std::move(engine) : std::make_unique<BuiltInFFTEngine>()) {}

void TransferFunctionAnalyzer::prepare(std::size_t fftSize, double sampleRate, WindowType windowType) {
    fftSize_ = std::clamp<std::size_t>(fftSize, 2048, kMaxFftSize);
    sampleRate_ = (sampleRate > 1000.0) ? sampleRate : 48000.0;
    numBins_ = fftSize_ / 2 + 1;
    binWidthHz_ = sampleRate_ / static_cast<double>(fftSize_);

    engine_->prepare(fftSize_);
    window_ = generateWindow(windowType, fftSize_);

    const std::size_t maxDelaySamps = static_cast<std::size_t>(std::ceil(sampleRate_ * (kMaxDelayMs * 0.001))) + 16;
    historyCap_ = std::bit_ceil(kMaxFftSize + maxDelaySamps + 4096);
    historyMask_ = historyCap_ - 1;

    measHistory_.assign(historyCap_, 0.0f);
    refHistory_.assign(historyCap_, 0.0f);
    writePos_ = 0;

    measWin_.assign(fftSize_, 0.0f);
    refWin_.assign(fftSize_, 0.0f);
    fftMeas_.assign(numBins_, std::complex<float>(0.0f, 0.0f));
    fftRef_.assign(numBins_, std::complex<float>(0.0f, 0.0f));

    gxy_.assign(numBins_, std::complex<double>(0.0, 0.0));
    gxx_.assign(numBins_, 0.0);
    gyy_.assign(numBins_, 0.0);
    averagedFrames_ = 0;

    rawMagDb_.assign(numBins_, 0.0f);
    phatSpec_.assign(numBins_, std::complex<float>(0.0f, 0.0f));
    hSpec_.assign(numBins_, std::complex<float>(0.0f, 0.0f));
    gccTime_.assign(fftSize_, 0.0f);
    irTime_.assign(fftSize_, 0.0f);

    setReferenceDelayMs(refDelayMs_);
}

void TransferFunctionAnalyzer::setReferenceDelayMs(float delayMs) noexcept {
    refDelayMs_ = std::clamp(delayMs, -kMaxDelayMs, kMaxDelayMs);
    refDelaySamples_ = static_cast<std::int32_t>(std::llround(refDelayMs_ * 0.001 * sampleRate_));
}

void TransferFunctionAnalyzer::resetAccumulators() noexcept {
    std::fill(gxy_.begin(), gxy_.end(), std::complex<double>(0.0, 0.0));
    std::fill(gxx_.begin(), gxx_.end(), 0.0);
    std::fill(gyy_.begin(), gyy_.end(), 0.0);
    averagedFrames_ = 0;
}

void TransferFunctionAnalyzer::resetAll() noexcept {
    std::fill(measHistory_.begin(), measHistory_.end(), 0.0f);
    std::fill(refHistory_.begin(), refHistory_.end(), 0.0f);
    writePos_ = 0;
    resetAccumulators();
}

void TransferFunctionAnalyzer::pushStereoSamples(const float* meas, const float* ref, std::size_t count) noexcept {
    if (!meas || !ref || count == 0 || measHistory_.empty()) return;
    for (std::size_t i = 0; i < count; ++i) {
        measHistory_[writePos_] = meas[i];
        refHistory_[writePos_] = ref[i];
        writePos_ = (writePos_ + 1) & historyMask_;
    }
}

void TransferFunctionAnalyzer::analyze(TransferFunctionFrame& outFrame, float deltaSec, int smoothingDenom) noexcept {
    if (fftSize_ == 0 || numBins_ == 0 || measHistory_.empty()) return;

    // If refDelaySamples_ > 0, measurement arrives AFTER reference by `d` samples,
    // so we read reference `d` samples earlier in history to align X with Y!
    // If refDelaySamples_ < 0, we delay measurement instead.
    const std::size_t measDelay = (refDelaySamples_ < 0) ? static_cast<std::size_t>(-refDelaySamples_) : 0;
    const std::size_t refDelay  = (refDelaySamples_ > 0) ? static_cast<std::size_t>(refDelaySamples_)  : 0;

    const std::size_t measStart = (writePos_ + historyCap_ - fftSize_ - measDelay) & historyMask_;
    const std::size_t refStart  = (writePos_ + historyCap_ - fftSize_ - refDelay) & historyMask_;

    for (std::size_t i = 0; i < fftSize_; ++i) {
        const float w = window_.coefficients[i];
        measWin_[i] = measHistory_[(measStart + i) & historyMask_] * w;
        refWin_[i]  = refHistory_[(refStart + i) & historyMask_] * w;
    }

    engine_->forward(measWin_.data(), fftMeas_.data());
    engine_->forward(refWin_.data(), fftRef_.data());

    ++averagedFrames_;
    double alpha = 0.0;
    if (averagedFrames_ == 1) {
        alpha = 0.0;
    } else if (infiniteAvg_) {
        alpha = static_cast<double>(averagedFrames_ - 1) / static_cast<double>(averagedFrames_);
    } else {
        const double dt = std::max(0.002, static_cast<double>(deltaSec));
        const double tau = std::max(0.050, static_cast<double>(avgTimeMs_) * 0.001);
        alpha = std::exp(-dt / tau);
    }
    const double oneMinusAlpha = 1.0 - alpha;

    constexpr double kEps = 1e-16;
    constexpr double kRadToDeg = 180.0 / std::numbers::pi_v<double>;
    // Coherence bias guard on initial 1-2 frames
    const float cohWarmup = (averagedFrames_ >= 3)
        ? 1.0f
        : (averagedFrames_ == 2 ? 0.75f : 0.0f);

    for (std::size_t k = 0; k < numBins_; ++k) {
        const std::complex<double> Y(fftMeas_[k].real(), fftMeas_[k].imag());
        const std::complex<double> X(fftRef_[k].real(), fftRef_[k].imag());

        const std::complex<double> xy = Y * std::conj(X);
        const double xx = std::norm(X);
        const double yy = std::norm(Y);

        gxy_[k] = alpha * gxy_[k] + oneMinusAlpha * xy;
        gxx_[k] = alpha * gxx_[k] + oneMinusAlpha * xx;
        gyy_[k] = alpha * gyy_[k] + oneMinusAlpha * yy;

        const std::complex<double> H1 = gxy_[k] / (gxx_[k] + kEps);
        hSpec_[k] = std::complex<float>(static_cast<float>(H1.real()), static_cast<float>(H1.imag()));

        const double mag = std::max(std::abs(H1), 1e-4); // -80 dB floor
        rawMagDb_[k] = std::clamp(static_cast<float>(20.0 * std::log10(mag)), -80.0f, 80.0f);

        outFrame.phaseDeg[k] = static_cast<float>(std::atan2(H1.imag(), H1.real()) * kRadToDeg);

        const double denom = gxx_[k] * gyy_[k];
        if (denom > 1e-24 && averagedFrames_ >= 2) {
            const double c2 = std::norm(gxy_[k]) / denom;
            outFrame.coherence[k] = std::clamp(static_cast<float>(c2) * cohWarmup, 0.0f, 1.0f);
        } else {
            outFrame.coherence[k] = 0.0f;
        }
    }

    if (smoothingDenom > 0) {
        smoothSpectrumFractionalOctave(rawMagDb_.data(), outFrame.magnitudeDb.data(), numBins_, smoothingDenom, -80.0f);
    } else {
        std::copy_n(rawMagDb_.data(), numBins_, outFrame.magnitudeDb.data());
    }

    lastEstimate_ = computeDelayAndLiveIr(outFrame.liveIr);

    outFrame.active = true;
    outFrame.numBins = numBins_;
    outFrame.fftSize = fftSize_;
    outFrame.sampleRate = sampleRate_;
    outFrame.binWidthHz = binWidthHz_;
    outFrame.compensatedDelayMs = refDelayMs_;
    outFrame.delayEstimate = lastEstimate_;
    outFrame.averagedFrames = averagedFrames_;
}

DelayEstimate TransferFunctionAnalyzer::computeDelayAndLiveIr(std::array<float, kLiveIrPreviewSize>& outIr) noexcept {
    DelayEstimate est{};
    outIr.fill(0.0f);

    if (fftSize_ < 64 || averagedFrames_ == 0) {
        return est;
    }

    // Build GCC-PHAT whitened cross-spectrum within [25 Hz .. min(18 kHz, 0.45*fs)]
    const double maxFreq = std::min(18000.0, 0.45 * sampleRate_);
    double refEnergyTotal = 0.0;
    for (std::size_t k = 0; k < numBins_; ++k) {
        const double f = static_cast<double>(k) * binWidthHz_;
        refEnergyTotal += gxx_[k];
        if (f < 25.0 || f > maxFreq) {
            phatSpec_[k] = std::complex<float>(0.0f, 0.0f);
            continue;
        }
        const double mag = std::abs(gxy_[k]);
        if (mag > 1e-15) {
            const std::complex<double> normCross = gxy_[k] / mag;
            phatSpec_[k] = std::complex<float>(
                static_cast<float>(normCross.real()),
                static_cast<float>(normCross.imag()));
        } else {
            phatSpec_[k] = std::complex<float>(0.0f, 0.0f);
        }
    }

    if (refEnergyTotal < 1e-12) {
        return est;
    }

    engine_->inverse(phatSpec_.data(), gccTime_.data());
    engine_->inverse(hSpec_.data(), irTime_.data());

    // Search signed lag in circular correlation output:
    //   index 0 .. N/2-1  -> positive lag  0 .. +(N/2-1)
    //   index N/2 .. N-1  -> negative lag -(N/2) .. -1
    std::size_t bestIdx = 0;
    float bestAbs = 0.0f;
    double sumSq = 0.0;
    for (std::size_t i = 0; i < fftSize_; ++i) {
        const float v = gccTime_[i];
        const float av = std::abs(v);
        sumSq += static_cast<double>(v) * static_cast<double>(v);
        if (av > bestAbs) {
            bestAbs = av;
            bestIdx = i;
        }
    }

    const float rms = static_cast<float>(std::sqrt(sumSq / static_cast<double>(fftSize_)));
    const float crest = (rms > 1e-8f) ? (bestAbs / rms) : 0.0f;

    // Parabolic sub-sample interpolation around bestIdx (circular neighbors)
    const std::size_t prevIdx = (bestIdx + fftSize_ - 1) & (fftSize_ - 1);
    const std::size_t nextIdx = (bestIdx + 1) & (fftSize_ - 1);
    const double y1 = std::abs(static_cast<double>(gccTime_[prevIdx]));
    const double y2 = std::abs(static_cast<double>(gccTime_[bestIdx]));
    const double y3 = std::abs(static_cast<double>(gccTime_[nextIdx]));
    double frac = 0.0;
    const double denom = (y1 - 2.0 * y2 + y3);
    if (std::abs(denom) > 1e-9) {
        frac = std::clamp(0.5 * (y1 - y3) / denom, -0.5, 0.5);
    }

    const std::int64_t signedLag = (bestIdx >= fftSize_ / 2)
        ? (static_cast<std::int64_t>(bestIdx) - static_cast<std::int64_t>(fftSize_))
        : static_cast<std::int64_t>(bestIdx);

    const double residualSamples = static_cast<double>(signedLag) + frac;
    const float residualMs = static_cast<float>(residualSamples * 1000.0 / sampleRate_);
    const float totalMs = refDelayMs_ + residualMs;

    est.valid = (crest >= 4.5f);
    est.residualDelayMs = residualMs;
    est.totalDelayMs = totalMs;
    est.distanceMeters = (totalMs * 0.001f) * kSpeedOfSoundMetersPerSec;
    est.confidence = crest;
    est.polarityInverted = (irTime_[bestIdx] < 0.0f);

    // Copy normalized Live IR centered around bestIdx into preview array
    float maxIr = 1e-7f;
    const std::size_t halfPrev = kLiveIrPreviewSize / 2;
    for (std::size_t i = 0; i < kLiveIrPreviewSize; ++i) {
        const std::size_t srcIdx = (bestIdx + fftSize_ - halfPrev + i) & (fftSize_ - 1);
        maxIr = std::max(maxIr, std::abs(irTime_[srcIdx]));
    }
    const float normScale = 1.0f / maxIr;
    for (std::size_t i = 0; i < kLiveIrPreviewSize; ++i) {
        const std::size_t srcIdx = (bestIdx + fftSize_ - halfPrev + i) & (fftSize_ - 1);
        outIr[i] = irTime_[srcIdx] * normScale;
    }

    return est;
}

DelayEstimate TransferFunctionAnalyzer::findAndApplyAutoDelay() noexcept {
    std::array<float, kLiveIrPreviewSize> dummyIr{};
    const DelayEstimate est = computeDelayAndLiveIr(dummyIr);
    if (est.valid) {
        setReferenceDelayMs(est.totalDelayMs);
        resetAccumulators();
    }
    return est;
}

} // namespace pa::dsp
