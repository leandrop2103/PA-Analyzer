#include "pa_analyzer/audio/AudioOutput.hpp"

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
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace pa::audio {

namespace {

std::wstring utf8ToWideOut(const std::string& str) {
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

bool isFloat32Format(const WAVEFORMATEX* fmt) noexcept {
    if (!fmt) return false;
    if (fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT && fmt->wBitsPerSample == 32) return true;
    if (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE && fmt->cbSize >= 22) {
        const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(fmt);
        return ext->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT && fmt->wBitsPerSample == 32;
    }
    return false;
}

bool isInt16Format(const WAVEFORMATEX* fmt) noexcept {
    if (!fmt) return false;
    if (fmt->wFormatTag == WAVE_FORMAT_PCM && fmt->wBitsPerSample == 16) return true;
    if (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE && fmt->cbSize >= 22) {
        const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(fmt);
        return ext->SubFormat == KSDATAFORMAT_SUBTYPE_PCM && fmt->wBitsPerSample == 16;
    }
    return false;
}

} // namespace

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
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool needCoUninit = (comHr == S_OK || comHr == S_FALSE);

    DWORD taskIndex = 0;
    HANDLE mmcssHandle = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
    HANDLE audioEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  IID_PPV_ARGS(&enumerator));
    if (FAILED(hr) || !enumerator) {
        running_.store(false, std::memory_order_release);
        reportStatus(false, "Falha ao inicializar saída de áudio");
        if (audioEvent) CloseHandle(audioEvent);
        if (mmcssHandle) AvRevertMmThreadCharacteristics(mmcssHandle);
        if (needCoUninit) CoUninitialize();
        return;
    }

    ComPtr<IMMDevice> device;
    if (deviceId.empty()) {
        hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
    } else {
        const std::wstring wid = utf8ToWideOut(deviceId);
        hr = enumerator->GetDevice(wid.c_str(), &device);
    }
    if (FAILED(hr) || !device) {
        running_.store(false, std::memory_order_release);
        reportStatus(false, "Dispositivo de saída indisponível");
        if (audioEvent) CloseHandle(audioEvent);
        if (mmcssHandle) AvRevertMmThreadCharacteristics(mmcssHandle);
        if (needCoUninit) CoUninitialize();
        return;
    }

    ComPtr<IAudioClient> client;
    hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                          reinterpret_cast<void**>(client.GetAddressOf()));
    if (FAILED(hr) || !client) {
        running_.store(false, std::memory_order_release);
        reportStatus(false, "Falha ao ativar dispositivo de saída");
        if (audioEvent) CloseHandle(audioEvent);
        if (mmcssHandle) AvRevertMmThreadCharacteristics(mmcssHandle);
        if (needCoUninit) CoUninitialize();
        return;
    }

    WAVEFORMATEX* mixFmt = nullptr;
    hr = client->GetMixFormat(&mixFmt);
    if (FAILED(hr) || !mixFmt) {
        running_.store(false, std::memory_order_release);
        reportStatus(false, "Falha ao obter formato de saída");
        if (audioEvent) CloseHandle(audioEvent);
        if (mmcssHandle) AvRevertMmThreadCharacteristics(mmcssHandle);
        if (needCoUninit) CoUninitialize();
        return;
    }

    const bool useFloat = isFloat32Format(mixFmt);
    const bool useInt16 = isInt16Format(mixFmt);
    const std::uint32_t sampleRate = mixFmt->nSamplesPerSec;
    const WORD channels = mixFmt->nChannels;

    constexpr REFERENCE_TIME kBufferDuration = 300000; // 30 ms
    hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                            AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                            kBufferDuration, 0, mixFmt, nullptr);
    CoTaskMemFree(mixFmt);

    if (FAILED(hr) || (!useFloat && !useInt16)) {
        running_.store(false, std::memory_order_release);
        reportStatus(false, "Falha ao inicializar stream de saída WASAPI");
        if (audioEvent) CloseHandle(audioEvent);
        if (mmcssHandle) AvRevertMmThreadCharacteristics(mmcssHandle);
        if (needCoUninit) CoUninitialize();
        return;
    }

    client->SetEventHandle(audioEvent);

    ComPtr<IAudioRenderClient> renderClient;
    hr = client->GetService(IID_PPV_ARGS(&renderClient));
    UINT32 bufferFrames = 0;
    if (FAILED(hr) || !renderClient || FAILED(client->GetBufferSize(&bufferFrames))) {
        running_.store(false, std::memory_order_release);
        reportStatus(false, "Falha ao obter IAudioRenderClient");
        if (audioEvent) CloseHandle(audioEvent);
        if (mmcssHandle) AvRevertMmThreadCharacteristics(mmcssHandle);
        if (needCoUninit) CoUninitialize();
        return;
    }

    generator_.prepare(static_cast<double>(sampleRate), 0x5EED1234ABCD9876ULL, periodicFftSize);
    std::vector<float> monoScratch(bufferFrames, 0.0f);

    // Pre-fill initial buffer before starting
    BYTE* preData = nullptr;
    if (SUCCEEDED(renderClient->GetBuffer(bufferFrames, &preData)) && preData) {
        generator_.generateMono(monoScratch.data(), bufferFrames);
        if (loopbackTap_) {
            loopbackTap_->push(monoScratch.data(), bufferFrames);
        }
        if (useFloat) {
            auto* dst = reinterpret_cast<float*>(preData);
            for (UINT32 i = 0; i < bufferFrames; ++i) {
                for (WORD ch = 0; ch < channels; ++ch) {
                    dst[i * channels + ch] = monoScratch[i];
                }
            }
        } else {
            auto* dst = reinterpret_cast<std::int16_t*>(preData);
            for (UINT32 i = 0; i < bufferFrames; ++i) {
                const auto s = static_cast<std::int16_t>(std::clamp(monoScratch[i], -1.0f, 1.0f) * 32767.0f);
                for (WORD ch = 0; ch < channels; ++ch) {
                    dst[i * channels + ch] = s;
                }
            }
        }
        renderClient->ReleaseBuffer(bufferFrames, 0);
    }

    if (FAILED(client->Start())) {
        running_.store(false, std::memory_order_release);
        reportStatus(false, "Falha ao iniciar reprodução Pink Noise");
        if (audioEvent) CloseHandle(audioEvent);
        if (mmcssHandle) AvRevertMmThreadCharacteristics(mmcssHandle);
        if (needCoUninit) CoUninitialize();
        return;
    }

    reportStatus(true, std::string("Gerador ativo: ") + std::string(dsp::generatorWaveformName(generator_.waveform())));

    // Keep rendering until stop requested AND 50 ms fade-out has completed cleanly
    while (!stopRequested_.load(std::memory_order_acquire) || generator_.isOutputActive()) {
        const DWORD waitRes = WaitForSingleObject(audioEvent, 200);
        if (waitRes == WAIT_FAILED) {
            break;
        }

        UINT32 padding = 0;
        hr = client->GetCurrentPadding(&padding);
        if (hr == AUDCLNT_E_DEVICE_INVALIDATED || FAILED(hr)) {
            reportStatus(false, "Saída de áudio desconectada");
            break;
        }

        const UINT32 available = (bufferFrames > padding) ? (bufferFrames - padding) : 0;
        if (available == 0) {
            continue;
        }

        BYTE* data = nullptr;
        hr = renderClient->GetBuffer(available, &data);
        if (hr == AUDCLNT_E_DEVICE_INVALIDATED || FAILED(hr)) {
            reportStatus(false, "Saída de áudio desconectada");
            break;
        }

        generator_.generateMono(monoScratch.data(), available);
        if (loopbackTap_) {
            loopbackTap_->push(monoScratch.data(), available);
        }
        if (useFloat) {
            auto* dst = reinterpret_cast<float*>(data);
            for (UINT32 i = 0; i < available; ++i) {
                for (WORD ch = 0; ch < channels; ++ch) {
                    dst[i * channels + ch] = monoScratch[i];
                }
            }
        } else {
            auto* dst = reinterpret_cast<std::int16_t*>(data);
            for (UINT32 i = 0; i < available; ++i) {
                const auto s = static_cast<std::int16_t>(std::clamp(monoScratch[i], -1.0f, 1.0f) * 32767.0f);
                for (WORD ch = 0; ch < channels; ++ch) {
                    dst[i * channels + ch] = s;
                }
            }
        }
        renderClient->ReleaseBuffer(available, 0);
    }

    client->Stop();
    running_.store(false, std::memory_order_release);
    if (audioEvent) CloseHandle(audioEvent);
    if (mmcssHandle) AvRevertMmThreadCharacteristics(mmcssHandle);
    if (needCoUninit) CoUninitialize();
}

} // namespace pa::audio
