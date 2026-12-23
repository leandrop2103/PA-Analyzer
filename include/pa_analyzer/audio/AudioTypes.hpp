#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace pa::audio {

enum class DeviceDirection {
    Input,
    Output
};

enum class WasapiMode {
    SharedRaw,  ///< Shared mode with AUDCLNT_STREAMFLAGS_RAW (bypasses voice APOs when supported)
    Shared,     ///< Standard shared mode
    Exclusive   ///< Exclusive mode (direct hardware access, zero mixer/APO)
};

enum class CaptureState {
    Stopped,
    Starting,
    Running,
    DeviceLost,
    Reconnecting,
    Error
};

enum class ChannelMode {
    MonoMix = -1,   ///< (L + R) / 2 or average of all channels
    Channel0 = 0,
    Channel1 = 1,
    Channel2 = 2,
    Channel3 = 3,
    Channel4 = 4,
    Channel5 = 5,
    Channel6 = 6,
    Channel7 = 7
};

enum class ReferenceSource {
    InputChannel1 = 0, ///< Hardware Channel 2 (R) on dual-channel audio interface (Smaart standard)
    InputChannel0 = 1, ///< Hardware Channel 1 (L)
    InternalGenerator  ///< Internal Signal Generator loopback tap (for 1-mic testing; includes driver latency)
};

enum class AnalyzerViewMode {
    RtaSpectrum = 0,      ///< Single-channel RTA / FFT + optional Spectrograph Waterfall
    TransferFunction = 1, ///< Dual-channel H1(f) Magnitude + Phase + Coherence + Delay Finder
    DecibelMeter = 2      ///< Dedicated FOH Big-Display Decibel Meter (SPL / Leq / Time-History / Alarm)
};

enum class SplCalibrationMode {
    UncalibratedDbfs = 0,   ///< Uncalibrated digital full-scale (dBFS)
    AcousticCalibrator = 1, ///< Official IEC 61672 94 / 114 dB SPL @ 1 kHz acoustic calibrator
    ExternalReference = 2   ///< Matched against an external handheld decibel meter (estimated dB SPL)
};

struct AudioDeviceInfo {
    std::string id;                      ///< WASAPI endpoint ID (UTF-8)
    std::string name;                    ///< Friendly display name (UTF-8)
    DeviceDirection direction{DeviceDirection::Input};
    bool isDefault{false};
    bool isActive{true};
    bool likelyIntegratedMic{false};     ///< Heuristic warning for notebook internal mics
    bool sysFxDisabled{false};           ///< True if PKEY_AudioEndpoint_Disable_SysFx == 1
    std::uint32_t defaultSampleRate{48000};
    std::uint32_t maxChannels{2};
    std::vector<std::uint32_t> supportedSampleRates;
};

struct AtomicAudioMeters {
    std::atomic<float> peakDbfs{-140.0f};
    std::atomic<float> rmsDbfs{-140.0f};
    std::atomic<bool> clipping{false};
    std::atomic<std::uint64_t> totalFrames{0};
    std::atomic<std::uint64_t> droppedFrames{0};

    void reset() noexcept {
        peakDbfs.store(-140.0f, std::memory_order_relaxed);
        rmsDbfs.store(-140.0f, std::memory_order_relaxed);
        clipping.store(false, std::memory_order_relaxed);
        totalFrames.store(0, std::memory_order_relaxed);
        droppedFrames.store(0, std::memory_order_relaxed);
    }
};

struct CaptureStatus {
    CaptureState state{CaptureState::Stopped};
    std::uint32_t activeSampleRate{48000};
    std::uint32_t activeChannels{1};
    WasapiMode activeMode{WasapiMode::SharedRaw};
    bool rawModeAccepted{false};         ///< True when WASAPI accepted RAW or Exclusive mode
    bool sysFxDisabled{false};           ///< True when endpoint Audio Enhancements are disabled
    std::string message;
};

} // namespace pa::audio
