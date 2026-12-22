#include "pa_analyzer/audio/AudioDeviceManager.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <mutex>

using Microsoft::WRL::ComPtr;

namespace pa::audio {

namespace {

std::string wideToUtf8(const wchar_t* wstr) {
    if (!wstr || !*wstr) {
        return {};
    }
    const int sizeNeeded = WideCharToMultiByte(CP_UTF8, 0, wstr, -1, nullptr, 0, nullptr, nullptr);
    if (sizeNeeded <= 1) {
        return {};
    }
    std::string result(static_cast<std::size_t>(sizeNeeded - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wstr, -1, result.data(), sizeNeeded, nullptr, nullptr);
    return result;
}

std::wstring utf8ToWide(const std::string& str) {
    if (str.empty()) {
        return {};
    }
    const int sizeNeeded = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, nullptr, 0);
    if (sizeNeeded <= 1) {
        return {};
    }
    std::wstring result(static_cast<std::size_t>(sizeNeeded - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, result.data(), sizeNeeded);
    return result;
}

bool detectIntegratedMicName(const std::string& name) {
    std::string lower;
    lower.reserve(name.size());
    for (unsigned char ch : name) {
        lower.push_back(static_cast<char>(std::tolower(ch)));
    }
    return lower.find("array") != std::string::npos
        || lower.find("internal") != std::string::npos
        || lower.find("integrado") != std::string::npos
        || lower.find("realtek") != std::string::npos
        || lower.find("intel") != std::string::npos
        || lower.find("notebook") != std::string::npos;
}

struct ScopedComInit {
    HRESULT hr{E_FAIL};
    ScopedComInit() {
        hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    }
    ~ScopedComInit() {
        if (hr == S_OK || hr == S_FALSE) {
            CoUninitialize();
        }
    }
};

class NotificationClient final : public IMMNotificationClient {
public:
    explicit NotificationClient(std::function<void(const std::string&, DeviceDirection, bool)> cb)
        : callback_(std::move(cb)) {}

    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount_)); }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG c = static_cast<ULONG>(InterlockedDecrement(&refCount_));
        if (c == 0) {
            delete this;
        }
        return c;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, VOID** ppv) override {
        if (!ppv) {
            return E_POINTER;
        }
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMMNotificationClient)) {
            AddRef();
            *ppv = static_cast<IMMNotificationClient*>(this);
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR pwstrDeviceId, DWORD dwNewState) override {
        if (callback_) {
            const bool active = (dwNewState == DEVICE_STATE_ACTIVE);
            callback_(wideToUtf8(pwstrDeviceId), DeviceDirection::Input, active);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR pwstrDeviceId) override {
        if (callback_) {
            callback_(wideToUtf8(pwstrDeviceId), DeviceDirection::Input, true);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR pwstrDeviceId) override {
        if (callback_) {
            callback_(wideToUtf8(pwstrDeviceId), DeviceDirection::Input, false);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR pwstrDefaultDeviceId) override {
        if (role == eConsole && callback_) {
            const auto dir = (flow == eCapture) ? DeviceDirection::Input : DeviceDirection::Output;
            callback_(wideToUtf8(pwstrDefaultDeviceId), dir, true);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }

private:
    LONG refCount_{1};
    std::function<void(const std::string&, DeviceDirection, bool)> callback_;
};

} // namespace

struct AudioDeviceManager::Impl {
    std::mutex cbMutex;
    DeviceChangeCallback callback;
    ComPtr<IMMDeviceEnumerator> enumerator;
    NotificationClient* notifClient{nullptr};
    bool comInitialized{false};

    Impl() {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        comInitialized = (hr == S_OK || hr == S_FALSE);
        if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                       IID_PPV_ARGS(&enumerator)))) {
            notifClient = new NotificationClient([this](const std::string& id, DeviceDirection dir, bool added) {
                DeviceChangeCallback copy;
                {
                    std::lock_guard<std::mutex> lock(cbMutex);
                    copy = callback;
                }
                if (copy) {
                    copy(id, dir, added);
                }
            });
            enumerator->RegisterEndpointNotificationCallback(notifClient);
        }
    }

    ~Impl() {
        if (enumerator && notifClient) {
            enumerator->UnregisterEndpointNotificationCallback(notifClient);
        }
        if (notifClient) {
            notifClient->Release();
            notifClient = nullptr;
        }
        enumerator.Reset();
        if (comInitialized) {
            CoUninitialize();
        }
    }
};

AudioDeviceManager::AudioDeviceManager() : impl_(std::make_unique<Impl>()) {}
AudioDeviceManager::~AudioDeviceManager() = default;

void AudioDeviceManager::setDeviceChangeCallback(DeviceChangeCallback cb) {
    std::lock_guard<std::mutex> lock(impl_->cbMutex);
    impl_->callback = std::move(cb);
}

std::vector<AudioDeviceInfo> AudioDeviceManager::enumerateDevices(DeviceDirection direction) const {
    ScopedComInit com;
    std::vector<AudioDeviceInfo> devices;

    ComPtr<IMMDeviceEnumerator> enumerator;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(&enumerator)))) {
        return devices;
    }

    const EDataFlow flow = (direction == DeviceDirection::Input) ? eCapture : eRender;

    std::string defaultId;
    ComPtr<IMMDevice> defaultDev;
    if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(flow, eConsole, &defaultDev)) && defaultDev) {
        LPWSTR rawDefId = nullptr;
        if (SUCCEEDED(defaultDev->GetId(&rawDefId)) && rawDefId) {
            defaultId = wideToUtf8(rawDefId);
            CoTaskMemFree(rawDefId);
        }
    }

    ComPtr<IMMDeviceCollection> collection;
    if (FAILED(enumerator->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &collection)) || !collection) {
        return devices;
    }

    UINT count = 0;
    if (FAILED(collection->GetCount(&count))) {
        return devices;
    }

    constexpr std::array<std::uint32_t, 3> kCandidateRates{44100, 48000, 96000};

    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> device;
        if (FAILED(collection->Item(i, &device)) || !device) {
            continue;
        }

        AudioDeviceInfo info;
        info.direction = direction;
        info.isActive = true;

        LPWSTR rawId = nullptr;
        if (SUCCEEDED(device->GetId(&rawId)) && rawId) {
            info.id = wideToUtf8(rawId);
            CoTaskMemFree(rawId);
        }
        info.isDefault = (!defaultId.empty() && info.id == defaultId);

        ComPtr<IPropertyStore> props;
        if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props)) && props) {
            PROPVARIANT varName;
            PropVariantInit(&varName);
            if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &varName)) && varName.vt == VT_LPWSTR) {
                info.name = wideToUtf8(varName.pwszVal);
            }
            PropVariantClear(&varName);

            // Diagnostic check: PKEY_AudioEndpoint_Disable_SysFx
            // {1DA5D803-D492-4EDD-8C23-E0C0FFEE7F0E}, pid 5
            if (direction == DeviceDirection::Input) {
                static const PROPERTYKEY kDisableSysFx = {
                    {0x1da5d803, 0xd492, 0x4edd, {0x8c, 0x23, 0xe0, 0xc0, 0xff, 0xee, 0x7f, 0x0e}}, 5
                };
                PROPVARIANT varFx;
                PropVariantInit(&varFx);
                if (SUCCEEDED(props->GetValue(kDisableSysFx, &varFx))
                    && (varFx.vt == VT_UI4 || varFx.vt == VT_I4)) {
                    info.sysFxDisabled = (varFx.ulVal != 0);
                }
                PropVariantClear(&varFx);
            }
        }
        if (info.name.empty()) {
            info.name = info.id;
        }
        if (direction == DeviceDirection::Input) {
            info.likelyIntegratedMic = detectIntegratedMicName(info.name);
        }

        ComPtr<IAudioClient> client;
        if (SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                       reinterpret_cast<void**>(client.GetAddressOf()))) && client) {
            WAVEFORMATEX* mixFmt = nullptr;
            if (SUCCEEDED(client->GetMixFormat(&mixFmt)) && mixFmt) {
                info.defaultSampleRate = mixFmt->nSamplesPerSec;
                info.maxChannels = std::max<std::uint32_t>(1, mixFmt->nChannels);
                CoTaskMemFree(mixFmt);
            }

            // Always include device's native mix rate plus supported standard rates
            info.supportedSampleRates.push_back(info.defaultSampleRate);
            for (const auto rate : kCandidateRates) {
                if (std::find(info.supportedSampleRates.begin(), info.supportedSampleRates.end(), rate)
                    != info.supportedSampleRates.end()) {
                    continue;
                }
                WAVEFORMATEXTENSIBLE wf{};
                wf.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
                wf.Format.nChannels = static_cast<WORD>(std::min<std::uint32_t>(info.maxChannels, 2));
                wf.Format.nSamplesPerSec = rate;
                wf.Format.wBitsPerSample = 32;
                wf.Format.nBlockAlign = wf.Format.nChannels * 4;
                wf.Format.nAvgBytesPerSec = wf.Format.nSamplesPerSec * wf.Format.nBlockAlign;
                wf.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
                wf.Samples.wValidBitsPerSample = 32;
                wf.dwChannelMask = (wf.Format.nChannels == 1) ? SPEAKER_FRONT_CENTER : (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT);
                wf.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;

                WAVEFORMATEX* closest = nullptr;
                const HRESULT hrEx = client->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE,
                                                               reinterpret_cast<const WAVEFORMATEX*>(&wf),
                                                               nullptr);
                const HRESULT hrSh = client->IsFormatSupported(AUDCLNT_SHAREMODE_SHARED,
                                                               reinterpret_cast<const WAVEFORMATEX*>(&wf),
                                                               &closest);
                if (closest) {
                    CoTaskMemFree(closest);
                }
                if (hrEx == S_OK || hrSh == S_OK) {
                    info.supportedSampleRates.push_back(rate);
                }
            }
            std::sort(info.supportedSampleRates.begin(), info.supportedSampleRates.end());
        } else {
            info.supportedSampleRates = {44100, 48000};
        }

        devices.push_back(std::move(info));
    }

    return devices;
}

bool AudioDeviceManager::isSampleRateSupported(const std::string& deviceId,
                                               DeviceDirection direction,
                                               std::uint32_t sampleRate,
                                               WasapiMode mode) const {
    ScopedComInit com;
    ComPtr<IMMDeviceEnumerator> enumerator;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(&enumerator)))) {
        return false;
    }

    const EDataFlow flow = (direction == DeviceDirection::Input) ? eCapture : eRender;
    ComPtr<IMMDevice> device;
    if (deviceId.empty()) {
        if (FAILED(enumerator->GetDefaultAudioEndpoint(flow, eConsole, &device))) {
            return false;
        }
    } else {
        const std::wstring wid = utf8ToWide(deviceId);
        if (FAILED(enumerator->GetDevice(wid.c_str(), &device))) {
            return false;
        }
    }

    ComPtr<IAudioClient> client;
    if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                reinterpret_cast<void**>(client.GetAddressOf())))) {
        return false;
    }

    WAVEFORMATEX* mixFmt = nullptr;
    if (FAILED(client->GetMixFormat(&mixFmt)) || !mixFmt) {
        return false;
    }
    const WORD channels = mixFmt->nChannels;
    const std::uint32_t mixRate = mixFmt->nSamplesPerSec;
    CoTaskMemFree(mixFmt);

    if (mode != WasapiMode::Exclusive) {
        return sampleRate == mixRate;
    }

    WAVEFORMATEXTENSIBLE wf{};
    wf.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    wf.Format.nChannels = channels;
    wf.Format.nSamplesPerSec = sampleRate;
    wf.Format.wBitsPerSample = 32;
    wf.Format.nBlockAlign = channels * 4;
    wf.Format.nAvgBytesPerSec = sampleRate * wf.Format.nBlockAlign;
    wf.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    wf.Samples.wValidBitsPerSample = 32;
    wf.dwChannelMask = (channels == 1) ? SPEAKER_FRONT_CENTER : (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT);
    wf.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;

    return client->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE,
                                     reinterpret_cast<const WAVEFORMATEX*>(&wf),
                                     nullptr) == S_OK;
}

std::vector<std::uint32_t> AudioDeviceManager::probeSupportedSampleRates(const std::string& deviceId,
                                                                         DeviceDirection direction) const {
    const auto devs = enumerateDevices(direction);
    for (const auto& d : devs) {
        if (deviceId.empty() ? d.isDefault : (d.id == deviceId)) {
            return d.supportedSampleRates;
        }
    }
    return {44100, 48000};
}

} // namespace pa::audio
