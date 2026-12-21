#pragma once

#include "pa_analyzer/audio/AudioTypes.hpp"
#include "pa_analyzer/core/LockFreeRingBuffer.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

namespace pa::audio {

struct AudioInputConfig {
    std::string deviceId;              ///< Empty = Windows default capture device
    std::uint32_t requestedRate{48000};
    WasapiMode mode{WasapiMode::SharedRaw};
    ChannelMode channelMode{ChannelMode::MonoMix};
    ChannelMode referenceChannel{ChannelMode::Channel1}; ///< Secondary channel for Dual-Channel TF
};

using CaptureStatusCallback = std::function<void(const CaptureStatus&)>;

/// Real-time WASAPI audio capture engine running on a dedicated MMCSS "Pro Audio" thread.
/// Writes measurement float samples into `ringBuffer` (and optional synchronized reference
/// channel samples into `refRingBuffer`) and updates AtomicAudioMeters with zero locks/allocs.
class AudioInput {
public:
    explicit AudioInput(core::LockFreeRingBuffer<float>& ringBuffer,
                        core::LockFreeRingBuffer<float>* refRingBuffer = nullptr);
    ~AudioInput();

    AudioInput(const AudioInput&) = delete;
    AudioInput& operator=(const AudioInput&) = delete;

    void setReferenceRingBuffer(core::LockFreeRingBuffer<float>* refBuf) noexcept { refRingBuffer_ = refBuf; }

    bool start(const AudioInputConfig& config);
    void stop();

    [[nodiscard]] bool isRunning() const noexcept { return running_.load(std::memory_order_acquire); }
    [[nodiscard]] CaptureState state() const noexcept { return state_.load(std::memory_order_acquire); }
    [[nodiscard]] std::uint32_t activeSampleRate() const noexcept { return activeSampleRate_.load(std::memory_order_relaxed); }
    [[nodiscard]] std::uint32_t activeChannels() const noexcept { return activeChannels_.load(std::memory_order_relaxed); }
    [[nodiscard]] WasapiMode activeMode() const noexcept { return activeMode_.load(std::memory_order_relaxed); }

    void setChannelMode(ChannelMode mode) noexcept { channelMode_.store(mode, std::memory_order_relaxed); }
    [[nodiscard]] ChannelMode channelMode() const noexcept { return channelMode_.load(std::memory_order_relaxed); }

    void setReferenceChannel(ChannelMode ch) noexcept { refChannelMode_.store(ch, std::memory_order_relaxed); }
    [[nodiscard]] ChannelMode referenceChannel() const noexcept { return refChannelMode_.load(std::memory_order_relaxed); }

    AtomicAudioMeters& meters() noexcept { return meters_; }
    const AtomicAudioMeters& meters() const noexcept { return meters_; }

    void setStatusCallback(CaptureStatusCallback cb) { statusCallback_ = std::move(cb); }

private:
    void captureThreadMain(AudioInputConfig config);
    void reportStatus(CaptureState state, WasapiMode mode, std::uint32_t rate, std::uint32_t channels, const std::string& msg);

    core::LockFreeRingBuffer<float>& ringBuffer_;
    core::LockFreeRingBuffer<float>* refRingBuffer_{nullptr};
    AtomicAudioMeters meters_;
    CaptureStatusCallback statusCallback_;

    std::thread worker_;
    std::atomic<bool> stopRequested_{false};
    std::atomic<bool> running_{false};
    std::atomic<CaptureState> state_{CaptureState::Stopped};
    std::atomic<std::uint32_t> activeSampleRate_{48000};
    std::atomic<std::uint32_t> activeChannels_{1};
    std::atomic<WasapiMode> activeMode_{WasapiMode::SharedRaw};
    std::atomic<ChannelMode> channelMode_{ChannelMode::MonoMix};
    std::atomic<ChannelMode> refChannelMode_{ChannelMode::Channel1};
};

} // namespace pa::audio
