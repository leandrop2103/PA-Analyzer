#pragma once

#include "pa_analyzer/audio/AudioTypes.hpp"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace pa::audio {

using DeviceChangeCallback = std::function<void(const std::string& deviceId, DeviceDirection direction, bool added)>;

/// Enumerates Windows WASAPI audio endpoints, probes supported sample rates,
/// detects integrated notebook microphones (heuristic), and monitors hot-plug
/// events via IMMNotificationClient.
class AudioDeviceManager {
public:
    AudioDeviceManager();
    ~AudioDeviceManager();

    AudioDeviceManager(const AudioDeviceManager&) = delete;
    AudioDeviceManager& operator=(const AudioDeviceManager&) = delete;

    [[nodiscard]] std::vector<AudioDeviceInfo> enumerateDevices(DeviceDirection direction) const;
    [[nodiscard]] std::vector<AudioDeviceInfo> inputDevices() const { return enumerateDevices(DeviceDirection::Input); }
    [[nodiscard]] std::vector<AudioDeviceInfo> outputDevices() const { return enumerateDevices(DeviceDirection::Output); }

    /// Probes whether the given device supports `sampleRate` in Shared or Exclusive mode.
    [[nodiscard]] bool isSampleRateSupported(const std::string& deviceId,
                                             DeviceDirection direction,
                                             std::uint32_t sampleRate,
                                             WasapiMode mode) const;

    /// Returns candidate standard rates supported by the endpoint (44100, 48000, 96000, etc.).
    [[nodiscard]] std::vector<std::uint32_t> probeSupportedSampleRates(const std::string& deviceId,
                                                                       DeviceDirection direction) const;

    void setDeviceChangeCallback(DeviceChangeCallback cb);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace pa::audio
