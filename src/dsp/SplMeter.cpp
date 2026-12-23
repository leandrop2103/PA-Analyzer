#include "pa_analyzer/dsp/SplMeter.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace pa::dsp {

namespace {
// AES17 full-scale sine wave calibration: a full-scale sine (peak 1.0) has mean-square 0.5,
// so multiplying mean-square power by 2.0 (+3.0103 dB) makes a full-scale 1 kHz sine read 0.00 dBFS,
// matching our single-sided FFT 0.00 dBFS reference!
constexpr double kAes17PowerScale = 2.0;
constexpr float kMinDb = -140.0f;

float powerToAes17Db(double meanSq) noexcept {
    const double scaled = meanSq * kAes17PowerScale;
    if (scaled <= 1e-14) return kMinDb;
    return static_cast<float>(10.0 * std::log10(scaled));
}

float peakToDb(double peakLin) noexcept {
    if (peakLin <= 1e-7) return kMinDb;
    return static_cast<float>(20.0 * std::log10(peakLin));
}
} // namespace

void SplMeter::prepare(double sampleRate) {
    sampleRate_ = (sampleRate > 8000.0) ? sampleRate : 48000.0;
    samplesPerSec_ = static_cast<std::size_t>(std::llround(sampleRate_));

    alphaFast_ = std::exp(-1.0 / (0.125 * sampleRate_));
    alphaSlow_ = std::exp(-1.0 / (1.000 * sampleRate_));
    // Smooth peak decay (~12 dB/sec) so Peak C / Peak Z stay readable
    peakDecayPerSample_ = std::pow(10.0, (-12.0 / 20.0) / sampleRate_);

    bucketEnergyA_.assign(kMaxLeqSeconds, 0.0);
    bucketEnergyC_.assign(kMaxLeqSeconds, 0.0);
    bucketEnergyZ_.assign(kMaxLeqSeconds, 0.0);

    designWeightingFilters(sampleRate_);
    reset();
}

void SplMeter::setLeqWindowSeconds(int seconds) noexcept {
    const int clamped = std::clamp(seconds, 5, static_cast<int>(kMaxLeqSeconds));
    leqWindowSec_.store(clamped, std::memory_order_relaxed);
}

void SplMeter::reset() noexcept {
    for (auto& b : aFilter_) b.reset();
    for (auto& b : cFilter_) b.reset();

    fastPowA_ = slowPowA_ = 0.0;
    fastPowC_ = slowPowC_ = 0.0;
    fastPowZ_ = slowPowZ_ = 0.0;
    peakHoldLinC_ = peakHoldLinZ_ = 0.0;

    std::fill(bucketEnergyA_.begin(), bucketEnergyA_.end(), 0.0);
    std::fill(bucketEnergyC_.begin(), bucketEnergyC_.end(), 0.0);
    std::fill(bucketEnergyZ_.begin(), bucketEnergyZ_.end(), 0.0);
    bucketIdx_ = 0;
    validBuckets_ = 0;
    samplesInCurrentSec_ = 0;
    secAccA_ = secAccC_ = secAccZ_ = 0.0;

    rawFastADb_.store(kMinDb, std::memory_order_relaxed);
    rawSlowADb_.store(kMinDb, std::memory_order_relaxed);
    rawFastCDb_.store(kMinDb, std::memory_order_relaxed);
    rawSlowCDb_.store(kMinDb, std::memory_order_relaxed);
    rawFastZDb_.store(kMinDb, std::memory_order_relaxed);
    rawSlowZDb_.store(kMinDb, std::memory_order_relaxed);
    rawPeakCDb_.store(kMinDb, std::memory_order_relaxed);
    rawPeakZDb_.store(kMinDb, std::memory_order_relaxed);
    rawLeqADb_.store(kMinDb, std::memory_order_relaxed);
    rawLeqCDb_.store(kMinDb, std::memory_order_relaxed);
    rawLeqZDb_.store(kMinDb, std::memory_order_relaxed);
}

void SplMeter::designWeightingFilters(double fs) {
    // Analog IEC 61672-1 pole frequencies (Hz):
    //   f1 = 20.598997 Hz (double real pole -> 2nd-order high-pass)
    //   f4 = 12194.217 Hz (double real pole -> 2nd-order low-pass, pre-warped near Nyquist)
    //   f2 = 107.65265 Hz, f3 = 737.86223 Hz (two single real poles for A-weighting -> 2nd-order HP)
    constexpr double kPi = std::numbers::pi_v<double>;

    auto makeDoublePoleHp = [&](double fPoleHz) -> Biquad {
        const double w = 2.0 * fs * std::tan(kPi * std::min(fPoleHz, 0.45 * fs) / fs);
        const double k = 2.0 * fs;
        const double k2 = k * k;
        const double a0 = k2 + 2.0 * k * w + w * w;
        Biquad bq;
        bq.b0 = k2 / a0;
        bq.b1 = -2.0 * k2 / a0;
        bq.b2 = k2 / a0;
        bq.a1 = 2.0 * (w * w - k2) / a0;
        bq.a2 = (k2 - 2.0 * k * w + w * w) / a0;
        return bq;
    };

    auto makeTwoRealPoleHp = [&](double fAHz, double fBHz) -> Biquad {
        const double wA = 2.0 * fs * std::tan(kPi * std::min(fAHz, 0.45 * fs) / fs);
        const double wB = 2.0 * fs * std::tan(kPi * std::min(fBHz, 0.45 * fs) / fs);
        const double k = 2.0 * fs;
        const double k2 = k * k;
        const double a0 = k2 + k * (wA + wB) + wA * wB;
        Biquad bq;
        bq.b0 = k2 / a0;
        bq.b1 = -2.0 * k2 / a0;
        bq.b2 = k2 / a0;
        bq.a1 = (2.0 * wA * wB - 2.0 * k2) / a0;
        bq.a2 = (k2 - k * (wA + wB) + wA * wB) / a0;
        return bq;
    };

    auto makeDoublePoleLp = [&](double fPoleHz) -> Biquad {
        const double w = 2.0 * fs * std::tan(kPi * std::min(fPoleHz, 0.46 * fs) / fs);
        const double k = 2.0 * fs;
        const double k2 = k * k;
        const double w2 = w * w;
        const double a0 = k2 + 2.0 * k * w + w2;
        Biquad bq;
        bq.b0 = w2 / a0;
        bq.b1 = 2.0 * w2 / a0;
        bq.b2 = w2 / a0;
        bq.a1 = 2.0 * (w2 - k2) / a0;
        bq.a2 = (k2 - 2.0 * k * w + w2) / a0;
        return bq;
    };

    auto biquadGainAt1kHz = [&](const Biquad& bq) -> double {
        const double omega = 2.0 * kPi * 1000.0 / fs;
        const std::complex<double> z1 = std::polar(1.0, -omega);
        const std::complex<double> z2 = std::polar(1.0, -2.0 * omega);
        const std::complex<double> num = bq.b0 + bq.b1 * z1 + bq.b2 * z2;
        const std::complex<double> den = 1.0 + bq.a1 * z1 + bq.a2 * z2;
        return std::abs(num / den);
    };

    // C-Weighting: f1 double-pole HP + f4 double-pole LP, normalized to exact 0.00 dB @ 1 kHz
    cFilter_[0] = makeDoublePoleHp(20.598997);
    cFilter_[1] = makeDoublePoleLp(12194.217);
    const double gainC1k = biquadGainAt1kHz(cFilter_[0]) * biquadGainAt1kHz(cFilter_[1]);
    if (gainC1k > 1e-9) {
        const double normC = 1.0 / gainC1k;
        cFilter_[0].b0 *= normC;
        cFilter_[0].b1 *= normC;
        cFilter_[0].b2 *= normC;
    }

    // A-Weighting: f1 double-pole HP + (f2, f3) 2-pole HP + f4 double-pole LP, normalized to 0.00 dB @ 1 kHz
    aFilter_[0] = makeDoublePoleHp(20.598997);
    aFilter_[1] = makeTwoRealPoleHp(107.65265, 737.86223);
    aFilter_[2] = makeDoublePoleLp(12194.217);
    const double gainA1k = biquadGainAt1kHz(aFilter_[0])
                         * biquadGainAt1kHz(aFilter_[1])
                         * biquadGainAt1kHz(aFilter_[2]);
    if (gainA1k > 1e-9) {
        const double normA = 1.0 / gainA1k;
        aFilter_[0].b0 *= normA;
        aFilter_[0].b1 *= normA;
        aFilter_[0].b2 *= normA;
    }
}

void SplMeter::process(const float* samples, std::size_t count) noexcept {
    if (!samples || count == 0 || bucketEnergyA_.empty()) return;

    const double oneMinusFast = 1.0 - alphaFast_;
    const double oneMinusSlow = 1.0 - alphaSlow_;

    for (std::size_t i = 0; i < count; ++i) {
        const double z = static_cast<double>(samples[i]);
        const double c = cFilter_[1].step(cFilter_[0].step(z));
        const double a = aFilter_[2].step(aFilter_[1].step(aFilter_[0].step(z)));

        const double pZ = z * z;
        const double pC = c * c;
        const double pA = a * a;

        fastPowZ_ = alphaFast_ * fastPowZ_ + oneMinusFast * pZ;
        slowPowZ_ = alphaSlow_ * slowPowZ_ + oneMinusSlow * pZ;
        fastPowC_ = alphaFast_ * fastPowC_ + oneMinusFast * pC;
        slowPowC_ = alphaSlow_ * slowPowC_ + oneMinusSlow * pC;
        fastPowA_ = alphaFast_ * fastPowA_ + oneMinusFast * pA;
        slowPowA_ = alphaSlow_ * slowPowA_ + oneMinusSlow * pA;

        peakHoldLinZ_ = std::max(std::abs(z), peakHoldLinZ_ * peakDecayPerSample_);
        peakHoldLinC_ = std::max(std::abs(c), peakHoldLinC_ * peakDecayPerSample_);

        secAccA_ += pA;
        secAccC_ += pC;
        secAccZ_ += pZ;
        if (++samplesInCurrentSec_ >= samplesPerSec_) {
            const double invN = 1.0 / static_cast<double>(samplesInCurrentSec_);
            bucketEnergyA_[bucketIdx_] = secAccA_ * invN;
            bucketEnergyC_[bucketIdx_] = secAccC_ * invN;
            bucketEnergyZ_[bucketIdx_] = secAccZ_ * invN;
            bucketIdx_ = (bucketIdx_ + 1) % kMaxLeqSeconds;
            if (validBuckets_ < kMaxLeqSeconds) ++validBuckets_;
            samplesInCurrentSec_ = 0;
            secAccA_ = secAccC_ = secAccZ_ = 0.0;
        }
    }

    // Compute rolling Leq over the requested window (including partial current second!)
    const std::size_t reqSec = static_cast<std::size_t>(
        std::clamp(leqWindowSec_.load(std::memory_order_relaxed), 1, static_cast<int>(kMaxLeqSeconds)));
    const std::size_t useBuckets = std::min(validBuckets_, reqSec);

    double totalWeight = 0.0;
    double sumLeqA = 0.0, sumLeqC = 0.0, sumLeqZ = 0.0;
    for (std::size_t b = 0; b < useBuckets; ++b) {
        const std::size_t idx = (bucketIdx_ + kMaxLeqSeconds - 1 - b) % kMaxLeqSeconds;
        sumLeqA += bucketEnergyA_[idx];
        sumLeqC += bucketEnergyC_[idx];
        sumLeqZ += bucketEnergyZ_[idx];
        totalWeight += 1.0;
    }
    if (samplesInCurrentSec_ > 0) {
        const double fracSec = static_cast<double>(samplesInCurrentSec_) / static_cast<double>(samplesPerSec_);
        sumLeqA += (secAccA_ / static_cast<double>(samplesPerSec_));
        sumLeqC += (secAccC_ / static_cast<double>(samplesPerSec_));
        sumLeqZ += (secAccZ_ / static_cast<double>(samplesPerSec_));
        totalWeight += fracSec;
    }

    if (totalWeight > 1e-6) {
        rawLeqADb_.store(powerToAes17Db(sumLeqA / totalWeight), std::memory_order_relaxed);
        rawLeqCDb_.store(powerToAes17Db(sumLeqC / totalWeight), std::memory_order_relaxed);
        rawLeqZDb_.store(powerToAes17Db(sumLeqZ / totalWeight), std::memory_order_relaxed);
    }

    rawFastADb_.store(powerToAes17Db(fastPowA_), std::memory_order_relaxed);
    rawSlowADb_.store(powerToAes17Db(slowPowA_), std::memory_order_relaxed);
    rawFastCDb_.store(powerToAes17Db(fastPowC_), std::memory_order_relaxed);
    rawSlowCDb_.store(powerToAes17Db(slowPowC_), std::memory_order_relaxed);
    rawFastZDb_.store(powerToAes17Db(fastPowZ_), std::memory_order_relaxed);
    rawSlowZDb_.store(powerToAes17Db(slowPowZ_), std::memory_order_relaxed);
    rawPeakCDb_.store(peakToDb(peakHoldLinC_), std::memory_order_relaxed);
    rawPeakZDb_.store(peakToDb(peakHoldLinZ_), std::memory_order_relaxed);
}

SplSnapshot SplMeter::snapshot() const noexcept {
    SplSnapshot snap;
    snap.calibrated = calibrated_.load(std::memory_order_relaxed);
    snap.calibrationOffsetDb = offsetDb_.load(std::memory_order_relaxed);
    snap.leqWindowSeconds = leqWindowSec_.load(std::memory_order_relaxed);

    const float add = snap.calibrated ? snap.calibrationOffsetDb : 0.0f;
    auto adj = [add](float raw) { return (raw <= -139.0f) ? -140.0f : (raw + add); };

    snap.fastA = adj(rawFastADb_.load(std::memory_order_relaxed));
    snap.slowA = adj(rawSlowADb_.load(std::memory_order_relaxed));
    snap.fastC = adj(rawFastCDb_.load(std::memory_order_relaxed));
    snap.slowC = adj(rawSlowCDb_.load(std::memory_order_relaxed));
    snap.fastZ = adj(rawFastZDb_.load(std::memory_order_relaxed));
    snap.slowZ = adj(rawSlowZDb_.load(std::memory_order_relaxed));
    snap.peakC = adj(rawPeakCDb_.load(std::memory_order_relaxed));
    snap.peakZ = adj(rawPeakZDb_.load(std::memory_order_relaxed));
    snap.leqA  = adj(rawLeqADb_.load(std::memory_order_relaxed));
    snap.leqC  = adj(rawLeqCDb_.load(std::memory_order_relaxed));
    snap.leqZ  = adj(rawLeqZDb_.load(std::memory_order_relaxed));
    return snap;
}

float evaluateSplMetric(const SplSnapshot& snap, SplPrimaryMetric metric) noexcept {
    switch (metric) {
    case SplPrimaryMetric::FastA: return snap.fastA;
    case SplPrimaryMetric::SlowA: return snap.slowA;
    case SplPrimaryMetric::LeqA:  return snap.leqA;
    case SplPrimaryMetric::FastC: return snap.fastC;
    case SplPrimaryMetric::SlowC: return snap.slowC;
    case SplPrimaryMetric::LeqC:  return snap.leqC;
    case SplPrimaryMetric::FastZ: return snap.fastZ;
    case SplPrimaryMetric::PeakC: return snap.peakC;
    default: return snap.fastA;
    }
}

void SplAlarmSessionTracker::reset() noexcept {
    hasReading_ = false;
    currentDb_ = -140.0f;
    minDb_ = 200.0f;
    maxDb_ = -140.0f;
    maxPeakDb_ = -140.0f;
    cMinusADb_ = 0.0f;
    overWarn_ = false;
    overLimit_ = false;
    alarmLatched_ = false;
    exceedanceArmed_ = true;
    rearmCooldownSec_ = 0.0f;
    exceedanceCount_ = 0;
    secondsAboveLimit_ = 0.0f;
}

void SplAlarmSessionTracker::update(const SplSnapshot& snap,
                                    SplPrimaryMetric metric,
                                    float warnThreshold,
                                    float limitThreshold,
                                    float dtSec) noexcept {
    const float val = evaluateSplMetric(snap, metric);
    currentDb_ = val;
    const float effLimit = std::max(warnThreshold + 0.5f, limitThreshold);
    const float safeDt = std::clamp(dtSec, 0.0f, 1.0f);

    if (val <= -135.0f) {
        overWarn_ = false;
        overLimit_ = false;
        return;
    }

    hasReading_ = true;
    minDb_ = std::min(minDb_, val);
    maxDb_ = std::max(maxDb_, val);
    const float pk = std::max(snap.peakC, snap.peakZ);
    if (pk > -135.0f) {
        maxPeakDb_ = std::max(maxPeakDb_, pk);
    }
    if (snap.slowC > -135.0f && snap.slowA > -135.0f) {
        cMinusADb_ = snap.slowC - snap.slowA;
    }

    overWarn_ = (val >= warnThreshold);
    overLimit_ = (val >= effLimit);

    if (overLimit_) {
        alarmLatched_ = true;
        secondsAboveLimit_ += safeDt;
        rearmCooldownSec_ = 1.0f;
        if (exceedanceArmed_) {
            ++exceedanceCount_;
            exceedanceArmed_ = false;
        }
    } else if (!exceedanceArmed_ && val <= (effLimit - 1.0f)) {
        rearmCooldownSec_ -= safeDt;
        if (rearmCooldownSec_ <= 0.0f) {
            exceedanceArmed_ = true;
        }
    }
}

} // namespace pa::dsp
