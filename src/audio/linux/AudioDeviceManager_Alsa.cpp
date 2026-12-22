#include "pa_analyzer/audio/AudioDeviceManager.hpp"

#include <alsa/asoundlib.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <mutex>
#include <string>
#include <vector>

namespace pa::audio {

namespace {

bool detectIntegratedMicNameLinux(const std::string& name) {
    std::string lower;
    lower.reserve(name.size());
    for (unsigned char ch : name) {
        lower.push_back(static_cast<char>(std::tolower(ch)));
    }
    return lower.find("internal") != std::string::npos
        || lower.find("analog") != std::string::npos
        || lower.find("hda intel") != std::string::npos
        || lower.find("alc") != std::string::npos
        || lower.find("webcam") != std::string::npos;
}

} // namespace

struct AudioDeviceManager::Impl {
    std::mutex cbMutex;
    DeviceChangeCallback callback;
};

AudioDeviceManager::AudioDeviceManager() : impl_(std::make_unique<Impl>()) {}
AudioDeviceManager::~AudioDeviceManager() = default;

void AudioDeviceManager::setDeviceChangeCallback(DeviceChangeCallback cb) {
    std::lock_guard<std::mutex> lock(impl_->cbMutex);
    impl_->callback = std::move(cb);
}

std::vector<AudioDeviceInfo> AudioDeviceManager::enumerateDevices(DeviceDirection direction) const {
    std::vector<AudioDeviceInfo> devices;
    const snd_pcm_stream_t stream = (direction == DeviceDirection::Input)
        ? SND_PCM_STREAM_CAPTURE
        : SND_PCM_STREAM_PLAYBACK;

    // Always expose system "default" (PulseAudio / PipeWire / ALSA default)
    {
        AudioDeviceInfo def;
        def.id = "default";
        def.name = (direction == DeviceDirection::Input)
            ? "ALSA / PipeWire Padrão (Entrada)"
            : "ALSA / PipeWire Padrão (Saída)";
        def.direction = direction;
        def.isDefault = true;
        def.isActive = true;
        def.sysFxDisabled = true; // Linux ALSA/PipeWire has no hidden Windows voice APOs
        def.defaultSampleRate = 48000;
        def.maxChannels = 2;
        def.supportedSampleRates = {44100, 48000, 96000};
        devices.push_back(std::move(def));
    }

    // Enumerate direct ALSA hardware cards (plughw:X,Y — direct hardware, zero voice APOs!)
    int card = -1;
    while (snd_card_next(&card) >= 0 && card >= 0) {
        char cardName[64]{};
        std::snprintf(cardName, sizeof(cardName), "hw:%d", card);
        snd_ctl_t* ctl = nullptr;
        if (snd_ctl_open(&ctl, cardName, 0) < 0 || !ctl) {
            continue;
        }

        snd_ctl_card_info_t* cardInfo = nullptr;
        snd_ctl_card_info_alloca(&cardInfo);
        std::string friendlyCard = "Card " + std::to_string(card);
        if (snd_ctl_card_info(ctl, cardInfo) >= 0) {
            const char* nm = snd_ctl_card_info_get_name(cardInfo);
            if (nm && *nm) friendlyCard = nm;
        }

        int dev = -1;
        while (snd_ctl_pcm_next_device(ctl, &dev) >= 0 && dev >= 0) {
            snd_pcm_info_t* pcmInfo = nullptr;
            snd_pcm_info_alloca(&pcmInfo);
            snd_pcm_info_set_device(pcmInfo, dev);
            snd_pcm_info_set_subdevice(pcmInfo, 0);
            snd_pcm_info_set_stream(pcmInfo, stream);

            if (snd_ctl_pcm_info(ctl, pcmInfo) < 0) {
                continue;
            }

            AudioDeviceInfo info;
            info.id = "plughw:" + std::to_string(card) + "," + std::to_string(dev);
            const char* devName = snd_pcm_info_get_name(pcmInfo);
            info.name = friendlyCard + " — " + (devName && *devName ? devName : ("Device " + std::to_string(dev)))
                      + " [ALSA hw:" + std::to_string(card) + "," + std::to_string(dev) + "]";
            info.direction = direction;
            info.isDefault = false;
            info.isActive = true;
            info.sysFxDisabled = true;
            info.likelyIntegratedMic = (direction == DeviceDirection::Input) && detectIntegratedMicNameLinux(info.name);
            info.defaultSampleRate = 48000;
            info.maxChannels = 2;
            info.supportedSampleRates = {44100, 48000, 96000};
            devices.push_back(std::move(info));
        }

        snd_ctl_close(ctl);
    }

    return devices;
}

bool AudioDeviceManager::isSampleRateSupported(const std::string& deviceId,
                                               DeviceDirection direction,
                                               std::uint32_t sampleRate,
                                               WasapiMode) const {
    const snd_pcm_stream_t stream = (direction == DeviceDirection::Input)
        ? SND_PCM_STREAM_CAPTURE
        : SND_PCM_STREAM_PLAYBACK;
    const char* name = deviceId.empty() ? "default" : deviceId.c_str();
    snd_pcm_t* pcm = nullptr;
    if (snd_pcm_open(&pcm, name, stream, SND_PCM_NONBLOCK) < 0 || !pcm) {
        return false;
    }
    snd_pcm_hw_params_t* params = nullptr;
    snd_pcm_hw_params_alloca(&params);
    bool ok = false;
    if (snd_pcm_hw_params_any(pcm, params) >= 0) {
        ok = (snd_pcm_hw_params_test_rate(pcm, params, sampleRate, 0) == 0);
    }
    snd_pcm_close(pcm);
    return ok;
}

std::vector<std::uint32_t> AudioDeviceManager::probeSupportedSampleRates(const std::string& deviceId,
                                                                         DeviceDirection direction) const {
    constexpr std::array<std::uint32_t, 3> kRates{44100, 48000, 96000};
    std::vector<std::uint32_t> out;
    for (auto r : kRates) {
        if (isSampleRateSupported(deviceId, direction, r, WasapiMode::SharedRaw)) {
            out.push_back(r);
        }
    }
    if (out.empty()) {
        out = {44100, 48000, 96000};
    }
    return out;
}

} // namespace pa::audio
