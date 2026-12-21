#include "pa_analyzer/core/AudioEngine.hpp"

#include <algorithm>
#include <chrono>
#include <vector>

namespace pa::core {

AudioEngine::AudioEngine()
    : ringBuffer_(131072)
    , refRingBuffer_(131072)
    , genLoopbackBuffer_(131072)
    , input_(ringBuffer_, &refRingBuffer_) {
    output_.setLoopbackTapBuffer(&genLoopbackBuffer_);
    splMeter_.prepare(48000.0);
}

AudioEngine::~AudioEngine() {
    stopPinkNoise();
    stopCapture();
}

void AudioEngine::setReferenceSource(audio::ReferenceSource src) noexcept {
    refSource_.store(src, std::memory_order_relaxed);
    if (src == audio::ReferenceSource::InputChannel0) {
        input_.setReferenceChannel(audio::ChannelMode::Channel0);
    } else {
        input_.setReferenceChannel(audio::ChannelMode::Channel1);
    }
    resetTfFlag_.store(true, std::memory_order_release);
}

void AudioEngine::setReferenceDelayMs(float delayMs) noexcept {
    refDelayMs_.store(std::clamp(delayMs, -500.0f, 500.0f), std::memory_order_relaxed);
    refDelayDirty_.store(true, std::memory_order_release);
}

bool AudioEngine::startCapture(const AppConfiguration& cfg) {
    stopCapture();
    ringBuffer_.clear();
    refRingBuffer_.clear();
    genLoopbackBuffer_.clear();

    visualGainDb_.store(cfg.visualGainDb, std::memory_order_relaxed);
    avgTimeMs_.store(cfg.averagingTimeMs, std::memory_order_relaxed);
    infiniteAvg_.store(cfg.infiniteAveraging, std::memory_order_relaxed);
    weighting_.store(cfg.weighting, std::memory_order_relaxed);
    rtaMode_.store(cfg.rtaMode, std::memory_order_relaxed);
    viewMode_.store(cfg.viewMode, std::memory_order_relaxed);
    refSource_.store(cfg.referenceSource, std::memory_order_relaxed);

    tfAvgTimeMs_.store(cfg.tfAveragingTimeMs, std::memory_order_relaxed);
    refDelayMs_.store(cfg.referenceDelayMs, std::memory_order_relaxed);
    refDelayDirty_.store(true, std::memory_order_release);

    peakMode_.store(cfg.peakHoldMode, std::memory_order_relaxed);
    peakHoldTimeSec_.store(cfg.peakHoldTimeSec, std::memory_order_relaxed);
    peakDecayDbPerSec_.store(cfg.peakDecayDbPerSec, std::memory_order_relaxed);
    clearPeakHoldFlag_.store(true, std::memory_order_release);

    splMeter_.setCalibration(cfg.splCalibrated, cfg.splOffsetDb);
    splMeter_.setLeqWindowSeconds(cfg.leqWindowSeconds);

    output_.setWaveform(cfg.generatorWaveform);
    output_.setSineFrequencyHz(cfg.generatorSineFreqHz);

    audio::AudioInputConfig inCfg;
    inCfg.deviceId = cfg.inputDeviceId;
    inCfg.requestedRate = cfg.sampleRate;
    inCfg.mode = cfg.wasapiMode;
    inCfg.channelMode = cfg.channelMode;
    inCfg.referenceChannel = (cfg.referenceSource == audio::ReferenceSource::InputChannel0)
        ? audio::ChannelMode::Channel0
        : audio::ChannelMode::Channel1;

    if (!input_.start(inCfg)) {
        return false;
    }

    dspStopRequested_.store(false, std::memory_order_release);
    dspThread_ = std::thread(&AudioEngine::dspWorkerMain, this, cfg.fftSize, cfg.windowType);
    return true;
}

void AudioEngine::stopCapture() {
    dspStopRequested_.store(true, std::memory_order_release);
    if (dspThread_.joinable()) {
        dspThread_.join();
    }
    input_.stop();
}

bool AudioEngine::startPinkNoise(const std::string& outputDeviceId, float gainDb, std::size_t periodicFftSize) {
    genLoopbackBuffer_.clear();
    return output_.startPinkNoise(outputDeviceId, gainDb, periodicFftSize);
}

void AudioEngine::stopPinkNoise() {
    output_.stopPinkNoise();
}

void AudioEngine::setPeakHoldSettings(dsp::PeakHoldMode mode, float holdTimeSec, float decayDbPerSec) noexcept {
    peakMode_.store(mode, std::memory_order_relaxed);
    peakHoldTimeSec_.store(holdTimeSec, std::memory_order_relaxed);
    peakDecayDbPerSec_.store(decayDbPerSec, std::memory_order_relaxed);
}

bool AudioEngine::consumeLatestFrame(dsp::SpectrumFrame& outCopy) noexcept {
    if (!spectrumBuffer_.consumeLatest()) {
        return false;
    }
    outCopy = spectrumBuffer_.readBuffer();
    return true;
}

bool AudioEngine::consumeLatestTransferFrame(dsp::TransferFunctionFrame& outCopy) noexcept {
    if (!tfBuffer_.consumeLatest()) {
        return false;
    }
    outCopy = tfBuffer_.readBuffer();
    return true;
}

void AudioEngine::dspWorkerMain(std::size_t fftSize, dsp::WindowType windowType) {
    dsp::FFTAnalyzer analyzer;
    dsp::TransferFunctionAnalyzer tfAnalyzer;

    std::uint32_t currentRate = input_.activeSampleRate();
    if (currentRate < 8000) currentRate = 48000;

    analyzer.prepare(fftSize, static_cast<double>(currentRate), windowType);
    tfAnalyzer.prepare(fftSize, static_cast<double>(currentRate), windowType);
    tfAnalyzer.setReferenceDelayMs(refDelayMs_.load(std::memory_order_relaxed));
    splMeter_.prepare(static_cast<double>(currentRate));

    std::vector<float> pullMeas(16384, 0.0f);
    std::vector<float> pullRef(16384, 0.0f);
    std::vector<float> smoothScratch(dsp::kMaxSpectrumBins, -140.0f);
    auto lastAnalysis = std::chrono::steady_clock::now();

    while (!dspStopRequested_.load(std::memory_order_acquire)) {
        const std::uint32_t observedRate = input_.activeSampleRate();
        if (observedRate >= 8000 && observedRate != currentRate) {
            currentRate = observedRate;
            analyzer.prepare(fftSize, static_cast<double>(currentRate), windowType);
            tfAnalyzer.prepare(fftSize, static_cast<double>(currentRate), windowType);
            tfAnalyzer.setReferenceDelayMs(refDelayMs_.load(std::memory_order_relaxed));
            splMeter_.prepare(static_cast<double>(currentRate));
        }

        // Sync live atomic parameters
        analyzer.setVisualGainDb(visualGainDb_.load(std::memory_order_relaxed));
        analyzer.setAveragingTimeMs(avgTimeMs_.load(std::memory_order_relaxed));
        analyzer.setInfiniteAveraging(infiniteAvg_.load(std::memory_order_relaxed));
        analyzer.setWeighting(weighting_.load(std::memory_order_relaxed));
        analyzer.peakHold().setMode(peakMode_.load(std::memory_order_relaxed));
        analyzer.peakHold().setHoldTimeSeconds(peakHoldTimeSec_.load(std::memory_order_relaxed));
        analyzer.peakHold().setDecayDbPerSec(peakDecayDbPerSec_.load(std::memory_order_relaxed));

        tfAnalyzer.setAveragingTimeMs(tfAvgTimeMs_.load(std::memory_order_relaxed));
        tfAnalyzer.setInfiniteAveraging(infiniteAvg_.load(std::memory_order_relaxed));

        if (refDelayDirty_.exchange(false, std::memory_order_acq_rel)) {
            tfAnalyzer.setReferenceDelayMs(refDelayMs_.load(std::memory_order_relaxed));
            tfAnalyzer.resetAccumulators();
        }
        if (resetTfFlag_.exchange(false, std::memory_order_acq_rel)) {
            tfAnalyzer.resetAccumulators();
        }
        if (resetSplFlag_.exchange(false, std::memory_order_acq_rel)) {
            splMeter_.reset();
        }
        if (clearPeakHoldFlag_.exchange(false, std::memory_order_acq_rel)) {
            analyzer.peakHold().reset();
        }

        const audio::ReferenceSource refSrc = refSource_.load(std::memory_order_relaxed);

        // Drain all available measurement & reference samples lock-free
        std::size_t totalPulled = 0;
        for (;;) {
            const std::size_t n = ringBuffer_.pop(pullMeas.data(), pullMeas.size());
            if (n == 0) break;

            analyzer.pushSamples(pullMeas.data(), n);
            splMeter_.process(pullMeas.data(), n);

            if (refSrc == audio::ReferenceSource::InternalGenerator) {
                refRingBuffer_.discard(n);
                // Align generator loopback queue to avoid unbounded drift when generator runs continuously
                const std::size_t availGen = genLoopbackBuffer_.availableRead();
                if (availGen > n * 8) {
                    genLoopbackBuffer_.discard(availGen - n * 2);
                }
                const std::size_t gotGen = genLoopbackBuffer_.pop(pullRef.data(), n);
                if (gotGen < n) {
                    std::fill(pullRef.begin() + static_cast<std::ptrdiff_t>(gotGen),
                              pullRef.begin() + static_cast<std::ptrdiff_t>(n), 0.0f);
                }
            } else {
                // Drain generator tap so it never fills up
                genLoopbackBuffer_.discard(genLoopbackBuffer_.availableRead());
                const std::size_t gotRef = refRingBuffer_.pop(pullRef.data(), n);
                if (gotRef < n) {
                    std::fill(pullRef.begin() + static_cast<std::ptrdiff_t>(gotRef),
                              pullRef.begin() + static_cast<std::ptrdiff_t>(n), 0.0f);
                }
            }

            tfAnalyzer.pushStereoSamples(pullMeas.data(), pullRef.data(), n);
            totalPulled += n;
        }

        if (autoDelayFindFlag_.exchange(false, std::memory_order_acq_rel)) {
            const dsp::DelayEstimate est = tfAnalyzer.findAndApplyAutoDelay();
            if (est.valid) {
                refDelayMs_.store(est.totalDelayMs, std::memory_order_relaxed);
            }
        }

        const auto now = std::chrono::steady_clock::now();
        const float dtSec = std::chrono::duration<float>(now - lastAnalysis).count();
        const bool shouldAnalyze = (totalPulled > 0 && dtSec >= 0.012f)
                                || (dtSec >= 0.050f && input_.state() == audio::CaptureState::Running);

        if (shouldAnalyze) {
            lastAnalysis = now;
            const dsp::RtaMode rta = rtaMode_.load(std::memory_order_relaxed);
            const int smoothDenom = dsp::smoothingFractionDenominator(rta);

            // 1. Always keep RTA/FFT updated (so Spectrograph & RTA view stay instant)
            dsp::SpectrumFrame& writeFrame = spectrumBuffer_.writeBuffer();
            analyzer.analyze(writeFrame, dtSec);
            if (smoothDenom > 0 && writeFrame.numBins > 4) {
                dsp::smoothSpectrumFractionalOctave(writeFrame.currentDb.data(), smoothScratch.data(),
                                                    writeFrame.numBins, smoothDenom, dsp::kSpectrumFloorDb);
                std::copy_n(smoothScratch.data(), writeFrame.numBins, writeFrame.currentDb.data());

                dsp::smoothSpectrumFractionalOctave(writeFrame.peakHoldDb.data(), smoothScratch.data(),
                                                    writeFrame.numBins, smoothDenom, dsp::kSpectrumFloorDb);
                std::copy_n(smoothScratch.data(), writeFrame.numBins, writeFrame.peakHoldDb.data());
            }
            spectrumBuffer_.publish();

            // 2. When Transfer Function view is active, compute dual-channel H1(f), Phase, Coherence & Live IR
            if (viewMode_.load(std::memory_order_relaxed) == audio::AnalyzerViewMode::TransferFunction) {
                dsp::TransferFunctionFrame& writeTf = tfBuffer_.writeBuffer();
                tfAnalyzer.analyze(writeTf, dtSec, smoothDenom > 0 ? smoothDenom : 12);
                tfBuffer_.publish();
            }
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
    }
}

} // namespace pa::core
