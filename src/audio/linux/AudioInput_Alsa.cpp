#include "pa_analyzer/audio/AudioInput.hpp"

#include <alsa/asoundlib.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <vector>

namespace pa::audio {

AudioInput::AudioInput(core::LockFreeRingBuffer<float>& ringBuffer,
                       core::LockFreeRingBuffer<float>* refRingBuffer)
    : ringBuffer_(ringBuffer)
    , refRingBuffer_(refRingBuffer) {}

AudioInput::~AudioInput() {
    stop();
}

void AudioInput::reportStatus(CaptureState state, WasapiMode mode, std::uint32_t rate, std::uint32_t channels, const std::string& msg) {
    state_.store(state, std::memory_order_release);
    activeMode_.store(mode, std::memory_order_relaxed);
    activeSampleRate_.store(rate, std::memory_order_relaxed);
    activeChannels_.store(channels, std::memory_order_relaxed);
    if (statusCallback_) {
        CaptureStatus st;
        st.state = state;
        st.activeMode = mode;
        st.activeSampleRate = rate;
        st.activeChannels = channels;
        st.rawModeAccepted = true;
        st.sysFxDisabled = true;
        st.message = msg;
        statusCallback_(st);
    }
}

bool AudioInput::start(const AudioInputConfig& config) {
    stop();
    meters_.reset();
    channelMode_.store(config.channelMode, std::memory_order_relaxed);
    refChannelMode_.store(config.referenceChannel, std::memory_order_relaxed);
    stopRequested_.store(false, std::memory_order_release);
    running_.store(true, std::memory_order_release);
    worker_ = std::thread(&AudioInput::captureThreadMain, this, config);
    return true;
}

void AudioInput::stop() {
    stopRequested_.store(true, std::memory_order_release);
    if (worker_.joinable()) {
        worker_.join();
    }
    running_.store(false, std::memory_order_release);
    reportStatus(CaptureState::Stopped, activeMode_.load(), activeSampleRate_.load(), activeChannels_.load(), "Captura parada");
}

void AudioInput::captureThreadMain(AudioInputConfig config) {
    const std::string devName = config.deviceId.empty() ? "default" : config.deviceId;
    constexpr snd_pcm_uframes_t kPeriodFrames = 512;

    while (!stopRequested_.load(std::memory_order_acquire)) {
        snd_pcm_t* pcm = nullptr;
        int err = snd_pcm_open(&pcm, devName.c_str(), SND_PCM_STREAM_CAPTURE, 0);
        if (err < 0 || !pcm) {
            reportStatus(CaptureState::DeviceLost, config.mode, config.requestedRate, 2,
                         std::string("ALSA indisponível: ") + snd_strerror(err));
            for (int i = 0; i < 10 && !stopRequested_.load(std::memory_order_acquire); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            continue;
        }

        unsigned int rate = config.requestedRate > 8000 ? config.requestedRate : 48000;
        unsigned int channels = 2;

        snd_pcm_hw_params_t* hw = nullptr;
        snd_pcm_hw_params_alloca(&hw);
        snd_pcm_hw_params_any(pcm, hw);
        snd_pcm_hw_params_set_access(pcm, hw, SND_PCM_ACCESS_RW_INTERLEAVED);
        snd_pcm_hw_params_set_format(pcm, hw, SND_PCM_FORMAT_FLOAT_LE);
        snd_pcm_hw_params_set_rate_near(pcm, hw, &rate, nullptr);
        if (snd_pcm_hw_params_set_channels_near(pcm, hw, &channels) < 0 || channels == 0) {
            channels = 1;
        }
        snd_pcm_uframes_t period = kPeriodFrames;
        snd_pcm_hw_params_set_period_size_near(pcm, hw, &period, nullptr);
        snd_pcm_uframes_t bufSize = period * 4;
        snd_pcm_hw_params_set_buffer_size_near(pcm, hw, &bufSize);

        err = snd_pcm_hw_params(pcm, hw);
        if (err < 0) {
            snd_pcm_close(pcm);
            reportStatus(CaptureState::Error, config.mode, rate, channels,
                         std::string("ALSA hw_params erro: ") + snd_strerror(err));
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            continue;
        }

        snd_pcm_prepare(pcm);
        reportStatus(CaptureState::Running, WasapiMode::Exclusive, rate, channels,
                     "ALSA CRU (" + devName + ")");

        std::vector<float> interleaved(period * channels, 0.0f);
        std::vector<float> mono(period, 0.0f);
        std::vector<float> ref(period, 0.0f);

        while (!stopRequested_.load(std::memory_order_acquire)) {
            const snd_pcm_sframes_t frames = snd_pcm_readi(pcm, interleaved.data(), period);
            if (frames == -EPIPE) {
                snd_pcm_prepare(pcm);
                continue;
            }
            if (frames < 0) {
                if (snd_pcm_recover(pcm, static_cast<int>(frames), 1) < 0) {
                    reportStatus(CaptureState::DeviceLost, config.mode, rate, channels,
                                 "Dispositivo ALSA desconectado");
                    break;
                }
                continue;
            }

            const std::size_t n = static_cast<std::size_t>(frames);
            const ChannelMode chMode = channelMode_.load(std::memory_order_relaxed);
            const ChannelMode refMode = refChannelMode_.load(std::memory_order_relaxed);
            core::LockFreeRingBuffer<float>* refBuf = refRingBuffer_;

            float blockPeak = 0.0f;
            double blockSumSq = 0.0;
            bool blockClip = false;

            for (std::size_t i = 0; i < n; ++i) {
                const float* fr = interleaved.data() + i * channels;
                float s = 0.0f;
                if (chMode == ChannelMode::MonoMix || channels == 1) {
                    float acc = 0.0f;
                    for (unsigned int c = 0; c < channels; ++c) acc += fr[c];
                    s = acc / static_cast<float>(channels);
                } else {
                    const unsigned int targetCh = std::min(static_cast<unsigned int>(chMode), channels - 1);
                    s = fr[targetCh];
                }

                if (refBuf) {
                    if (refMode == ChannelMode::MonoMix || channels == 1) {
                        ref[i] = s;
                    } else {
                        const unsigned int rCh = std::min(static_cast<unsigned int>(refMode), channels - 1);
                        ref[i] = fr[rCh];
                    }
                }

                const float absS = std::abs(s);
                if (absS > blockPeak) blockPeak = absS;
                if (absS >= 0.999f) blockClip = true;
                blockSumSq += static_cast<double>(s) * static_cast<double>(s);
                mono[i] = s;
            }

            const std::size_t pushed = ringBuffer_.push(mono.data(), n);
            if (refBuf && pushed > 0) {
                refBuf->push(ref.data(), pushed);
            }
            if (pushed < n) {
                meters_.droppedFrames.fetch_add(n - pushed, std::memory_order_relaxed);
            }

            const float rms = static_cast<float>(std::sqrt(blockSumSq / std::max<std::size_t>(1, n)));
            meters_.peakDbfs.store(blockPeak > 1e-7f ? 20.0f * std::log10(blockPeak) : -140.0f, std::memory_order_relaxed);
            meters_.rmsDbfs.store(rms > 1e-7f ? 20.0f * std::log10(rms) : -140.0f, std::memory_order_relaxed);
            if (blockClip) meters_.clipping.store(true, std::memory_order_relaxed);
            meters_.totalFrames.fetch_add(n, std::memory_order_relaxed);
        }

        snd_pcm_close(pcm);
    }
}

} // namespace pa::audio
