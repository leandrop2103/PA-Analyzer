#include "pa_analyzer/audio/AudioInput.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace pa::audio {

namespace {

std::wstring utf8ToWideIn(const std::string& str) {
    if (str.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, nullptr, 0);
    if (needed <= 1) {
        return {};
    }
    std::wstring res(static_cast<std::size_t>(needed - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, res.data(), needed);
    return res;
}

enum class SampleFormat {
    Float32,
    Int16,
    Int24,
    Int32,
    Unsupported
};

SampleFormat detectSampleFormat(const WAVEFORMATEX* fmt) noexcept {
    if (!fmt) {
        return SampleFormat::Unsupported;
    }
    if (fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT && fmt->wBitsPerSample == 32) {
        return SampleFormat::Float32;
    }
    if (fmt->wFormatTag == WAVE_FORMAT_PCM) {
        if (fmt->wBitsPerSample == 16) return SampleFormat::Int16;
        if (fmt->wBitsPerSample == 24) return SampleFormat::Int24;
        if (fmt->wBitsPerSample == 32) return SampleFormat::Int32;
    }
    if (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE && fmt->cbSize >= 22) {
        const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(fmt);
        if (ext->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT && fmt->wBitsPerSample == 32) {
            return SampleFormat::Float32;
        }
        if (ext->SubFormat == KSDATAFORMAT_SUBTYPE_PCM) {
            if (fmt->wBitsPerSample == 16) return SampleFormat::Int16;
            if (fmt->wBitsPerSample == 24) return SampleFormat::Int24;
            if (fmt->wBitsPerSample == 32) return SampleFormat::Int32;
        }
    }
    return SampleFormat::Unsupported;
}

inline float decodeSample(const BYTE* framePtr, std::uint32_t ch, SampleFormat fmt, WORD blockAlign, WORD channels) noexcept {
    const std::uint32_t bytesPerSample = blockAlign / std::max<WORD>(1, channels);
    const BYTE* p = framePtr + ch * bytesPerSample;
    switch (fmt) {
    case SampleFormat::Float32: {
        float v = 0.0f;
        std::memcpy(&v, p, sizeof(float));
        return v;
    }
    case SampleFormat::Int16: {
        std::int16_t v = 0;
        std::memcpy(&v, p, sizeof(std::int16_t));
        return static_cast<float>(v) * (1.0f / 32768.0f);
    }
    case SampleFormat::Int24: {
        std::int32_t v = (static_cast<std::int32_t>(p[0]))
                       | (static_cast<std::int32_t>(p[1]) << 8)
                       | (static_cast<std::int32_t>(static_cast<std::int8_t>(p[2])) << 16);
        return static_cast<float>(v) * (1.0f / 8388608.0f);
    }
    case SampleFormat::Int32: {
        std::int32_t v = 0;
        std::memcpy(&v, p, sizeof(std::int32_t));
        return static_cast<float>(v) * (1.0f / 2147483648.0f);
    }
    case SampleFormat::Unsupported:
        return 0.0f;
    }
    return 0.0f;
}

} // namespace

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
        st.rawModeAccepted = (mode == WasapiMode::Exclusive || mode == WasapiMode::SharedRaw);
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
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool needCoUninit = (comHr == S_OK || comHr == S_FALSE);

    DWORD taskIndex = 0;
    HANDLE mmcssHandle = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);

    HANDLE audioEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::vector<float> monoScratch(8192, 0.0f);
    std::vector<float> refScratch(8192, 0.0f);

    bool firstAttempt = true;
    while (!stopRequested_.load(std::memory_order_acquire)) {
        if (!firstAttempt) {
            reportStatus(CaptureState::Reconnecting, config.mode, activeSampleRate_.load(), activeChannels_.load(),
                         "Dispositivo desconectado — tentando reconectar...");
            for (int i = 0; i < 10 && !stopRequested_.load(std::memory_order_acquire); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            if (stopRequested_.load(std::memory_order_acquire)) {
                break;
            }
        }
        firstAttempt = false;

        ComPtr<IMMDeviceEnumerator> enumerator;
        HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                      IID_PPV_ARGS(&enumerator));
        if (FAILED(hr) || !enumerator) {
            reportStatus(CaptureState::Error, config.mode, 48000, 1, "Falha ao inicializar MMDeviceEnumerator");
            continue;
        }

        ComPtr<IMMDevice> device;
        if (config.deviceId.empty()) {
            hr = enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &device);
        } else {
            const std::wstring wid = utf8ToWideIn(config.deviceId);
            hr = enumerator->GetDevice(wid.c_str(), &device);
        }
        if (FAILED(hr) || !device) {
            reportStatus(CaptureState::DeviceLost, config.mode, activeSampleRate_.load(), activeChannels_.load(),
                         "Dispositivo de entrada indisponível");
            continue;
        }

        ComPtr<IAudioClient> client;
        hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                              reinterpret_cast<void**>(client.GetAddressOf()));
        if (FAILED(hr) || !client) {
            reportStatus(CaptureState::Error, config.mode, activeSampleRate_.load(), activeChannels_.load(),
                         "Falha ao ativar IAudioClient de captura");
            continue;
        }

        WasapiMode actualMode = config.mode;
        // Request RAW mode in SharedRaw to suppress Windows voice APOs (noise suppression/AGC)
        if (actualMode == WasapiMode::SharedRaw) {
            ComPtr<IAudioClient2> client2;
            if (SUCCEEDED(client.As(&client2)) && client2) {
                AudioClientProperties props{};
                props.cbSize = sizeof(AudioClientProperties);
                props.bIsOffload = FALSE;
                props.eCategory = AudioCategory_Other;
                props.Options = AUDCLNT_STREAMOPTIONS_RAW;
                if (FAILED(client2->SetClientProperties(&props))) {
                    actualMode = WasapiMode::Shared;
                }
            } else {
                actualMode = WasapiMode::Shared;
            }
        }

        WAVEFORMATEX* mixFmt = nullptr;
        hr = client->GetMixFormat(&mixFmt);
        if (FAILED(hr) || !mixFmt) {
            reportStatus(CaptureState::Error, actualMode, 48000, 1, "Falha ao obter formato nativo do dispositivo");
            continue;
        }

        WAVEFORMATEXTENSIBLE exclusiveFmt{};
        WAVEFORMATEX* chosenFmt = mixFmt;
        AUDCLNT_SHAREMODE shareMode = AUDCLNT_SHAREMODE_SHARED;

        if (actualMode == WasapiMode::Exclusive) {
            shareMode = AUDCLNT_SHAREMODE_EXCLUSIVE;
            const WORD ch = mixFmt->nChannels;
            const std::array<std::uint32_t, 2> tryRates{config.requestedRate, mixFmt->nSamplesPerSec};
            bool foundExclusive = false;

            for (const auto rate : tryRates) {
                // Prefer Float32, fallback to Int16
                for (const int bits : {32, 16}) {
                    WAVEFORMATEXTENSIBLE wf{};
                    wf.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
                    wf.Format.nChannels = ch;
                    wf.Format.nSamplesPerSec = rate;
                    wf.Format.wBitsPerSample = static_cast<WORD>(bits);
                    wf.Format.nBlockAlign = static_cast<WORD>(ch * (bits / 8));
                    wf.Format.nAvgBytesPerSec = rate * wf.Format.nBlockAlign;
                    wf.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
                    wf.Samples.wValidBitsPerSample = static_cast<WORD>(bits);
                    wf.dwChannelMask = (ch == 1) ? SPEAKER_FRONT_CENTER : (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT);
                    wf.SubFormat = (bits == 32) ? KSDATAFORMAT_SUBTYPE_IEEE_FLOAT : KSDATAFORMAT_SUBTYPE_PCM;

                    if (client->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE,
                                                  reinterpret_cast<const WAVEFORMATEX*>(&wf),
                                                  nullptr) == S_OK) {
                        exclusiveFmt = wf;
                        chosenFmt = reinterpret_cast<WAVEFORMATEX*>(&exclusiveFmt);
                        foundExclusive = true;
                        break;
                    }
                }
                if (foundExclusive) break;
            }

            if (!foundExclusive) {
                // Graceful fallback to SharedRaw
                actualMode = WasapiMode::SharedRaw;
                shareMode = AUDCLNT_SHAREMODE_SHARED;
                chosenFmt = mixFmt;
            }
        }

        const SampleFormat sampleFmt = detectSampleFormat(chosenFmt);
        if (sampleFmt == SampleFormat::Unsupported) {
            CoTaskMemFree(mixFmt);
            reportStatus(CaptureState::Error, actualMode, 48000, 1, "Formato PCM/Float não suportado pelo dispositivo");
            continue;
        }

        const std::uint32_t sampleRate = chosenFmt->nSamplesPerSec;
        const WORD channels = chosenFmt->nChannels;
        const WORD blockAlign = chosenFmt->nBlockAlign;

        REFERENCE_TIME bufferDuration = (shareMode == AUDCLNT_SHAREMODE_EXCLUSIVE)
                                      ? 100000   // 10 ms in 100-ns units
                                      : 300000;  // 30 ms in 100-ns units

        DWORD streamFlags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
        hr = client->Initialize(shareMode, streamFlags, bufferDuration,
                                (shareMode == AUDCLNT_SHAREMODE_EXCLUSIVE) ? bufferDuration : 0,
                                chosenFmt, nullptr);

        if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED && shareMode == AUDCLNT_SHAREMODE_EXCLUSIVE) {
            UINT32 alignedFrames = 0;
            if (SUCCEEDED(client->GetBufferSize(&alignedFrames)) && alignedFrames > 0) {
                bufferDuration = static_cast<REFERENCE_TIME>(
                    (10000000.0 * static_cast<double>(alignedFrames) / static_cast<double>(sampleRate)) + 0.5);
                client.Reset();
                if (SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                               reinterpret_cast<void**>(client.GetAddressOf())))) {
                    hr = client->Initialize(shareMode, streamFlags, bufferDuration, bufferDuration, chosenFmt, nullptr);
                }
            }
        }

        CoTaskMemFree(mixFmt);

        if (FAILED(hr)) {
            reportStatus(CaptureState::Error, actualMode, sampleRate, channels,
                         "Falha ao inicializar stream WASAPI de captura");
            continue;
        }

        if (FAILED(client->SetEventHandle(audioEvent))) {
            reportStatus(CaptureState::Error, actualMode, sampleRate, channels,
                         "Falha ao associar evento de captura WASAPI");
            continue;
        }

        ComPtr<IAudioCaptureClient> captureClient;
        hr = client->GetService(IID_PPV_ARGS(&captureClient));
        if (FAILED(hr) || !captureClient) {
            reportStatus(CaptureState::Error, actualMode, sampleRate, channels,
                         "Falha ao obter IAudioCaptureClient");
            continue;
        }

        hr = client->Start();
        if (FAILED(hr)) {
            reportStatus(CaptureState::Error, actualMode, sampleRate, channels,
                         "Falha ao iniciar captura WASAPI");
            continue;
        }

        const char* modeLabel = (actualMode == WasapiMode::Exclusive)
                                    ? "WASAPI Exclusive (CRU — 0 APOs)"
                                    : (actualMode == WasapiMode::SharedRaw ? "WASAPI Shared [RAW]" : "WASAPI Shared (APOs ativos?)");
        reportStatus(CaptureState::Running, actualMode, sampleRate, channels, modeLabel);

        bool deviceLost = false;
        while (!stopRequested_.load(std::memory_order_acquire) && !deviceLost) {
            const DWORD waitRes = WaitForSingleObject(audioEvent, 250);
            if (waitRes == WAIT_FAILED) {
                deviceLost = true;
                break;
            }
            if (waitRes == WAIT_TIMEOUT) {
                continue;
            }

            UINT32 packetLength = 0;
            hr = captureClient->GetNextPacketSize(&packetLength);
            if (hr == AUDCLNT_E_DEVICE_INVALIDATED || FAILED(hr)) {
                deviceLost = true;
                break;
            }

            while (packetLength > 0 && !stopRequested_.load(std::memory_order_acquire)) {
                BYTE* data = nullptr;
                UINT32 numFrames = 0;
                DWORD flags = 0;

                hr = captureClient->GetBuffer(&data, &numFrames, &flags, nullptr, nullptr);
                if (hr == AUDCLNT_E_DEVICE_INVALIDATED || FAILED(hr)) {
                    deviceLost = true;
                    break;
                }

                if (numFrames > 0) {
                    const std::size_t chunkCap = monoScratch.size();
                    const ChannelMode chMode = channelMode_.load(std::memory_order_relaxed);
                    const ChannelMode refMode = refChannelMode_.load(std::memory_order_relaxed);
                    const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
                    core::LockFreeRingBuffer<float>* refBuf = refRingBuffer_;

                    float blockPeak = 0.0f;
                    double blockSumSq = 0.0;
                    bool blockClip = false;

                    UINT32 processed = 0;
                    while (processed < numFrames) {
                        const std::size_t n = std::min<std::size_t>(numFrames - processed, chunkCap);
                        if (silent) {
                            std::fill_n(monoScratch.data(), n, 0.0f);
                            if (refBuf) std::fill_n(refScratch.data(), n, 0.0f);
                        } else {
                            for (std::size_t i = 0; i < n; ++i) {
                                const BYTE* framePtr = data + (processed + i) * blockAlign;
                                float sample = 0.0f;
                                if (chMode == ChannelMode::MonoMix || channels == 1) {
                                    float acc = 0.0f;
                                    for (WORD c = 0; c < channels; ++c) {
                                        acc += decodeSample(framePtr, c, sampleFmt, blockAlign, channels);
                                    }
                                    sample = acc / static_cast<float>(channels);
                                } else {
                                    const std::uint32_t targetCh = std::min<std::uint32_t>(
                                        static_cast<std::uint32_t>(chMode),
                                        static_cast<std::uint32_t>(channels - 1));
                                    sample = decodeSample(framePtr, targetCh, sampleFmt, blockAlign, channels);
                                }

                                if (refBuf) {
                                    float refS = 0.0f;
                                    if (refMode == ChannelMode::MonoMix || channels == 1) {
                                        refS = sample;
                                    } else {
                                        const std::uint32_t rCh = std::min<std::uint32_t>(
                                            static_cast<std::uint32_t>(refMode),
                                            static_cast<std::uint32_t>(channels - 1));
                                        refS = decodeSample(framePtr, rCh, sampleFmt, blockAlign, channels);
                                    }
                                    refScratch[i] = refS;
                                }

                                const float absS = std::abs(sample);
                                if (absS > blockPeak) blockPeak = absS;
                                if (absS >= 0.999f) blockClip = true;
                                blockSumSq += static_cast<double>(sample) * static_cast<double>(sample);
                                monoScratch[i] = sample;
                            }
                        }

                        const std::size_t pushed = ringBuffer_.push(monoScratch.data(), n);
                        if (refBuf && pushed > 0) {
                            // Push exact same count `pushed` to guarantee sample-lock between Meas & Ref!
                            refBuf->push(refScratch.data(), pushed);
                        }
                        if (pushed < n) {
                            meters_.droppedFrames.fetch_add(n - pushed, std::memory_order_relaxed);
                        }
                        processed += static_cast<UINT32>(n);
                    }

                    const float rms = static_cast<float>(std::sqrt(blockSumSq / std::max<UINT32>(1, numFrames)));
                    const float peakDb = (blockPeak > 1e-7f) ? (20.0f * std::log10(blockPeak)) : -140.0f;
                    const float rmsDb = (rms > 1e-7f) ? (20.0f * std::log10(rms)) : -140.0f;

                    meters_.peakDbfs.store(peakDb, std::memory_order_relaxed);
                    meters_.rmsDbfs.store(rmsDb, std::memory_order_relaxed);
                    if (blockClip) {
                        meters_.clipping.store(true, std::memory_order_relaxed);
                    }
                    meters_.totalFrames.fetch_add(numFrames, std::memory_order_relaxed);
                }

                captureClient->ReleaseBuffer(numFrames);

                hr = captureClient->GetNextPacketSize(&packetLength);
                if (hr == AUDCLNT_E_DEVICE_INVALIDATED || FAILED(hr)) {
                    deviceLost = true;
                    break;
                }
            }
        }

        client->Stop();
        if (deviceLost && !stopRequested_.load(std::memory_order_acquire)) {
            reportStatus(CaptureState::DeviceLost, actualMode, sampleRate, channels,
                         "Dispositivo de entrada desconectado");
        }
    }

    if (audioEvent) {
        CloseHandle(audioEvent);
    }
    if (mmcssHandle) {
        AvRevertMmThreadCharacteristics(mmcssHandle);
    }
    if (needCoUninit) {
        CoUninitialize();
    }
}

} // namespace pa::audio
