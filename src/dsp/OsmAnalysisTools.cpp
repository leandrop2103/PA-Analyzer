#include "pa_analyzer/dsp/OsmAnalysisTools.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <numbers>

namespace pa::dsp {

namespace {

constexpr double kTwoPi = 2.0 * std::numbers::pi_v<double>;
constexpr double kDegToRad = std::numbers::pi_v<double> / 180.0;
constexpr double kRadToDeg = 180.0 / std::numbers::pi_v<double>;

struct BiquadCoeffs {
    double b0{1.0}, b1{0.0}, b2{0.0};
    double a1{0.0}, a2{0.0};
};

std::complex<double> evalBiquad(const BiquadCoeffs& c, double freqHz, double fs) noexcept {
    const double omega = kTwoPi * std::clamp(freqHz, 0.5, 0.499 * fs) / fs;
    const std::complex<double> z1 = std::polar(1.0, -omega);
    const std::complex<double> z2 = std::polar(1.0, -2.0 * omega);
    const std::complex<double> num = c.b0 + c.b1 * z1 + c.b2 * z2;
    const std::complex<double> den = 1.0 + c.a1 * z1 + c.a2 * z2;
    if (std::abs(den) < 1e-12) return {1.0, 0.0};
    return num / den;
}

BiquadCoeffs makePeaking(double fc, double gainDb, double q, double fs) noexcept {
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = kTwoPi * std::clamp(fc, 10.0, 0.48 * fs) / fs;
    const double alpha = std::sin(w0) / (2.0 * std::max(0.1, q));
    const double cosW0 = std::cos(w0);
    const double a0 = 1.0 + alpha / A;
    return {
        (1.0 + alpha * A) / a0,
        (-2.0 * cosW0) / a0,
        (1.0 - alpha * A) / a0,
        (-2.0 * cosW0) / a0,
        (1.0 - alpha / A) / a0
    };
}

BiquadCoeffs makeHighPass(double fc, double q, double fs) noexcept {
    const double w0 = kTwoPi * std::clamp(fc, 10.0, 0.48 * fs) / fs;
    const double cosW0 = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * std::max(0.1, q));
    const double a0 = 1.0 + alpha;
    return {
        ((1.0 + cosW0) * 0.5) / a0,
        (-(1.0 + cosW0)) / a0,
        ((1.0 + cosW0) * 0.5) / a0,
        (-2.0 * cosW0) / a0,
        (1.0 - alpha) / a0
    };
}

BiquadCoeffs makeLowPass(double fc, double q, double fs) noexcept {
    const double w0 = kTwoPi * std::clamp(fc, 10.0, 0.48 * fs) / fs;
    const double cosW0 = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * std::max(0.1, q));
    const double a0 = 1.0 + alpha;
    return {
        ((1.0 - cosW0) * 0.5) / a0,
        (1.0 - cosW0) / a0,
        ((1.0 - cosW0) * 0.5) / a0,
        (-2.0 * cosW0) / a0,
        (1.0 - alpha) / a0
    };
}

BiquadCoeffs makeLowShelf(double fc, double gainDb, double q, double fs) noexcept {
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = kTwoPi * std::clamp(fc, 10.0, 0.48 * fs) / fs;
    const double cosW0 = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * std::max(0.2, q));
    const double twoSqrtAAlpha = 2.0 * std::sqrt(A) * alpha;
    const double a0 = (A + 1.0) + (A - 1.0) * cosW0 + twoSqrtAAlpha;
    return {
        (A * ((A + 1.0) - (A - 1.0) * cosW0 + twoSqrtAAlpha)) / a0,
        (2.0 * A * ((A - 1.0) - (A + 1.0) * cosW0)) / a0,
        (A * ((A + 1.0) - (A - 1.0) * cosW0 - twoSqrtAAlpha)) / a0,
        (-2.0 * ((A - 1.0) + (A + 1.0) * cosW0)) / a0,
        ((A + 1.0) + (A - 1.0) * cosW0 - twoSqrtAAlpha) / a0
    };
}

BiquadCoeffs makeHighShelf(double fc, double gainDb, double q, double fs) noexcept {
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w0 = kTwoPi * std::clamp(fc, 10.0, 0.48 * fs) / fs;
    const double cosW0 = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * std::max(0.2, q));
    const double twoSqrtAAlpha = 2.0 * std::sqrt(A) * alpha;
    const double a0 = (A + 1.0) - (A - 1.0) * cosW0 + twoSqrtAAlpha;
    return {
        (A * ((A + 1.0) + (A - 1.0) * cosW0 + twoSqrtAAlpha)) / a0,
        (-2.0 * A * ((A - 1.0) + (A + 1.0) * cosW0)) / a0,
        (A * ((A + 1.0) + (A - 1.0) * cosW0 - twoSqrtAAlpha)) / a0,
        (2.0 * ((A - 1.0) - (A + 1.0) * cosW0)) / a0,
        ((A + 1.0) - (A - 1.0) * cosW0 - twoSqrtAAlpha) / a0
    };
}

std::complex<double> sampleComplexAtFreq(const TraceSpectrumData& tr, double freqHz) noexcept {
    const std::size_t n = tr.magnitudeDb.size();
    if (n < 2 || tr.binWidthHz <= 0.0) return {0.0, 0.0};

    const double idxF = std::clamp(freqHz / tr.binWidthHz, 0.0, static_cast<double>(n - 1));
    const auto i0 = static_cast<std::size_t>(std::floor(idxF));
    const std::size_t i1 = std::min(n - 1, i0 + 1);
    const double frac = idxF - static_cast<double>(i0);

    const double magDb = tr.magnitudeDb[i0] * (1.0 - frac) + tr.magnitudeDb[i1] * frac;
    const double magLin = (magDb <= -135.0) ? 0.0 : std::pow(10.0, magDb / 20.0);

    double phaseRad = 0.0;
    if (i1 < tr.phaseDeg.size()) {
        // Shortest-arc complex phase interpolation (never breaks across ±180° wrap!)
        const double p0 = tr.phaseDeg[i0] * kDegToRad;
        const double p1 = tr.phaseDeg[i1] * kDegToRad;
        const std::complex<double> u = std::polar(1.0 - frac, p0) + std::polar(frac, p1);
        phaseRad = std::arg(u);
    }
    return std::polar(magLin, phaseRad);
}

float sampleCoherenceAtFreq(const TraceSpectrumData& tr, double freqHz) noexcept {
    const std::size_t n = tr.coherence.size();
    if (n < 2 || tr.binWidthHz <= 0.0) return 1.0f;
    const double idxF = std::clamp(freqHz / tr.binWidthHz, 0.0, static_cast<double>(n - 1));
    const auto i0 = static_cast<std::size_t>(std::floor(idxF));
    const std::size_t i1 = std::min(n - 1, i0 + 1);
    const double frac = idxF - static_cast<double>(i0);
    return static_cast<float>(tr.coherence[i0] * (1.0 - frac) + tr.coherence[i1] * frac);
}

void writeLeU16(std::ofstream& out, std::uint16_t v) {
    const char b[2]{static_cast<char>(v & 0xFFu), static_cast<char>((v >> 8) & 0xFFu)};
    out.write(b, 2);
}

void writeLeU32(std::ofstream& out, std::uint32_t v) {
    const char b[4]{
        static_cast<char>(v & 0xFFu),
        static_cast<char>((v >> 8) & 0xFFu),
        static_cast<char>((v >> 16) & 0xFFu),
        static_cast<char>((v >> 24) & 0xFFu)
    };
    out.write(b, 4);
}

} // namespace

std::complex<double> evaluateVirtualFilterResponse(const VirtualFilterSpec& spec,
                                                   double freqHz,
                                                   double sampleRate) noexcept {
    const double fs = (sampleRate > 8000.0) ? sampleRate : 48000.0;
    const double fc = std::clamp(static_cast<double>(spec.freqHz), 15.0, 0.48 * fs);
    constexpr double kInvSqrt2 = 0.7071067811865475;

    switch (spec.type) {
    case VirtualFilterType::Off:
        return {1.0, 0.0};
    case VirtualFilterType::Peaking:
        if (std::abs(spec.gainDb) < 0.01f) return {1.0, 0.0};
        return evalBiquad(makePeaking(fc, spec.gainDb, spec.q, fs), freqHz, fs);
    case VirtualFilterType::HighPass12:
        return evalBiquad(makeHighPass(fc, kInvSqrt2, fs), freqHz, fs);
    case VirtualFilterType::HighPass24LR: {
        const auto s = evalBiquad(makeHighPass(fc, kInvSqrt2, fs), freqHz, fs);
        return s * s;
    }
    case VirtualFilterType::LowPass12:
        return evalBiquad(makeLowPass(fc, kInvSqrt2, fs), freqHz, fs);
    case VirtualFilterType::LowPass24LR: {
        const auto s = evalBiquad(makeLowPass(fc, kInvSqrt2, fs), freqHz, fs);
        return s * s;
    }
    case VirtualFilterType::LowShelf:
        if (std::abs(spec.gainDb) < 0.01f) return {1.0, 0.0};
        return evalBiquad(makeLowShelf(fc, spec.gainDb, spec.q, fs), freqHz, fs);
    case VirtualFilterType::HighShelf:
        if (std::abs(spec.gainDb) < 0.01f) return {1.0, 0.0};
        return evalBiquad(makeHighShelf(fc, spec.gainDb, spec.q, fs), freqHz, fs);
    default:
        return {1.0, 0.0};
    }
}

std::complex<double> evaluateFilterChainResponse(const std::vector<VirtualFilterSpec>& chain,
                                                 double freqHz,
                                                 double sampleRate) noexcept {
    std::complex<double> h{1.0, 0.0};
    for (const auto& f : chain) {
        h *= evaluateVirtualFilterResponse(f, freqHz, sampleRate);
    }
    return h;
}

TraceSpectrumData applyVirtualTransform(const TraceSpectrumData& input,
                                        const VirtualTraceTransform& transform,
                                        double sampleRate) {
    TraceSpectrumData out;
    const std::size_t n = input.magnitudeDb.size();
    out.binWidthHz = input.binWidthHz;
    out.magnitudeDb.resize(n, -140.0f);
    out.phaseDeg.resize(n, 0.0f);
    out.coherence = input.coherence;
    if (n == 0 || input.binWidthHz <= 0.0) return out;

    const double gainLin = std::pow(10.0, static_cast<double>(transform.gainDb) / 20.0);
    const double polSign = transform.invertPolarity ? -1.0 : 1.0;
    const double delaySec = static_cast<double>(transform.delayMs) * 0.001;

    for (std::size_t k = 0; k < n; ++k) {
        const double f = static_cast<double>(k) * input.binWidthHz;
        const std::complex<double> base = sampleComplexAtFreq(input, f);
        const std::complex<double> delayRot = std::polar(1.0, -kTwoPi * f * delaySec);
        const std::complex<double> eqResp = evaluateFilterChainResponse(transform.eqChain, f, sampleRate);

        const std::complex<double> res = base * (polSign * gainLin) * delayRot * eqResp;
        const double mag = std::abs(res);
        out.magnitudeDb[k] = (mag <= 1e-7) ? -140.0f : static_cast<float>(20.0 * std::log10(mag));
        out.phaseDeg[k] = static_cast<float>(std::arg(res) * kRadToDeg);
    }
    return out;
}

TraceSpectrumData computeVectorSumOrDiff(const TraceSpectrumData& traceA,
                                         const VirtualTraceTransform& txA,
                                         const TraceSpectrumData& traceB,
                                         const VirtualTraceTransform& txB,
                                         bool subtract,
                                         double sampleRate) {
    TraceSpectrumData out;
    const std::size_t n = traceA.magnitudeDb.size();
    out.binWidthHz = traceA.binWidthHz;
    out.magnitudeDb.resize(n, -140.0f);
    out.phaseDeg.resize(n, 0.0f);
    out.coherence.resize(n, 1.0f);
    if (n < 2 || traceA.binWidthHz <= 0.0) return out;

    const double gainA = std::pow(10.0, static_cast<double>(txA.gainDb) / 20.0) * (txA.invertPolarity ? -1.0 : 1.0);
    const double gainB = std::pow(10.0, static_cast<double>(txB.gainDb) / 20.0) * (txB.invertPolarity ? -1.0 : 1.0);
    const double dSecA = static_cast<double>(txA.delayMs) * 0.001;
    const double dSecB = static_cast<double>(txB.delayMs) * 0.001;
    const double signB = subtract ? -1.0 : 1.0;

    for (std::size_t k = 0; k < n; ++k) {
        const double f = static_cast<double>(k) * traceA.binWidthHz;
        const std::complex<double> a = sampleComplexAtFreq(traceA, f)
                                     * gainA
                                     * std::polar(1.0, -kTwoPi * f * dSecA)
                                     * evaluateFilterChainResponse(txA.eqChain, f, sampleRate);
        const std::complex<double> b = sampleComplexAtFreq(traceB, f)
                                     * gainB
                                     * std::polar(1.0, -kTwoPi * f * dSecB)
                                     * evaluateFilterChainResponse(txB.eqChain, f, sampleRate);

        const std::complex<double> combined = a + signB * b;
        const double mag = std::abs(combined);
        out.magnitudeDb[k] = (mag <= 1e-7) ? -140.0f : static_cast<float>(20.0 * std::log10(mag));
        out.phaseDeg[k] = static_cast<float>(std::arg(combined) * kRadToDeg);

        const float cohA = sampleCoherenceAtFreq(traceA, f);
        const float cohB = sampleCoherenceAtFreq(traceB, f);
        out.coherence[k] = std::min(cohA, cohB);
    }
    return out;
}

std::vector<float> computeGroupDelayMs(const float* wrappedPhaseDeg,
                                       std::size_t numBins,
                                       double binWidthHz,
                                       int smoothRadiusBins) {
    std::vector<float> gd(numBins, 0.0f);
    if (!wrappedPhaseDeg || numBins < 3 || binWidthHz <= 0.0) {
        return gd;
    }

    // 1. Unwrap phase in radians
    std::vector<double> unwrapped(numBins, 0.0);
    unwrapped[0] = static_cast<double>(wrappedPhaseDeg[0]) * kDegToRad;
    for (std::size_t k = 1; k < numBins; ++k) {
        double delta = static_cast<double>(wrappedPhaseDeg[k] - wrappedPhaseDeg[k - 1]) * kDegToRad;
        while (delta > std::numbers::pi_v<double>)  delta -= kTwoPi;
        while (delta < -std::numbers::pi_v<double>) delta += kTwoPi;
        unwrapped[k] = unwrapped[k - 1] + delta;
    }

    // 2. Central finite difference: tau_g = -(1 / 2pi) * (dPhi / dFreq) * 1000 ms
    std::vector<float> raw(numBins, 0.0f);
    for (std::size_t k = 1; k + 1 < numBins; ++k) {
        const double dPhi = unwrapped[k + 1] - unwrapped[k - 1];
        const double dF = 2.0 * binWidthHz;
        const double delayMs = -(dPhi / (kTwoPi * dF)) * 1000.0;
        raw[k] = static_cast<float>(std::clamp(delayMs, -50.0, 150.0));
    }
    raw[0] = raw[1];
    raw[numBins - 1] = raw[numBins - 2];

    if (smoothRadiusBins <= 0) {
        return raw;
    }

    const int r = std::clamp(smoothRadiusBins, 1, 16);
    for (std::size_t k = 0; k < numBins; ++k) {
        const std::size_t lo = (k > static_cast<std::size_t>(r)) ? (k - static_cast<std::size_t>(r)) : 0;
        const std::size_t hi = std::min(numBins - 1, k + static_cast<std::size_t>(r));
        double sum = 0.0;
        for (std::size_t i = lo; i <= hi; ++i) sum += raw[i];
        gd[k] = static_cast<float>(sum / static_cast<double>(hi - lo + 1));
    }
    return gd;
}

std::vector<float> computeEtcDb(const float* irLinear, std::size_t length, float floorDb) {
    std::vector<float> etc(length, floorDb);
    if (!irLinear || length == 0) return etc;

    float maxAbs = 0.0f;
    for (std::size_t i = 0; i < length; ++i) {
        maxAbs = std::max(maxAbs, std::abs(irLinear[i]));
    }
    if (maxAbs <= 1e-9f) return etc;

    for (std::size_t i = 0; i < length; ++i) {
        const float norm = std::abs(irLinear[i]) / maxAbs;
        const float db = (norm <= 1e-6f) ? floorDb : (20.0f * std::log10(norm));
        etc[i] = std::max(floorDb, db);
    }
    return etc;
}

bool exportIrWav(const std::string& filePath,
                 const float* irSamples,
                 std::size_t numSamples,
                 std::uint32_t sampleRate) {
    if (!irSamples || numSamples == 0 || sampleRate < 8000) return false;

    std::ofstream out(filePath, std::ios::binary | std::ios::trunc);
    if (!out) return false;

    float maxAbs = 0.0f;
    for (std::size_t i = 0; i < numSamples; ++i) {
        maxAbs = std::max(maxAbs, std::abs(irSamples[i]));
    }
    const float scale = (maxAbs > 1e-7f) ? (0.95f / maxAbs) : 1.0f;

    const auto dataBytes = static_cast<std::uint32_t>(numSamples * 2);
    const std::uint32_t riffSize = 36u + dataBytes;

    out.write("RIFF", 4);
    writeLeU32(out, riffSize);
    out.write("WAVE", 4);

    out.write("fmt ", 4);
    writeLeU32(out, 16u);
    writeLeU16(out, 1u); // PCM
    writeLeU16(out, 1u); // Mono
    writeLeU32(out, sampleRate);
    writeLeU32(out, sampleRate * 2u);
    writeLeU16(out, 2u); // Block align
    writeLeU16(out, 16u); // 16-bit

    out.write("data", 4);
    writeLeU32(out, dataBytes);

    for (std::size_t i = 0; i < numSamples; ++i) {
        const float clamped = std::clamp(irSamples[i] * scale, -1.0f, 1.0f);
        const auto pcm = static_cast<std::int16_t>(std::llround(clamped * 32767.0f));
        writeLeU16(out, static_cast<std::uint16_t>(pcm));
    }
    out.flush();
    return out.good();
}

} // namespace pa::dsp
