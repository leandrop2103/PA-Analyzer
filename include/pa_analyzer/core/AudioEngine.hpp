#pragma once

#include "pa_analyzer/audio/AudioDeviceManager.hpp"
#include "pa_analyzer/audio/AudioInput.hpp"
#include "pa_analyzer/audio/AudioOutput.hpp"
#include "pa_analyzer/core/Configuration.hpp"
#include "pa_analyzer/core/LockFreeRingBuffer.hpp"
#include "pa_analyzer/core/TripleBuffer.hpp"
#include "pa_analyzer/dsp/FFTAnalyzer.hpp"
#include "pa_analyzer/dsp/FractionalOctave.hpp"
#include "pa_analyzer/dsp/SplMeter.hpp"
#include "pa_analyzer/dsp/TransferFunctionAnalyzer.hpp"

#include <atomic>
#include <functional>
#include <thread>

namespace pa::core {

/// Central coordinator owning WASAPI dual-channel capture, independent signal
/// generator output, lock-free ring buffers, dedicated DSP worker thread
/// (FFT/RTA + Dual-Channel Transfer Function + IEC 61672 SPL/Leq meter),
/// and lock-free TripleBuffers for 60 FPS UI rendering.
class AudioEngine {
public:
    AudioEngine();
    ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    audio::AudioDeviceManager& deviceManager() noexcept { return deviceManager_; }
    const audio::AudioDeviceManager& deviceManager() const noexcept { return deviceManager_; }

    /// Starts or restarts capture + DSP worker with the given configuration.
    bool startCapture(const AppConfiguration& cfg);
    void stopCapture();
    [[nodiscard]] bool isCapturing() const noexcept { return input_.isRunning(); }

    /// Independent Signal Generator controls (Pink Noise, Periodic P-Noise, Sine, Log Sweep).
    bool startPinkNoise(const std::string& outputDeviceId, float gainDb, std::size_t periodicFftSize = 4096);
    void stopPinkNoise();
    void setPinkNoiseGainDb(float gainDb) noexcept { output_.setGainDb(gainDb); }
    void setGeneratorWaveform(dsp::GeneratorWaveform wf) noexcept { output_.setWaveform(wf); }
    [[nodiscard]] dsp::GeneratorWaveform generatorWaveform() const noexcept { return output_.waveform(); }
    void setGeneratorSineFreqHz(float hz) noexcept { output_.setSineFrequencyHz(hz); }
    [[nodiscard]] bool isPinkNoiseActive() const noexcept { return output_.isActive(); }
    [[nodiscard]] bool isPinkNoiseLimiterEngaged() const noexcept { return output_.limiterEngaged(); }

    /// Live real-time DSP parameter updates (lock-free atomics).
    void setVisualGainDb(float db) noexcept { visualGainDb_.store(db, std::memory_order_relaxed); }
    void setAveragingTimeMs(float ms) noexcept { avgTimeMs_.store(ms, std::memory_order_relaxed); }
    void setInfiniteAveraging(bool inf) noexcept { infiniteAvg_.store(inf, std::memory_order_relaxed); }
    void setSpectralWeighting(dsp::filters::WeightingCurve w) noexcept { weighting_.store(w, std::memory_order_relaxed); }
    void setRtaMode(dsp::RtaMode mode) noexcept { rtaMode_.store(mode, std::memory_order_relaxed); }
    void setViewMode(audio::AnalyzerViewMode mode) noexcept { viewMode_.store(mode, std::memory_order_relaxed); }

    void setChannelMode(audio::ChannelMode mode) noexcept { input_.setChannelMode(mode); }
    void setReferenceSource(audio::ReferenceSource src) noexcept;
    void setTfAveragingTimeMs(float ms) noexcept { tfAvgTimeMs_.store(ms, std::memory_order_relaxed); }
    void setReferenceDelayMs(float delayMs) noexcept;
    [[nodiscard]] float referenceDelayMs() const noexcept { return refDelayMs_.load(std::memory_order_relaxed); }
    void requestAutoDelayFind() noexcept { autoDelayFindFlag_.store(true, std::memory_order_release); }
    void requestTfReset() noexcept { resetTfFlag_.store(true, std::memory_order_release); }

    void requestPeakHoldClear() noexcept { clearPeakHoldFlag_.store(true, std::memory_order_release); }
    void setPeakHoldSettings(dsp::PeakHoldMode mode, float holdTimeSec, float decayDbPerSec) noexcept;
    void clearClippingLatch() noexcept { input_.meters().clipping.store(false, std::memory_order_relaxed); }

    /// SPL & Leq controls
    void setSplCalibration(bool calibrated, float offsetDb) noexcept { splMeter_.setCalibration(calibrated, offsetDb); }
    void setLeqWindowSeconds(int seconds) noexcept { splMeter_.setLeqWindowSeconds(seconds); }
    void requestSplReset() noexcept { resetSplFlag_.store(true, std::memory_order_release); }
    [[nodiscard]] dsp::SplSnapshot splSnapshot() const noexcept { return splMeter_.snapshot(); }
    [[nodiscard]] float currentUncalibratedSlowZDb() const noexcept { return splMeter_.currentUncalibratedSlowZDb(); }
    [[nodiscard]] float currentUncalibratedSlowADb() const noexcept { return splMeter_.currentUncalibratedSlowADb(); }
    [[nodiscard]] float currentUncalibratedSlowCDb() const noexcept { return splMeter_.currentUncalibratedSlowCDb(); }

    /// Pulls the newest RTA/FFT frame published by the DSP worker (non-blocking).
    bool consumeLatestFrame(dsp::SpectrumFrame& outCopy) noexcept;

    /// Pulls the newest Dual-Channel Transfer Function frame (non-blocking).
    bool consumeLatestTransferFrame(dsp::TransferFunctionFrame& outCopy) noexcept;

    [[nodiscard]] const audio::AtomicAudioMeters& inputMeters() const noexcept { return input_.meters(); }
    [[nodiscard]] audio::CaptureState captureState() const noexcept { return input_.state(); }
    [[nodiscard]] std::uint32_t activeSampleRate() const noexcept { return input_.activeSampleRate(); }
    [[nodiscard]] std::uint32_t activeChannels() const noexcept { return input_.activeChannels(); }
    [[nodiscard]] audio::WasapiMode activeWasapiMode() const noexcept { return input_.activeMode(); }

    void setCaptureStatusCallback(audio::CaptureStatusCallback cb) { input_.setStatusCallback(std::move(cb)); }
    void setRenderStatusCallback(audio::RenderStatusCallback cb) { output_.setStatusCallback(std::move(cb)); }

private:
    void dspWorkerMain(std::size_t fftSize, dsp::WindowType windowType);

    audio::AudioDeviceManager deviceManager_;
    LockFreeRingBuffer<float> ringBuffer_;
    LockFreeRingBuffer<float> refRingBuffer_;
    LockFreeRingBuffer<float> genLoopbackBuffer_;
    audio::AudioInput input_;
    audio::AudioOutput output_;

    dsp::SplMeter splMeter_;
    TripleBuffer<dsp::SpectrumFrame> spectrumBuffer_;
    TripleBuffer<dsp::TransferFunctionFrame> tfBuffer_;

    std::thread dspThread_;
    std::atomic<bool> dspStopRequested_{false};

    std::atomic<float> visualGainDb_{0.0f};
    std::atomic<float> avgTimeMs_{125.0f};
    std::atomic<bool> infiniteAvg_{false};
    std::atomic<dsp::filters::WeightingCurve> weighting_{dsp::filters::WeightingCurve::Z};
    std::atomic<dsp::RtaMode> rtaMode_{dsp::RtaMode::RawFft};
    std::atomic<audio::AnalyzerViewMode> viewMode_{audio::AnalyzerViewMode::RtaSpectrum};
    std::atomic<audio::ReferenceSource> refSource_{audio::ReferenceSource::InputChannel1};

    std::atomic<float> tfAvgTimeMs_{500.0f};
    std::atomic<float> refDelayMs_{0.0f};
    std::atomic<bool> refDelayDirty_{false};
    std::atomic<bool> autoDelayFindFlag_{false};
    std::atomic<bool> resetTfFlag_{false};
    std::atomic<bool> resetSplFlag_{false};

    std::atomic<bool> clearPeakHoldFlag_{false};
    std::atomic<dsp::PeakHoldMode> peakMode_{dsp::PeakHoldMode::Infinite};
    std::atomic<float> peakHoldTimeSec_{2.0f};
    std::atomic<float> peakDecayDbPerSec_{6.0f};
};

} // namespace pa::core
