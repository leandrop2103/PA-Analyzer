#include "pa_analyzer/dsp/PinkNoiseGenerator.hpp"

#include "pa_analyzer/dsp/BuiltInFFTEngine.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <numbers>

namespace pa::dsp {

namespace {
constexpr float kLimiterCeiling = 0.944060876f; // -0.5 dBFS
constexpr float kPinkScale = 0.11f;             // Normalizes Kellet sum to ~ -12 dBFS RMS before gain
constexpr double kTwoPi = 2.0 * std::numbers::pi_v<double>;
} // namespace

std::string_view generatorWaveformName(GeneratorWaveform wf) noexcept {
    switch (wf) {
    case GeneratorWaveform::PinkNoise:    return "Pink Noise";
    case GeneratorWaveform::PeriodicPink: return "P-Noise (Periódico)";
    case GeneratorWaveform::Sine:         return "Senoide (Sine)";
    case GeneratorWaveform::LogSweep:     return "Sweep Log (20Hz-20kHz)";
    }
    return "Pink Noise";
}

void PinkNoiseGenerator::prepare(double sampleRate, std::uint64_t seed, std::size_t periodicFftSize) {
    sampleRate_ = (sampleRate > 1000.0) ? sampleRate : 48000.0;
    rngState_ = (seed != 0) ? seed : 0x5EED1234ABCD9876ULL;

    b0_ = b1_ = b2_ = b3_ = b4_ = b5_ = b6_ = 0.0f;
    hpZ1_ = hpZ2_ = 0.0f;
    sinePhase_ = 0.0;
    sweepTimeSec_ = 0.0;
    sweepPhase_ = 0.0;
    currentSineHz_ = static_cast<double>(targetSineHz_.load(std::memory_order_relaxed));

    // 2nd-order Butterworth High-Pass at 15 Hz
    const double fc = 15.0;
    const double w0 = kTwoPi * fc / sampleRate_;
    const double cosW0 = std::cos(w0);
    const double sinW0 = std::sin(w0);
    const double alpha = sinW0 / std::numbers::sqrt2_v<double>;
    const double a0 = 1.0 + alpha;

    hpB0_ = static_cast<float>(((1.0 + cosW0) * 0.5) / a0);
    hpB1_ = static_cast<float>((-(1.0 + cosW0)) / a0);
    hpB2_ = static_cast<float>(((1.0 + cosW0) * 0.5) / a0);
    hpA1_ = static_cast<float>((-2.0 * cosW0) / a0);
    hpA2_ = static_cast<float>((1.0 - alpha) / a0);

    fadeStep_ = static_cast<float>(1.0 / (0.050 * sampleRate_));
    fadeLevel_ = 0.0f;

    gainSmoothCoeff_ = static_cast<float>(1.0 - std::exp(-1.0 / (0.015 * sampleRate_)));
    currentGainLin_ = std::pow(10.0f, targetGainDb_.load(std::memory_order_relaxed) / 20.0f);
    limiterEngaged_.store(false, std::memory_order_relaxed);

    buildPeriodicPinkTable(periodicFftSize, seed ^ 0x9E3779B97F4A7C15ULL);
}

void PinkNoiseGenerator::buildPeriodicPinkTable(std::size_t periodSamples, std::uint64_t seed) {
    const std::size_t n = std::clamp<std::size_t>(std::bit_ceil(periodSamples), 2048, 32768);
    const std::size_t bins = n / 2 + 1;

    BuiltInFFTEngine fft;
    fft.prepare(n);

    std::vector<std::complex<float>> spec(bins, std::complex<float>(0.0f, 0.0f));
    std::uint64_t st = (seed != 0) ? seed : 0xA5A5F0F012345678ULL;
    const double binW = sampleRate_ / static_cast<double>(n);

    for (std::size_t k = 1; k < bins - 1; ++k) {
        const double freq = static_cast<double>(k) * binW;
        if (freq < 18.0 || freq > std::min(20500.0, 0.47 * sampleRate_)) {
            continue;
        }
        // xorshift64* random phase in [0, 2*pi)
        st ^= st >> 12;
        st ^= st << 25;
        st ^= st >> 27;
        const double u = static_cast<double>((st * 2685821657736338717ULL) >> 11) * (1.0 / 9007199254740992.0);
        const double phase = kTwoPi * u;

        // Exact 1/sqrt(f) magnitude -> -3.0103 dB/octave power spectral density!
        const double mag = 1.0 / std::sqrt(freq);
        spec[k] = std::complex<float>(
            static_cast<float>(mag * std::cos(phase)),
            static_cast<float>(mag * std::sin(phase)));
    }

    periodicTable_.assign(n, 0.0f);
    fft.inverse(spec.data(), periodicTable_.data());

    // Normalize cleanly without hard-clipping so the exact 1/sqrt(f) spectrum
    // remains 100% distortion-free (crest-safe scaling to peak <= 0.90)
    double sumSq = 0.0;
    float maxPeak = 1e-9f;
    for (float s : periodicTable_) {
        sumSq += static_cast<double>(s) * static_cast<double>(s);
        maxPeak = std::max(maxPeak, std::abs(s));
    }
    const double rms = std::sqrt(sumSq / static_cast<double>(n));
    if (rms > 1e-12) {
        const float rmsScale = static_cast<float>(0.22 / rms);
        const float peakSafeScale = 0.90f / maxPeak;
        const float scale = std::min(rmsScale, peakSafeScale);
        for (float& s : periodicTable_) {
            s *= scale;
        }
    }
    periodicIdx_ = 0;
}

void PinkNoiseGenerator::setSineFrequencyHz(float hz) noexcept {
    targetSineHz_.store(std::clamp(hz, 20.0f, 20000.0f), std::memory_order_relaxed);
}

void PinkNoiseGenerator::setEnabled(bool enabled) noexcept {
    enabled_.store(enabled, std::memory_order_relaxed);
}

void PinkNoiseGenerator::setGainDb(float gainDb) noexcept {
    const float clamped = std::clamp(gainDb, kMinGainDb, kMaxGainDb);
    targetGainDb_.store(clamped, std::memory_order_relaxed);
}

float PinkNoiseGenerator::nextStochasticPink() noexcept {
    std::uint64_t x = rngState_;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    rngState_ = x;
    const std::uint64_t prod = x * 2685821657736338717ULL;
    const float white = static_cast<float>(static_cast<std::int64_t>(prod >> 40)) * (1.0f / 8388608.0f) - 0.5f;
    const float w = white * 2.0f;

    b0_ = 0.99886f * b0_ + w * 0.0555179f;
    b1_ = 0.99332f * b1_ + w * 0.0750759f;
    b2_ = 0.96900f * b2_ + w * 0.1538520f;
    b3_ = 0.86650f * b3_ + w * 0.3104856f;
    b4_ = 0.55000f * b4_ + w * 0.5329522f;
    b5_ = -0.7616f * b5_ - w * 0.0168980f;
    const float pinkRaw = (b0_ + b1_ + b2_ + b3_ + b4_ + b5_ + b6_ + w * 0.5362f) * kPinkScale;
    b6_ = w * 0.115926f;

    const float hpOut = hpB0_ * pinkRaw + hpZ1_;
    hpZ1_ = hpB1_ * pinkRaw - hpA1_ * hpOut + hpZ2_;
    hpZ2_ = hpB2_ * pinkRaw - hpA2_ * hpOut;
    return hpOut;
}

float PinkNoiseGenerator::nextSample() noexcept {
    float rawSource = 0.0f;
    const GeneratorWaveform wf = waveform_.load(std::memory_order_relaxed);

    switch (wf) {
    case GeneratorWaveform::PinkNoise:
        rawSource = nextStochasticPink();
        break;

    case GeneratorWaveform::PeriodicPink:
        if (!periodicTable_.empty()) {
            rawSource = periodicTable_[periodicIdx_];
            periodicIdx_ = (periodicIdx_ + 1) % periodicTable_.size();
        } else {
            rawSource = nextStochasticPink();
        }
        break;

    case GeneratorWaveform::Sine: {
        const double targetHz = static_cast<double>(targetSineHz_.load(std::memory_order_relaxed));
        currentSineHz_ += 0.002 * (targetHz - currentSineHz_);
        rawSource = static_cast<float>(std::sin(sinePhase_));
        sinePhase_ += kTwoPi * currentSineHz_ / sampleRate_;
        if (sinePhase_ >= kTwoPi) sinePhase_ -= kTwoPi;
        break;
    }

    case GeneratorWaveform::LogSweep: {
        // 4.0-second continuous logarithmic sweep from 20 Hz to 20 kHz
        constexpr double kDurationSec = 4.0;
        constexpr double kF0 = 20.0;
        constexpr double kF1 = 20000.0;
        const double progress = sweepTimeSec_ / kDurationSec;
        const double instFreq = std::min(0.47 * sampleRate_, kF0 * std::pow(kF1 / kF0, progress));
        // Short 25 ms edge taper at wrap-around to prevent sweep reset click
        double edgeEnv = 1.0;
        if (sweepTimeSec_ < 0.025) edgeEnv = sweepTimeSec_ / 0.025;
        else if (sweepTimeSec_ > kDurationSec - 0.025) edgeEnv = (kDurationSec - sweepTimeSec_) / 0.025;

        rawSource = static_cast<float>(std::sin(sweepPhase_) * edgeEnv);
        sweepPhase_ += kTwoPi * instFreq / sampleRate_;
        if (sweepPhase_ >= kTwoPi) sweepPhase_ -= kTwoPi;
        sweepTimeSec_ += 1.0 / sampleRate_;
        if (sweepTimeSec_ >= kDurationSec) {
            sweepTimeSec_ = 0.0;
            sweepPhase_ = 0.0;
        }
        break;
    }
    }

    // Smooth fade-in / fade-out envelope
    const float targetFade = enabled_.load(std::memory_order_relaxed) ? 1.0f : 0.0f;
    if (fadeLevel_ < targetFade) {
        fadeLevel_ = std::min(targetFade, fadeLevel_ + fadeStep_);
    } else if (fadeLevel_ > targetFade) {
        fadeLevel_ = std::max(targetFade, fadeLevel_ - fadeStep_);
    }

    // Smooth target gain
    const float targetLin = std::pow(10.0f, targetGainDb_.load(std::memory_order_relaxed) / 20.0f);
    currentGainLin_ += gainSmoothCoeff_ * (targetLin - currentGainLin_);

    float sample = rawSource * currentGainLin_ * fadeLevel_;

    if (sample > kLimiterCeiling) {
        sample = kLimiterCeiling;
        limiterEngaged_.store(true, std::memory_order_relaxed);
    } else if (sample < -kLimiterCeiling) {
        sample = -kLimiterCeiling;
        limiterEngaged_.store(true, std::memory_order_relaxed);
    }

    return sample;
}

void PinkNoiseGenerator::generateMono(float* out, std::size_t numFrames) noexcept {
    limiterEngaged_.store(false, std::memory_order_relaxed);
    for (std::size_t i = 0; i < numFrames; ++i) {
        out[i] = nextSample();
    }
}

void PinkNoiseGenerator::generateInterleaved(float* out, std::size_t numFrames, std::uint32_t channels) noexcept {
    limiterEngaged_.store(false, std::memory_order_relaxed);
    if (channels == 0) {
        return;
    }
    for (std::size_t i = 0; i < numFrames; ++i) {
        const float s = nextSample();
        const std::size_t base = i * channels;
        for (std::uint32_t ch = 0; ch < channels; ++ch) {
            out[base + ch] = s;
        }
    }
}

} // namespace pa::dsp
