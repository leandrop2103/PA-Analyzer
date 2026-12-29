#include "pa_analyzer/audio/AudioDeviceManager.hpp"
#include "pa_analyzer/core/HotSwapUpdater.hpp"
#include "pa_analyzer/core/I18n.hpp"
#include "pa_analyzer/core/LockFreeRingBuffer.hpp"
#include "pa_analyzer/core/TraceManager.hpp"
#include "pa_analyzer/core/TripleBuffer.hpp"
#include "pa_analyzer/core/Version.hpp"
#include "pa_analyzer/dsp/AgcDetector.hpp"
#include "pa_analyzer/dsp/BuiltInFFTEngine.hpp"
#include "pa_analyzer/dsp/FFTAnalyzer.hpp"
#include "pa_analyzer/dsp/FractionalOctave.hpp"
#include "pa_analyzer/dsp/OsmAnalysisTools.hpp"
#include "pa_analyzer/dsp/PaAlignmentTools.hpp"
#include "pa_analyzer/dsp/PeakHold.hpp"
#include "pa_analyzer/dsp/PinkNoiseGenerator.hpp"
#include "pa_analyzer/dsp/SplMeter.hpp"
#include "pa_analyzer/dsp/TransferFunctionAnalyzer.hpp"
#include "pa_analyzer/dsp/WindowFunctions.hpp"
#include "pa_analyzer/dsp/filters/WeightingCurves.hpp"
#include "pa_analyzer/ui/ChartBoxZoom.hpp"
#include "pa_analyzer/ui/ChartRulerGuides.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <numbers>
#include <string>
#include <vector>

namespace {

int gFailures = 0;

void check(bool condition, const std::string& name, const std::string& detail = {}) {
    if (condition) {
        std::cout << "[PASS] " << name;
        if (!detail.empty()) std::cout << " (" << detail << ")";
        std::cout << "\n";
    } else {
        ++gFailures;
        std::cerr << "[FAIL] " << name;
        if (!detail.empty()) std::cerr << " (" << detail << ")";
        std::cerr << "\n";
    }
}

void testRingBuffer() {
    pa::core::LockFreeRingBuffer<float> rb(64);
    check(rb.capacity() == 64, "RingBuffer capacity power-of-2");

    std::vector<float> in(40), out(40);
    for (std::size_t i = 0; i < in.size(); ++i) in[i] = static_cast<float>(i + 1);

    check(rb.push(in.data(), in.size()) == 40, "RingBuffer initial push");
    check(rb.availableRead() == 40, "RingBuffer availableRead");
    check(rb.pop(out.data(), 25) == 25, "RingBuffer partial pop");

    std::vector<float> in2(45);
    for (std::size_t i = 0; i < in2.size(); ++i) in2[i] = static_cast<float>(i + 1);
    check(rb.push(in2.data(), in2.size()) == 45, "RingBuffer wrap-around push");
    std::vector<float> rest(60);
    check(rb.pop(rest.data(), 60) == 60, "RingBuffer wrap-around pop");
    check(std::abs(rest[0] - 26.0f) < 1e-6f && std::abs(rest[14] - 40.0f) < 1e-6f
              && std::abs(rest[15] - 1.0f) < 1e-6f && std::abs(rest[59] - 45.0f) < 1e-6f,
          "RingBuffer data integrity across wrap");
}

void testTripleBuffer() {
    pa::core::TripleBuffer<int> tb;
    check(!tb.consumeLatest(), "TripleBuffer starts empty");

    tb.writeBuffer() = 42;
    tb.publish();
    tb.writeBuffer() = 99;
    tb.publish();

    check(tb.consumeLatest(), "TripleBuffer consumes published");
    check(tb.readBuffer() == 99, "TripleBuffer keeps newest frame");
    check(!tb.consumeLatest(), "TripleBuffer no duplicate consume");
}

void testWindows() {
    constexpr std::size_t N = 4096;
    const auto hann = pa::dsp::generateWindow(pa::dsp::WindowType::Hann, N);
    const auto hamming = pa::dsp::generateWindow(pa::dsp::WindowType::Hamming, N);
    const auto bh = pa::dsp::generateWindow(pa::dsp::WindowType::BlackmanHarris, N);

    check(std::abs(hann.coherentGain - 0.5) < 1e-3, "Hann coherent gain == 0.5",
          std::to_string(hann.coherentGain));
    check(std::abs(hamming.coherentGain - 0.54) < 1e-3, "Hamming coherent gain == 0.54",
          std::to_string(hamming.coherentGain));
    check(std::abs(bh.coherentGain - 0.35875) < 1e-3, "Blackman-Harris coherent gain == 0.35875",
          std::to_string(bh.coherentGain));
}

void testIfftRoundTrip() {
    constexpr std::size_t N = 2048;
    pa::dsp::BuiltInFFTEngine fft;
    fft.prepare(N);

    std::vector<float> orig(N), recon(N);
    for (std::size_t i = 0; i < N; ++i) {
        orig[i] = 0.6f * std::sin(2.0f * 3.14159265f * 17.0f * static_cast<float>(i) / N)
                - 0.25f * std::cos(2.0f * 3.14159265f * 211.0f * static_cast<float>(i) / N);
    }
    std::vector<std::complex<float>> spec(N / 2 + 1);
    fft.forward(orig.data(), spec.data());
    fft.inverse(spec.data(), recon.data());

    float maxErr = 0.0f;
    for (std::size_t i = 0; i < N; ++i) {
        maxErr = std::max(maxErr, std::abs(orig[i] - recon[i]));
    }
    check(maxErr < 1e-4f, "IFFT exact reconstruction round-trip", "maxErr=" + std::to_string(maxErr));
}

void testSineAccuracy(double freqHz, double sampleRate, std::size_t fftSize, pa::dsp::WindowType win) {
    pa::dsp::FFTAnalyzer analyzer;
    analyzer.prepare(fftSize, sampleRate, win);
    analyzer.setAveragingTimeMs(0.0f);

    const double binW = sampleRate / static_cast<double>(fftSize);
    const double exactFreq = std::round(freqHz / binW) * binW;

    std::vector<float> signal(fftSize);
    constexpr double kTwoPi = 2.0 * std::numbers::pi_v<double>;
    for (std::size_t n = 0; n < fftSize; ++n) {
        signal[n] = static_cast<float>(std::sin(kTwoPi * exactFreq * static_cast<double>(n) / sampleRate));
    }

    pa::dsp::SpectrumFrame frame;
    analyzer.analyzeBlock(signal.data(), signal.size(), frame, 0.016f);

    const double freqErr = std::abs(frame.dominantFreqHz - exactFreq);
    const double dbErr = std::abs(frame.dominantLevelDb - 0.0f);

    const std::string label = "FFT Sine " + std::to_string(static_cast<int>(freqHz)) + " Hz ("
                            + std::to_string(fftSize) + " pts, "
                            + std::string(pa::dsp::windowTypeName(win)) + ")";
    const std::string detail = "meas=" + std::to_string(frame.dominantFreqHz) + " Hz, "
                             + std::to_string(frame.dominantLevelDb) + " dBFS";
    check(freqErr < 0.5 && dbErr < 0.1, label, detail);
}

void testFractionalOctaveRta() {
    // 1. 1 kHz 0 dBFS sine must read ~0.0 dBFS in the 1 kHz 1/3-octave RTA bar!
    constexpr double fs = 48000.0;
    constexpr std::size_t N = 4096;
    pa::dsp::FFTAnalyzer analyzer;
    analyzer.prepare(N, fs, pa::dsp::WindowType::Hann);
    analyzer.setAveragingTimeMs(0.0f);

    const double binW = fs / static_cast<double>(N);
    const double exact1k = std::round(1000.0 / binW) * binW;
    std::vector<float> sine(N);
    for (std::size_t n = 0; n < N; ++n) {
        sine[n] = static_cast<float>(std::sin(2.0 * std::numbers::pi_v<double> * exact1k * static_cast<double>(n) / fs));
    }
    pa::dsp::SpectrumFrame frame;
    analyzer.analyzeBlock(sine.data(), N, frame, 0.016f);

    auto bands3 = pa::dsp::buildIsoOctaveBands(3);
    check(bands3.size() == 31, "ISO 1/3-octave RTA builds 31 bands");
    pa::dsp::computeOctaveBandsFromDb(frame.currentDb.data(), frame.peakHoldDb.data(),
                                      frame.numBins, frame.binWidthHz, frame.enbwBins, bands3);

    // Band 17 is 1000 Hz
    check(std::abs(bands3[17].levelDb - 0.0f) < 0.15f,
          "1/3-Octave RTA 1 kHz full-scale sine reads 0.0 dBFS",
          std::to_string(bands3[17].levelDb) + " dBFS");

    // 2. Periodic Pink Noise (P-Noise) synchronized to FFT size has zero leakage
    // under a Rectangular window (exact 1/sqrt(f) bins -> flat 1/1-octave RTA in 1 frame!)
    pa::dsp::FFTAnalyzer rectAnalyzer;
    rectAnalyzer.prepare(N, fs, pa::dsp::WindowType::Rectangular);
    rectAnalyzer.setAveragingTimeMs(0.0f);

    pa::dsp::PinkNoiseGenerator pgen;
    pgen.prepare(fs, 0xABCDEF1234567890ULL, N);
    pgen.setWaveform(pa::dsp::GeneratorWaveform::PeriodicPink);
    pgen.setGainDb(-6.0f);
    pgen.setEnabled(true);

    std::vector<float> warmup(N * 2);
    pgen.generateMono(warmup.data(), warmup.size()); // finish 50ms fade-in

    std::vector<float> pblock(N);
    pgen.generateMono(pblock.data(), N);
    rectAnalyzer.analyzeBlock(pblock.data(), N, frame, 0.016f);

    auto bands1 = pa::dsp::buildIsoOctaveBands(1);
    pa::dsp::computeOctaveBandsFromDb(frame.currentDb.data(), frame.peakHoldDb.data(),
                                      frame.numBins, frame.binWidthHz, frame.enbwBins, bands1);
    float minB = 100.0f, maxB = -200.0f;
    for (std::size_t idx = 3; idx <= 8; ++idx) {
        minB = std::min(minB, bands1[idx].levelDb);
        maxB = std::max(maxB, bands1[idx].levelDb);
    }
    check((maxB - minB) < 0.25f,
          "Periodic P-Noise reads flat across 1/1-octave RTA in 1 frame",
          "span=" + std::to_string(maxB - minB) + " dB");
}

void testTracesAndSpatialAverage() {
    pa::core::TraceManager tm;
    pa::dsp::SpectrumFrame f1{}, f2{};
    f1.numBins = f2.numBins = 256;
    f1.binWidthHz = f2.binWidthHz = 20.0;
    f1.currentDb.fill(0.0f);   // Power = 1.0
    f2.currentDb.fill(-6.0206f); // Power = 0.25

    tm.captureRtaTrace(f1, "Posicao 1");
    tm.captureRtaTrace(f2, "Posicao 2");
    check(tm.createSpatialAverage(false), "TraceManager creates Spatial Average");
    // True linear power average: 10*log10((1.0 + 0.25)/2) = 10*log10(0.625) = -2.0412 dB
    const float avgVal = tm.traces().back().magnitudeDb[10];
    check(std::abs(avgVal - (-2.0412f)) < 0.05f,
          "Spatial Average uses true linear power domain (not naive dB mean)",
          std::to_string(avgVal) + " dB");

    // CSV round-trip
    const std::string csvPath = (std::filesystem::temp_directory_path() / "pa_test_trace.csv").string();
    check(pa::core::TraceManager::exportTraceCsv(csvPath, tm.traces().back()), "Trace CSV export");
    check(tm.importTraceCsv(csvPath), "Trace CSV import");
    std::error_code ec;
    std::filesystem::remove(csvPath, ec);
}

void testTransferFunctionAndDelayFinder() {
    constexpr double fs = 48000.0;
    constexpr std::size_t N = 4096;
    constexpr int kDelaySamples = 144; // 144 / 48000 = exact 3.000 ms (1.0296 m), polarity inverted, -6.02 dB

    pa::dsp::TransferFunctionAnalyzer tf;
    tf.prepare(N, fs, pa::dsp::WindowType::Hann);
    tf.setAveragingTimeMs(150.0f);

    pa::dsp::PinkNoiseGenerator gen;
    gen.prepare(fs, 0x777788889999AAAAULL, N);
    gen.setGainDb(-6.0f);
    gen.setEnabled(true);

    // Generate 24,000 samples of continuous reference x[n] and delayed inverted y[n] = -0.5 * x[n - 144]
    constexpr std::size_t kTotal = 28000;
    std::vector<float> ref(kTotal), meas(kTotal, 0.0f);
    gen.generateMono(ref.data(), kTotal);
    for (std::size_t i = kDelaySamples; i < kTotal; ++i) {
        meas[i] = -0.5f * ref[i - kDelaySamples];
    }

    pa::dsp::TransferFunctionFrame out{};
    constexpr std::size_t kHop = 1024;
    for (std::size_t pos = 4096; pos + kHop <= kTotal; pos += kHop) {
        tf.pushStereoSamples(meas.data() + pos, ref.data() + pos, kHop);
        tf.analyze(out, static_cast<float>(kHop / fs), 12);
    }

    check(out.delayEstimate.valid, "TF GCC-PHAT Delay Finder locks valid peak",
          "confidence=" + std::to_string(out.delayEstimate.confidence));
    check(std::abs(out.delayEstimate.totalDelayMs - 3.000f) < 0.05f,
          "TF Delay Finder measures 3.00 ms delay accurately",
          std::to_string(out.delayEstimate.totalDelayMs) + " ms (" + std::to_string(out.delayEstimate.distanceMeters) + " m)");
    check(out.delayEstimate.polarityInverted, "TF Delay Finder detects -180 deg polarity inversion");

    // Now apply Auto Delay Compensation and verify Magnitude = -6.02 dB, Coherence > 0.98, Phase ~= +-180 deg!
    const auto locked = tf.findAndApplyAutoDelay();
    check(locked.valid && std::abs(tf.referenceDelayMs() - 3.000f) < 0.05f,
          "TF Auto Delay applies 3.00 ms reference compensation");

    for (std::size_t pos = 8192; pos + kHop <= kTotal; pos += kHop) {
        tf.pushStereoSamples(meas.data() + pos, ref.data() + pos, kHop);
        tf.analyze(out, static_cast<float>(kHop / fs), 12);
    }

    const std::size_t bin1k = static_cast<std::size_t>(std::llround(1000.0 / out.binWidthHz));
    const float mag1k = out.magnitudeDb[bin1k];
    const float coh1k = out.coherence[bin1k];
    const float absPhase1k = std::abs(out.phaseDeg[bin1k]);

    check(std::abs(mag1k - (-6.02f)) < 0.35f, "TF H1 Magnitude @ 1 kHz == -6.02 dB", std::to_string(mag1k) + " dB");
    check(coh1k > 0.97f, "TF Coherence @ 1 kHz > 97%", std::to_string(coh1k * 100.0f) + "%");
    check(absPhase1k > 172.0f, "TF Compensated Phase @ 1 kHz ~= 180 deg (inverted polarity)",
          std::to_string(out.phaseDeg[bin1k]) + " deg");
}

void testSplAndLeqMeter() {
    constexpr double fs = 48000.0;
    pa::dsp::SplMeter meter;
    meter.prepare(fs);

    // 1. Feed 3 seconds of -20.0 dBFS peak (amplitude = 0.1) 1 kHz sine
    const std::size_t len = static_cast<std::size_t>(fs * 3);
    std::vector<float> tone1k(len);
    for (std::size_t i = 0; i < len; ++i) {
        tone1k[i] = 0.1f * static_cast<float>(std::sin(2.0 * std::numbers::pi_v<double> * 1000.0 * static_cast<double>(i) / fs));
    }
    meter.process(tone1k.data(), tone1k.size());

    const auto snapUncal = meter.snapshot();
    check(!snapUncal.calibrated, "SplMeter defaults to uncalibrated dBFS");
    check(std::abs(snapUncal.leqA - (-20.0f)) < 0.25f && std::abs(snapUncal.fastZ - (-20.0f)) < 0.25f,
          "SplMeter 1 kHz -20 dBFS tone reads -20.0 dBFS on LAeq & Fast Z",
          "LAeq=" + std::to_string(snapUncal.leqA) + ", LZ=" + std::to_string(snapUncal.fastZ));

    // 2. Calibrate to 94.0 dB SPL @ -20.0 dBFS (offset = +114.0 dB) -> must read 94.0 dB SPL!
    meter.setCalibration(true, 114.0f);
    const auto snapCal = meter.snapshot();
    check(snapCal.calibrated && std::abs(snapCal.leqA - 94.0f) < 0.25f,
          "SplMeter calibrated 94.0 dB SPL @ 1 kHz",
          "LAeq=" + std::to_string(snapCal.leqA) + " dB SPL");

    // 3. Verify IEC 61672 A-weighting attenuation at 100 Hz (-19.1 dB +/- 0.5 dB)
    meter.reset();
    meter.setCalibration(false, 0.0f);
    std::vector<float> tone100(len);
    for (std::size_t i = 0; i < len; ++i) {
        tone100[i] = 0.1f * static_cast<float>(std::sin(2.0 * std::numbers::pi_v<double> * 100.0 * static_cast<double>(i) / fs));
    }
    meter.process(tone100.data(), tone100.size());
    const auto snap100 = meter.snapshot();
    const float diffAZ = snap100.fastA - snap100.fastZ;
    check(std::abs(diffAZ - (-19.14f)) < 0.45f,
          "SplMeter time-domain IIR A-weighting @ 100 Hz == -19.1 dB (IEC 61672 Class 1)",
          std::to_string(diffAZ) + " dB");

    // 4. Verify Decibel Meter Session Stats, C-A Balance & User-Defined Alarm Limit + Hysteresis
    pa::dsp::SplAlarmSessionTracker tracker;
    pa::dsp::SplSnapshot sim{};
    sim.calibrated = true;
    sim.fastA = 88.0f;
    sim.slowA = 87.5f;
    sim.slowC = 97.5f; // C - A = +10.0 dB
    sim.peakC = 99.0f;
    tracker.update(sim, pa::dsp::SplPrimaryMetric::FastA, 92.0f, 96.0f, 0.5f);
    check(tracker.hasValidReading()
          && !tracker.isWarningActive()
          && !tracker.isLimitExceededNow()
          && tracker.exceedanceCount() == 0
          && std::abs(tracker.cMinusADb() - 10.0f) < 0.05f,
          "DecibelMeter tracker below user limit: 0 alarm & C-A == +10.0 dB");

    // Cross user-defined limit (96.0 dB) for 2 x 0.5s ticks -> must trigger alarm & count as 1 exceedance!
    sim.fastA = 98.5f;
    tracker.update(sim, pa::dsp::SplPrimaryMetric::FastA, 92.0f, 96.0f, 0.5f);
    tracker.update(sim, pa::dsp::SplPrimaryMetric::FastA, 92.0f, 96.0f, 0.5f);
    check(tracker.isLimitExceededNow()
          && tracker.isAlarmLatched()
          && tracker.exceedanceCount() == 1
          && std::abs(tracker.secondsAboveLimit() - 1.0f) < 0.05f
          && std::abs(tracker.minDb() - 88.0f) < 0.05f
          && std::abs(tracker.maxDb() - 98.5f) < 0.05f,
          "DecibelMeter triggers alarm at user-defined limit with single-event hysteresis");

    // Drop well below limit for >1.0s to re-arm hysteresis, then spike again -> exceedanceCount becomes 2!
    sim.fastA = 90.0f;
    tracker.update(sim, pa::dsp::SplPrimaryMetric::FastA, 92.0f, 96.0f, 0.6f);
    tracker.update(sim, pa::dsp::SplPrimaryMetric::FastA, 92.0f, 96.0f, 0.6f);
    sim.fastA = 97.0f;
    tracker.update(sim, pa::dsp::SplPrimaryMetric::FastA, 92.0f, 96.0f, 0.25f);
    check(tracker.exceedanceCount() == 2 && tracker.isLimitExceededNow(),
          "DecibelMeter re-arms after cooldown and counts second limit exceedance");

    tracker.reset();
    check(!tracker.hasValidReading() && !tracker.isAlarmLatched() && tracker.exceedanceCount() == 0,
          "DecibelMeter reset clears MIN/MAX, alarm latch, and exceedance counter");
}

void testPeakHold() {
    pa::dsp::PeakHold ph;
    ph.prepare(4, -140.0f);

    ph.setMode(pa::dsp::PeakHoldMode::Infinite);
    const float a[4]{-20.0f, -10.0f, -30.0f, -40.0f};
    const float b[4]{-50.0f, -50.0f, -50.0f, -50.0f};
    ph.update(a, 4, 0.1f);
    ph.update(b, 4, 1.0f);
    check(std::abs(ph.values()[1] - (-10.0f)) < 1e-4f, "PeakHold infinite retains max");

    ph.reset();
    check(ph.values()[1] <= -139.0f, "PeakHold reset clears values");

    ph.setMode(pa::dsp::PeakHoldMode::Decay);
    ph.setHoldTimeSeconds(1.0f);
    ph.setDecayDbPerSec(10.0f);
    ph.update(a, 4, 0.016f);
    ph.update(b, 4, 0.5f);
    check(std::abs(ph.values()[1] - (-10.0f)) < 1e-4f, "PeakHold decay holds during holdTime");
    ph.update(b, 4, 0.6f);
    ph.update(b, 4, 1.0f);
    check(std::abs(ph.values()[1] - (-20.0f)) < 0.2f, "PeakHold decay drops at configured dB/s",
          std::to_string(ph.values()[1]));
}

void testPinkNoiseSlopeAndWaveforms() {
    constexpr double kSampleRate = 48000.0;
    constexpr std::size_t kFftSize = 4096;
    constexpr int kBlocks = 120;

    pa::dsp::PinkNoiseGenerator gen;
    gen.prepare(kSampleRate, 0x123456789ABCDEF0ULL, kFftSize);
    gen.setGainDb(-12.0f);
    gen.setEnabled(true);

    std::vector<float> warmup(8192);
    gen.generateMono(warmup.data(), warmup.size());

    pa::dsp::BuiltInFFTEngine fft;
    fft.prepare(kFftSize);
    const auto win = pa::dsp::generateWindow(pa::dsp::WindowType::Hann, kFftSize);

    std::vector<float> block(kFftSize);
    std::vector<std::complex<float>> spec(kFftSize / 2 + 1);
    std::vector<double> powerSum(kFftSize / 2 + 1, 0.0);

    bool clipped = false;
    for (int b = 0; b < kBlocks; ++b) {
        gen.generateMono(block.data(), kFftSize);
        for (std::size_t i = 0; i < kFftSize; ++i) {
            if (std::abs(block[i]) > 0.999f) clipped = true;
            block[i] *= win.coefficients[i];
        }
        fft.forward(block.data(), spec.data());
        for (std::size_t k = 0; k < spec.size(); ++k) {
            powerSum[k] += static_cast<double>(std::norm(spec[k]));
        }
    }

    check(!clipped, "PinkNoise no digital clipping at -12 dBFS");

    const double binW = kSampleRate / static_cast<double>(kFftSize);
    auto octaveEnergyDb = [&](double centerHz) {
        const double fLo = centerHz / std::numbers::sqrt2_v<double>;
        const double fHi = centerHz * std::numbers::sqrt2_v<double>;
        double sum = 0.0;
        for (std::size_t k = 1; k < spec.size(); ++k) {
            const double f = static_cast<double>(k) * binW;
            if (f >= fLo && f < fHi) sum += powerSum[k];
        }
        return 10.0 * std::log10(std::max(sum / kBlocks, 1e-18));
    };

    const double e250 = octaveEnergyDb(250.0);
    const double e500 = octaveEnergyDb(500.0);
    const double e1k  = octaveEnergyDb(1000.0);
    const double e2k  = octaveEnergyDb(2000.0);
    const double e4k  = octaveEnergyDb(4000.0);
    const double e8k  = octaveEnergyDb(8000.0);

    const double maxDiff = std::max({
        std::abs(e500 - e250), std::abs(e1k - e500),
        std::abs(e2k - e1k), std::abs(e4k - e2k), std::abs(e8k - e4k)
    });
    check(maxDiff < 1.5, "PinkNoise equal energy per octave (-3 dB/oct PSD)",
          "maxStep=" + std::to_string(maxDiff).substr(0, 4) + " dB");

    // Test Sine & LogSweep limiter safety
    gen.setWaveform(pa::dsp::GeneratorWaveform::Sine);
    gen.setSineFrequencyHz(1000.0f);
    gen.setGainDb(-0.5f);
    gen.generateMono(block.data(), kFftSize);
    float peakSine = 0.0f;
    for (float s : block) peakSine = std::max(peakSine, std::abs(s));
    check(peakSine <= 0.95f && peakSine > 0.85f, "SignalGenerator Sine output & -0.5 dBFS ceiling guard");

    gen.setWaveform(pa::dsp::GeneratorWaveform::LogSweep);
    gen.generateMono(block.data(), kFftSize);
    float peakSweep = 0.0f;
    for (float s : block) peakSweep = std::max(peakSweep, std::abs(s));
    check(peakSweep <= 0.95f && peakSweep > 0.2f, "SignalGenerator LogSweep active & bounded");
}

void testWeightingCurves() {
    const float z1k = pa::dsp::filters::weightingOffsetDb(pa::dsp::filters::WeightingCurve::Z, 1000.0);
    const float a1k = pa::dsp::filters::weightingOffsetDb(pa::dsp::filters::WeightingCurve::A, 1000.0);
    const float c1k = pa::dsp::filters::weightingOffsetDb(pa::dsp::filters::WeightingCurve::C, 1000.0);
    check(std::abs(z1k) < 1e-4f, "Z-weighting @ 1 kHz == 0 dB");
    check(std::abs(a1k) < 0.05f, "A-weighting @ 1 kHz ~= 0 dB", std::to_string(a1k));
    check(std::abs(c1k) < 0.05f, "C-weighting @ 1 kHz ~= 0 dB", std::to_string(c1k));
}

void testAgcDetector() {
    pa::dsp::AgcDetector det;
    // Feed 1.2s steady -24 dBFS Pink Noise -> must NOT trigger
    for (int i = 0; i < 60; ++i) {
        det.update(-24.0f, 0.02f);
    }
    check(!det.isSuspected(), "AgcDetector ignores steady -24 dBFS signal");

    // Feed 1.5s gradual noise-suppression clamping (-24 -> -38 dBFS) -> MUST trigger
    for (int i = 0; i < 75; ++i) {
        const float db = -24.0f - (14.0f * static_cast<float>(i) / 74.0f);
        det.update(db, 0.02f);
    }
    check(det.isSuspected() && det.detectedDropDb() >= 6.0f,
          "AgcDetector flags >= 6 dB voice noise-suppression/AGC drop",
          "drop=" + std::to_string(det.detectedDropDb()) + " dB");

    det.reset();
    check(!det.isSuspected(), "AgcDetector reset clears latch");
}

void testPaAlignmentTools() {
    using namespace pa::dsp;

    // 1. Acoustic Delay (3 ms/m field rule + temperature speed-of-sound compensation)
    const auto d18 = calculateAcousticDelay(18.0f, 20.0f);
    check(std::abs(d18.practicalRule3Ms - 54.0f) < 0.01f,
          "Aguinaldo Ramos 3 ms/m field rule: 18 m == 54.0 ms", std::to_string(d18.practicalRule3Ms));
    check(d18.exactDelayMs > 51.5f && d18.exactDelayMs < 53.5f,
          "Exact physical delay @ 18 m / 20 C ~= 52.45 ms", std::to_string(d18.exactDelayMs));
    check(speedOfSoundMetersPerSec(32.0f) > speedOfSoundMetersPerSec(18.0f) + 5.0f,
          "Speed of sound increases with occupied room temperature (32 C > 18 C)");

    // 2. Sub vs Top physical offset target rule
    const auto subFront = calculateSubTopAlignment(+1.5f, 90.0f, 20.0f);
    check(subFront.target == DelayTargetChannel::Subwoofer && std::abs(subFront.practicalRule3Ms - 4.5f) < 0.01f,
          "Sub 1.5 m in front of PA -> delays Subwoofer (~4.5 ms)");
    const auto subBehind = calculateSubTopAlignment(-1.5f, 90.0f, 20.0f);
    check(subBehind.target == DelayTargetChannel::MainPaTop,
          "Sub 1.5 m behind PA -> delays Main PA (Top)");

    // 3. Cardioid Subwoofer Array rules
    const auto card = calculateCardioidSubArray(0.85f, 22.0f);
    check(card.invertRearPolarity && !card.delayMainPa && card.rearSubDelayMs > 2.0f && card.rearSubDelayMs < 3.0f,
          "Cardioid Sub calculator delays & inverts ONLY rear sub (never Main PA)");

    // 4. Sub + Top Polarity 0 deg vs 180 deg comparator
    constexpr std::size_t kBins = 2049;
    constexpr double kBinW = 48000.0 / 4096.0;
    std::vector<float> spec0(kBins, -36.0f);
    std::vector<float> spec180(kBins, -36.0f);
    for (std::size_t k = 1; k < kBins; ++k) {
        const double f = static_cast<double>(k) * kBinW;
        if (f >= 60.0 && f <= 130.0) {
            spec0[k] = -42.0f;   // Cancelled in 0 deg
            spec180[k] = -30.0f; // Constructive +12 dB sum in 180 deg!
        }
    }
    const auto pol = compareSubPolarity(spec0.data(), spec180.data(), kBins, kBinW, 90.0f);
    check(pol.valid && pol.recommendInverted && pol.gainDifferenceDb < -8.0f,
          "Sub Polarity comparator recommends 180 deg when inverted sums stronger in crossover");

    // 5. Crossover Hole & Wall/Corner Boundary Loading diagnostics
    std::vector<float> holeSpec(kBins, -32.0f);
    for (std::size_t k = 1; k < kBins; ++k) {
        const double f = static_cast<double>(k) * kBinW;
        if (f >= 72.0 && f <= 112.0) holeSpec[k] = -45.0f; // -13 dB dip at 90 Hz crossover
    }
    const auto diagHole = analyzeCrossoverAndBoundary(holeSpec.data(), kBins, kBinW, 90.0f);
    check(diagHole.valid && diagHole.crossoverHoleDetected && !diagHole.boundaryLoadingSuspected,
          "Crossover diagnostic detects >= 5 dB phase cancellation valley");

    std::vector<float> wallSpec(kBins, -38.0f);
    for (std::size_t k = 1; k < kBins; ++k) {
        const double f = static_cast<double>(k) * kBinW;
        if (f >= 40.0 && f <= 125.0) wallSpec[k] = -25.0f; // +13 dB corner/wall bass buildup
    }
    const auto diagWall = analyzeCrossoverAndBoundary(wallSpec.data(), kBins, kBinW, 90.0f);
    check(diagWall.valid && diagWall.boundaryLoadingSuspected && diagWall.bassExcessDb >= 7.5f,
          "Boundary diagnostic flags artificial wall/corner bass buildup");

    // 6. Pre-Event Feedback Finder + ISO 1/3-Octave GEQ band mapping
    check(std::abs(nearestIsoThirdOctaveCenter(628.0f) - 630.0f) < 0.1f
          && std::abs(nearestIsoThirdOctaveCenter(3120.0f) - 3150.0f) < 0.1f,
          "Feedback Finder maps frequencies to exact 31-band ISO 1/3-octave GEQ faders");

    std::vector<float> flatSpec(kBins, -45.0f);
    check(detectFeedbackPeaks(flatSpec.data(), kBins, kBinW).empty(),
          "Feedback Finder produces 0 false positives on flat spectrum");

    std::vector<float> ringSpec = flatSpec;
    const auto bin630 = static_cast<std::size_t>(std::llround(630.0 / kBinW));
    const auto bin3150 = static_cast<std::size_t>(std::llround(3150.0 / kBinW));
    ringSpec[bin630] = -22.0f;
    ringSpec[bin3150] = -26.0f;
    const auto rings = detectFeedbackPeaks(ringSpec.data(), kBins, kBinW, 5, 6.5f, -80.0f);
    check(rings.size() == 2
          && std::abs(rings[0].nearestIsoThirdOctaveHz - 630.0f) < 0.1f
          && std::abs(rings[1].nearestIsoThirdOctaveHz - 3150.0f) < 0.1f,
          "Feedback Finder isolates narrow ringing peaks and identifies GEQ 630 Hz & 3.15 kHz");

    // 7. Venue Coverage Uniformity (Frente / Centro / Fundo / Vazio / Lotado)
    NamedCoverageTrace tFront{"FRENTE", kBinW, std::vector<float>(kBins, -26.0f)};
    NamedCoverageTrace tBack{"FUNDO", kBinW, std::vector<float>(kBins, -35.5f)}; // 9.5 dB drop
    NamedCoverageTrace tCenter{"CENTRO", kBinW, std::vector<float>(kBins, -26.0f)};
    for (std::size_t k = 1; k < kBins; ++k) {
        const double f = static_cast<double>(k) * kBinW;
        if (f >= 500.0 && f <= 4000.0) tCenter.magnitudeDb[k] = -33.0f; // -7 dB center vocal hole
    }
    NamedCoverageTrace tEmpty{"VAZIO", kBinW, std::vector<float>(kBins, -28.0f)};
    NamedCoverageTrace tFull{"LOTADO", kBinW, std::vector<float>(kBins, -28.0f)};
    for (std::size_t k = 1; k < kBins; ++k) {
        const double f = static_cast<double>(k) * kBinW;
        if (f >= 1000.0 && f <= 8000.0) tFull.magnitudeDb[k] = -32.0f; // -4 dB HF crowd absorption
    }

    const auto cov = analyzeCoverageUniformity({tFront, tBack, tCenter, tEmpty, tFull});
    check(cov.hasFrontBack && cov.recommendDelayTowers && cov.frontToBackDropDb > 9.0f,
          "Coverage Analyzer flags > 6 dB Front-to-Back drop and recommends delay towers");
    check(cov.hasCenterCheck && cov.centerHoleDetected && cov.centerHoleDepthDb >= 4.5f,
          "Coverage Analyzer detects Central Hole in 500 Hz - 4 kHz vocal intelligibility band");
    check(cov.hasOccupancyComparison && cov.highMidLossOccupiedDb > 3.5f,
          "Coverage Analyzer quantifies Empty-vs-Occupied high-frequency absorption");
}

void testOsmAnalysisTools() {
    using namespace pa::dsp;

    // 1. Offline Vector Sum (A + B in-phase == +6.02 dB; polarity-inverted == cancellation!)
    constexpr std::size_t kBins = 513;
    constexpr double kBinW = 48000.0 / 1024.0;
    TraceSpectrumData a{kBinW, std::vector<float>(kBins, -10.0f), std::vector<float>(kBins, 0.0f), std::vector<float>(kBins, 1.0f)};
    TraceSpectrumData b = a;

    VirtualTraceTransform txId{};
    const auto sumIn = computeVectorSumOrDiff(a, txId, b, txId, false, 48000.0);
    check(std::abs(sumIn.magnitudeDb[20] - (-3.979f)) < 0.1f,
          "OSM Vector Sum (in-phase equal traces) == +6.02 dB", std::to_string(sumIn.magnitudeDb[20]));

    VirtualTraceTransform txInv{};
    txInv.invertPolarity = true;
    const auto sumCancel = computeVectorSumOrDiff(a, txId, b, txInv, false, 48000.0);
    check(sumCancel.magnitudeDb[20] < -100.0f,
          "OSM Vector Sum (180 deg inverted equal traces) cancels completely");

    // 2. Virtual Peaking EQ (+6 dB @ ~1 kHz) & HPF 24 dB/oct Linkwitz-Riley
    VirtualTraceTransform txEq{};
    txEq.eqChain.push_back({VirtualFilterType::Peaking, 1000.0f, 6.0f, 1.4f});
    const auto eqOut = applyVirtualTransform(a, txEq, 48000.0);
    const std::size_t bin1k = static_cast<std::size_t>(std::llround(1000.0 / kBinW));
    check(std::abs(eqOut.magnitudeDb[bin1k] - (-4.0f)) < 0.35f,
          "OSM Virtual Peaking EQ (+6 dB @ 1 kHz) shifts trace accurately", std::to_string(eqOut.magnitudeDb[bin1k]));

    // 3. Group Delay of pure 5.0 ms linear phase slope must equal 5.0 ms!
    std::vector<float> linPhaseDeg(kBins, 0.0f);
    for (std::size_t k = 0; k < kBins; ++k) {
        const double f = static_cast<double>(k) * kBinW;
        double deg = std::fmod(-360.0 * f * 0.005, 360.0);
        if (deg > 180.0) deg -= 360.0;
        if (deg < -180.0) deg += 360.0;
        linPhaseDeg[k] = static_cast<float>(deg);
    }
    const auto gd = computeGroupDelayMs(linPhaseDeg.data(), kBins, kBinW, 2);
    check(std::abs(gd[50] - 5.0f) < 0.15f,
          "OSM Group Delay matches exact 5.0 ms linear phase slope", std::to_string(gd[50]) + " ms");

    // 4. ETC (dB) peaks at 0.0 dB & IR WAV export writes valid RIFF/WAVE file
    std::vector<float> ir(128, 0.0f);
    ir[32] = 1.0f;
    ir[64] = 0.25f;
    const auto etc = computeEtcDb(ir.data(), ir.size(), -80.0f);
    check(std::abs(etc[32] - 0.0f) < 0.05f && std::abs(etc[64] - (-12.04f)) < 0.2f,
          "OSM ETC (dB) places direct arrival at 0.0 dB and -12 dB reflection");

    const std::string wavPath = (std::filesystem::temp_directory_path() / "pa_test_ir.wav").string();
    const bool wavOk = exportIrWav(wavPath, ir.data(), ir.size(), 48000);
    check(wavOk && std::filesystem::exists(wavPath) && std::filesystem::file_size(wavPath) == 44 + ir.size() * 2,
          "OSM IR WAV export creates valid 16-bit PCM RIFF/WAVE file");
    std::error_code ec;
    std::filesystem::remove(wavPath, ec);
}

void testDeviceEnumeration() {
    pa::audio::AudioDeviceManager mgr;
    const auto inputs = mgr.inputDevices();
    const auto outputs = mgr.outputDevices();
    check(true, "AudioDeviceManager enumeration completed",
          "inputs=" + std::to_string(inputs.size()) + ", outputs=" + std::to_string(outputs.size()));
}

void testVersioningRules() {
    using namespace pa::core;
    check(parseVersionTag(kAppVersion).major >= 1, "Current version parses cleanly", kAppVersion);
    check(formatVersion(bumpCustomVersion({1, 0, 1})) == "1.0.2", "Version bump 1.0.1 -> 1.0.2");
    check(formatVersion(bumpCustomVersion({1, 0, 8})) == "1.0.9", "Version bump 1.0.8 -> 1.0.9");
    check(formatVersion(bumpCustomVersion({1, 0, 9})) == "1.1.1", "Version bump 1.0.9 -> 1.1.1");
    check(formatVersion(bumpCustomVersion({1, 9, 9})) == "2.0.1", "Version bump 1.9.9 -> 2.0.1");
    check(!isRemoteVersionNewer("v1.0.1", "1.0.1"), "Update check v1.0.1 == 1.0.1 (not newer)");
    check(isRemoteVersionNewer("v1.0.2", "1.0.1"), "Update check v1.0.2 > 1.0.1");
    check(isRemoteVersionNewer("v1.1.1", "1.0.9"), "Update check v1.1.1 > 1.0.9");
}

void testInternationalization() {
    using namespace pa::core::i18n;

    check(validateDictionaryIntegrity() && translationEntryCount() >= 250,
          "I18n dictionary integrity verified (en-US & es non-empty)",
          "entries=" + std::to_string(translationEntryCount()));

    // Verify automatic system language detection returns a valid supported language
    setLanguagePreference(LanguagePref::SystemAuto);
    const auto sysLang = activeLanguage();
    check(sysLang == ActiveLanguage::EnUS || sysLang == ActiveLanguage::Es || sysLang == ActiveLanguage::PtBR,
          "I18n SystemAuto detects OS language cleanly", std::string(activeLanguageTag()));

    // Verify American English (en-US)
    setLanguagePreference(LanguagePref::EnUS);
    check(activeLanguageTag() == "en-US"
          && trView("GERAR PINK NOISE") == "GENERATE PINK NOISE"
          && trView("Iniciar Captura") == "Start Capture"
          && trView("%1 v%2 — RTA, Espectrograma, Função de Transferência & SPL/Leq")
                 == "%1 v%2 — RTA, Spectrogram, Transfer Function & SPL/Leq",
          "I18n EnUS translates core UI, generator, and window title");

    // Verify Spanish (es)
    setLanguagePreference(LanguagePref::Es);
    check(activeLanguageTag() == "es"
          && trView("GERAR PINK NOISE") == "GENERAR RUIDO ROSA"
          && trView("Configurações") == "Configuración"
          && trView("%1 v%2 — RTA, Espectrograma, Função de Transferência & SPL/Leq")
                 == "%1 v%2 — RTA, Espectrograma, Función de Transferencia y SPL/Leq",
          "I18n Es translates core UI, settings, and window title");

    // Verify Brazilian Portuguese (pt-BR)
    setLanguagePreference(LanguagePref::PtBR);
    check(activeLanguageTag() == "pt-BR"
          && trView("GERAR PINK NOISE") == "GERAR PINK NOISE"
          && trView("Iniciar Captura") == "Iniciar Captura",
          "I18n PtBR preserves canonical Brazilian Portuguese strings");

    // Restore SystemAuto
    setLanguagePreference(LanguagePref::SystemAuto);
}

void testHotSwapUpdater() {
#ifdef _WIN32
    namespace fs = std::filesystem;
    const fs::path tmpDir = fs::temp_directory_path() / "pa_hotswap_test";
    std::error_code ec;
    fs::remove_all(tmpDir, ec);
    fs::create_directories(tmpDir, ec);

    // 1. Verify BCrypt SHA-256 against official NIST vector for "abc"
    const fs::path abcFile = tmpDir / "abc.bin";
    {
        FILE* f = nullptr;
        _wfopen_s(&f, abcFile.c_str(), L"wb");
        if (f) {
            fwrite("abc", 1, 3, f);
            fclose(f);
        }
    }
    const std::string sha = pa::core::HotSwapUpdater::computeFileSha256(abcFile.wstring());
    check(sha == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
          "HotSwap BCrypt SHA-256 matches NIST vector", sha);

    // 2. Reject non-PE fake file
    check(!pa::core::HotSwapUpdater::isValidPeExecutable(abcFile.wstring()),
          "HotSwap rejects invalid non-PE file");

    // 3. Verify real PE32+ x64 validation accepts current executable and rejects fake MZ garbage
    const std::wstring selfExe = pa::core::HotSwapUpdater::currentExecutablePath();
    check(pa::core::HotSwapUpdater::isValidPeExecutable(selfExe),
          "HotSwap recognizes valid PE32+ x64 executable");

    const fs::path fakePe = tmpDir / "fake_mz.exe";
    {
        std::vector<char> data(8192, 'B');
        data[0] = 'M';
        data[1] = 'Z';
        FILE* f = nullptr;
        _wfopen_s(&f, fakePe.c_str(), L"wb");
        if (f) {
            fwrite(data.data(), 1, data.size(), f);
            fclose(f);
        }
    }
    check(!pa::core::HotSwapUpdater::isValidPeExecutable(fakePe.wstring()),
          "HotSwap rejects corrupted MZ-only file without PE header");

    // 4. Verify staged invalid file fails safely without touching target executable
    const fs::path origExe = tmpDir / "dummy.exe";
    fs::copy_file(selfExe, origExe, fs::copy_options::overwrite_existing, ec);
    const std::string origSha = pa::core::HotSwapUpdater::computeFileSha256(origExe.wstring());
    const auto badSwap = pa::core::HotSwapUpdater::applySwapAndRestart(origExe.wstring(), fakePe.wstring(), L"", 200);
    check(!badSwap.ok && pa::core::HotSwapUpdater::computeFileSha256(origExe.wstring()) == origSha,
          "HotSwap refuses invalid staged file and preserves original binary intact");

    // 5. Cleanup stale .old / .new files
    const fs::path staleOld = tmpDir / "dummy.exe.old";
    const fs::path staleNew = tmpDir / "dummy.exe.new";
    fs::copy_file(abcFile, staleOld, fs::copy_options::overwrite_existing, ec);
    fs::copy_file(abcFile, staleNew, fs::copy_options::overwrite_existing, ec);
    pa::core::HotSwapUpdater::cleanupStaleFiles(origExe.wstring());
    check(!fs::exists(staleOld) && !fs::exists(staleNew),
          "HotSwap cleanupStaleFiles removes .old and .new");

    fs::remove_all(tmpDir, ec);
#else
    check(true, "HotSwapUpdater Windows-only checks skipped on Linux (use .deb)");
#endif
}

void testChartBoxZoom() {
    using namespace pa::ui;
    const QRect plot(0, 0, 1000, 500);

    ChartBoxZoom bz;
    bz.begin(QPoint(0, 0), plot);
    bz.update(QPoint(500, 250));
    const auto r = bz.finish(20.0, 20000.0, -100.0, 0.0, 20.0, 20000.0, -140.0, 24.0);
    check(r.valid && !bz.isActive()
              && std::abs(r.minFreqHz - 20.0) < 1.0
              && std::abs(r.maxFreqHz - 632.5) / 632.5 < 0.05
              && std::abs(r.maxVal - 0.0) < 1.0
              && std::abs(r.minVal + 50.0) < 1.0,
          "BoxZoom maps rectangle to log-frequency 20..632 Hz and 0..-50 dB",
          std::to_string(r.minFreqHz) + ".." + std::to_string(r.maxFreqHz) + " Hz, "
              + std::to_string(r.minVal) + ".." + std::to_string(r.maxVal) + " dB");

    ChartBoxZoom tiny;
    tiny.begin(QPoint(10, 10), plot);
    tiny.update(QPoint(13, 12));
    check(!tiny.finish(20.0, 20000.0, -100.0, 0.0, 20.0, 20000.0, -140.0, 24.0).valid,
          "BoxZoom ignores accidental tiny clicks (< 8 px)");

    ChartBoxZoom narrow;
    narrow.begin(QPoint(400, 100), plot);
    narrow.update(QPoint(409, 110));
    const auto n = narrow.finish(20.0, 20000.0, -100.0, 0.0, 20.0, 20000.0, -140.0, 24.0, 0.5, 6.0);
    check(n.valid && std::log2(n.maxFreqHz / n.minFreqHz) >= 0.499 && (n.maxVal - n.minVal) >= 5.99,
          "BoxZoom enforces minimum span (0.5 oct / 6 dB)");

    ChartBoxZoom phase;
    phase.begin(QPoint(100, 0), plot, false);
    phase.update(QPoint(600, 3));
    const auto ph = phase.finish(20.0, 20000.0, -180.0, 180.0, 20.0, 20000.0, -180.0, 180.0);
    check(ph.valid && !ph.zoomVertical && ph.minVal == -180.0 && ph.maxVal == 180.0,
          "BoxZoom horizontal-only mode keeps vertical range (Phase pane)");
}

void testChartRulerGuides() {
    using namespace pa::ui;
    const QRect plot(56, 26, 900, 400);
    const std::vector<PaneScaleSpec> panes{
        PaneScaleSpec{plot, GuideDomain::RtaDb, -100.0, 0.0, 0.0, QStringLiteral("dBFS")}};

    ChartRulerGuides g;
    const bool startedV = g.beginDrag(QPoint(20, 200), plot, 20.0, 20000.0, panes);
    g.updateDrag(QPoint(506, 200), plot, 20.0, 20000.0, panes);
    g.endDrag();
    const double fv = g.verticalGuideCount() == 1 ? g.verticalGuidesHz()[0] : 0.0;
    check(startedV && g.verticalGuideCount() == 1 && std::abs(fv - 632.5) / 632.5 < 0.03,
          "RulerGuides: drag from dB scale creates vertical frequency guide", std::to_string(fv) + " Hz");

    const bool startedH = g.beginDrag(QPoint(300, 436), plot, 20.0, 20000.0, panes);
    g.updateDrag(QPoint(300, 226), plot, 20.0, 20000.0, panes);
    g.endDrag();
    const double hv = g.horizontalGuideCount() == 1 ? g.horizontalGuides()[0].rawValue : 999.0;
    check(startedH && g.horizontalGuideCount() == 1 && std::abs(hv + 50.0) < 1.0,
          "RulerGuides: drag from Hz scale creates horizontal level guide", std::to_string(hv) + " dB");

    g.beginDrag(QPoint(506, 100), plot, 20.0, 20000.0, panes);
    g.updateDrag(QPoint(10, 100), plot, 20.0, 20000.0, panes);
    g.endDrag();
    check(g.verticalGuideCount() == 0, "RulerGuides: dragging guide back onto ruler deletes it (Photoshop rule)");

    const bool removed = g.removeGuideAt(QPoint(400, 226), plot, 20.0, 20000.0, panes);
    check(removed && g.horizontalGuideCount() == 0 && !g.hasGuides(),
          "RulerGuides: right-click removes horizontal guide");

    g.addVerticalGuide(1000.0);
    g.addHorizontalGuide(-20.0);
    g.clearAll();
    check(!g.hasGuides(), "RulerGuides: clearAll removes every guide");
}

} // namespace

int main() {
    std::cout << "=== PA Analyzer Pro Automated Suite (RTA + TF + SPL/Leq + Hot-Swap) ===\n";
    testVersioningRules();
    testInternationalization();
    testHotSwapUpdater();
    testRingBuffer();
    testTripleBuffer();
    testWindows();
    testIfftRoundTrip();
    testSineAccuracy(100.0, 48000.0, 4096, pa::dsp::WindowType::Hann);
    testSineAccuracy(1000.0, 48000.0, 4096, pa::dsp::WindowType::Hann);
    testSineAccuracy(10000.0, 48000.0, 4096, pa::dsp::WindowType::BlackmanHarris);
    testSineAccuracy(1000.0, 44100.0, 8192, pa::dsp::WindowType::Hamming);
    testSineAccuracy(1000.0, 96000.0, 16384, pa::dsp::WindowType::Hann);
    testFractionalOctaveRta();
    testTracesAndSpatialAverage();
    testTransferFunctionAndDelayFinder();
    testSplAndLeqMeter();
    testAgcDetector();
    testPaAlignmentTools();
    testOsmAnalysisTools();
    testPeakHold();
    testPinkNoiseSlopeAndWaveforms();
    testWeightingCurves();
    testDeviceEnumeration();
    testChartBoxZoom();
    testChartRulerGuides();

    std::cout << "=== Summary: " << (gFailures == 0 ? "ALL PASSED" : std::to_string(gFailures) + " FAILED") << " ===\n";
    return gFailures == 0 ? 0 : 1;
}
