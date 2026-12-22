#include "pa_analyzer/audio/AudioOutput.hpp"

#include <alsa/asoundlib.h>

#include <algorithm>
#include <vector>

namespace pa::audio {

AudioOutput::~AudioOutput() {
    stopPinkNoise();
}

void AudioOutput::reportStatus(bool active, const std::string& msg) {
    if (statusCallback_) {
        statusCallback_(active, msg);
    }
}

bool AudioOutput::startPinkNoise(const std::string& deviceId, float initialGainDb, std::size_t periodicFftSize) {
    stopPinkNoise();
    generator_.setGainDb(initialGainDb);
    generator_.setEnabled(true);
    stopRequested_.store(false, std::memory_order_release);
    running_.store(true, std::memory_order_release);
    worker_ = std::thread(&AudioOutput::renderThreadMain, this, deviceId, periodicFftSize);
    return true;
}

void AudioOutput::stopPinkNoise() {
    generator_.setEnabled(false);
    stopRequested_.store(true, std::memory_order_release);
    if (worker_.joinable()) {
        worker_.join();
    }
    running_.store(false, std::memory_order_release);
    reportStatus(false, "Gerador parado");
}

void AudioOutput::renderThreadMain(std::string deviceId, std::size_t periodicFftSize) {
    const std::string devName = deviceId.empty() ? "default" : deviceId;
    snd_pcm_t* pcm = nullptr;
    int err = snd_pcm_open(&pcm, devName.c_str(), SND_PCM_STREAM_PLAYBACK, 0);
    if (err < 0 || !pcm) {
        running_.store(false, std::memory_order_release);
        reportStatus(false, std::string("Saída ALSA indisponível: ") + snd_strerror(err));
        return;
    }

    unsigned int rate = 48000;
    unsigned int channels = 2;
    snd_pcm_hw_params_t* hw = nullptr;
    snd_pcm_hw_params_alloca(&hw);
    snd_pcm_hw_params_any(pcm, hw);
    snd_pcm_hw_params_set_access(pcm, hw, SND_PCM_ACCESS_RW_INTERLEAVED);
    snd_pcm_hw_params_set_format(pcm, hw, SND_PCM_FORMAT_FLOAT_LE);
    snd_pcm_hw_params_set_rate_near(pcm, hw, &rate, nullptr);
    snd_pcm_hw_params_set_channels_near(pcm, hw, &channels);
    snd_pcm_uframes_t period = 512;
    snd_pcm_hw_params_set_period_size_near(pcm, hw, &period, nullptr);
    snd_pcm_uframes_t bufSize = period * 4;
    snd_pcm_hw_params_set_buffer_size_near(pcm, hw, &bufSize);

    if (snd_pcm_hw_params(pcm, hw) < 0) {
        snd_pcm_close(pcm);
        running_.store(false, std::memory_order_release);
        reportStatus(false, "Falha ao configurar ALSA playback");
        return;
    }

    snd_pcm_prepare(pcm);
    generator_.prepare(static_cast<double>(rate), 0x5EED1234ABCD9876ULL, periodicFftSize);

    std::vector<float> mono(period, 0.0f);
    std::vector<float> interleaved(period * channels, 0.0f);

    reportStatus(true, std::string("Gerador ativo: ") + std::string(dsp::generatorWaveformName(generator_.waveform())));

    while (!stopRequested_.load(std::memory_order_acquire) || generator_.isOutputActive()) {
        generator_.generateMono(mono.data(), period);
        if (loopbackTap_) {
            loopbackTap_->push(mono.data(), period);
        }
        for (std::size_t i = 0; i < period; ++i) {
            for (unsigned int ch = 0; ch < channels; ++ch) {
                interleaved[i * channels + ch] = mono[i];
            }
        }
        const snd_pcm_sframes_t written = snd_pcm_writei(pcm, interleaved.data(), period);
        if (written == -EPIPE) {
            snd_pcm_prepare(pcm);
        } else if (written < 0) {
            if (snd_pcm_recover(pcm, static_cast<int>(written), 1) < 0) {
                break;
            }
        }
    }

    snd_pcm_drain(pcm);
    snd_pcm_close(pcm);
    running_.store(false, std::memory_order_release);
}

} // namespace pa::audio
