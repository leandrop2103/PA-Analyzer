// PA Analyzer — Native Win32 + Direct2D Zero-DLL Single-File Edition
// Reuses the exact same C++20 WASAPI + DSP/FFT engine as the Qt 6 edition,
// compiled with /MT (static C/C++ runtime) for a true single-file EXE.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include "pa_analyzer/audio/AudioDeviceManager.hpp"
#include "pa_analyzer/audio/AudioInput.hpp"
#include "pa_analyzer/audio/AudioOutput.hpp"
#include "pa_analyzer/core/HotSwapUpdater.hpp"
#include "pa_analyzer/core/I18n.hpp"
#include "pa_analyzer/core/LockFreeRingBuffer.hpp"
#include "pa_analyzer/core/TripleBuffer.hpp"
#include "pa_analyzer/core/Version.hpp"
#include "pa_analyzer/dsp/FFTAnalyzer.hpp"

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <winhttp.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "shell32.lib")

namespace {

// Control IDs
enum CtrlId : int {
    ID_CB_INPUT = 1001,
    ID_CB_OUTPUT,
    ID_BTN_PINK,
    ID_BTN_STOP_PINK,
    ID_SL_PINK_VOL,
    ID_LBL_PINK_VOL,
    ID_BTN_SETTINGS,
    ID_BTN_ABOUT,

    ID_BTN_START,
    ID_BTN_STOP,
    ID_BTN_PAUSE,
    ID_BTN_CLEAR_PEAK,
    ID_BTN_RESET,
    ID_BTN_ZOOM_IN,
    ID_BTN_ZOOM_OUT,
    ID_BTN_FIT,

    // Settings dialog IDs
    ID_SET_RATE = 2001,
    ID_SET_MODE,
    ID_SET_CHAN,
    ID_SET_FFT,
    ID_SET_WIN,
    ID_SET_AVG,
    ID_SET_GAIN,
    ID_SET_PEAK_MODE,
    ID_SET_PEAK_HOLD,
    ID_SET_PEAK_DECAY,
    ID_SET_MIN_DB,
    ID_SET_MAX_DB,
    ID_SET_OK,
    ID_SET_CANCEL,
};

constexpr UINT_PTR kTimerUiId = 1;
constexpr UINT WM_APP_STATUS = WM_APP + 1;

// Dark theme palette matching Qt 6 edition
constexpr COLORREF kRgbBg = RGB(12, 15, 20);
constexpr COLORREF kRgbPanel = RGB(19, 24, 34);
constexpr COLORREF kRgbCtrl = RGB(26, 33, 48);
constexpr COLORREF kRgbText = RGB(230, 236, 245);
constexpr COLORREF kRgbMuted = RGB(141, 155, 179);

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (n <= 1) return {};
    std::wstring w(static_cast<std::size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    return w;
}

std::wstring trW(std::string_view ptKey) {
    return utf8ToWide(pa::core::i18n::trStr(ptKey));
}

std::wstring formatFreqShort(double hz) {
    wchar_t buf[32]{};
    if (hz >= 1000.0) {
        const double khz = hz / 1000.0;
        if (std::abs(khz - std::round(khz)) < 0.05) {
            swprintf_s(buf, L"%.0fk", khz);
        } else {
            swprintf_s(buf, L"%.1fk", khz);
        }
    } else {
        swprintf_s(buf, L"%.0f", hz);
    }
    return buf;
}

std::wstring formatFreqDetailed(double hz) {
    wchar_t buf[48]{};
    if (hz >= 1000.0) {
        swprintf_s(buf, L"%.2f kHz", hz / 1000.0);
    } else {
        swprintf_s(buf, L"%.1f Hz", hz);
    }
    return buf;
}

struct NativeConfig {
    std::string inputDeviceId;
    std::string outputDeviceId;
    std::uint32_t sampleRate{48000};
    pa::audio::WasapiMode wasapiMode{pa::audio::WasapiMode::SharedRaw};
    pa::audio::ChannelMode channelMode{pa::audio::ChannelMode::MonoMix};

    std::size_t fftSize{4096};
    pa::dsp::WindowType windowType{pa::dsp::WindowType::Hann};
    float avgTimeMs{80.0f};
    float visualGainDb{0.0f};

    pa::dsp::PeakHoldMode peakMode{pa::dsp::PeakHoldMode::Infinite};
    float peakHoldSec{2.0f};
    float peakDecayDbSec{6.0f};

    float minDb{-100.0f};
    float maxDb{0.0f};
    float minFreqHz{20.0f};
    float maxFreqHz{20000.0f};

    float pinkGainDb{pa::dsp::PinkNoiseGenerator::kDefaultGainDb};
};

// Lightweight standalone engine (mirrors core::AudioEngine without Qt dependency)
class NativeAudioEngine {
public:
    NativeAudioEngine() : ring_(131072), input_(ring_) {}
    ~NativeAudioEngine() {
        stopPink();
        stopCapture();
    }

    pa::audio::AudioDeviceManager& devices() noexcept { return devMgr_; }
    const pa::audio::AtomicAudioMeters& meters() const noexcept { return input_.meters(); }
    void clearClip() noexcept { input_.meters().clipping.store(false, std::memory_order_relaxed); }
    bool isCapturing() const noexcept { return input_.isRunning(); }
    bool isPinkActive() const noexcept { return output_.isActive(); }

    void setVisualGainDb(float db) noexcept { visualGainDb_.store(db, std::memory_order_relaxed); }
    void setAvgTimeMs(float ms) noexcept { avgTimeMs_.store(ms, std::memory_order_relaxed); }
    void setChannelMode(pa::audio::ChannelMode m) noexcept { input_.setChannelMode(m); }
    void setPeakSettings(pa::dsp::PeakHoldMode m, float hold, float decay) noexcept {
        peakMode_.store(m, std::memory_order_relaxed);
        peakHoldSec_.store(hold, std::memory_order_relaxed);
        peakDecayDbSec_.store(decay, std::memory_order_relaxed);
    }
    void requestPeakClear() noexcept { clearPeak_.store(true, std::memory_order_release); }
    void setPinkGainDb(float db) noexcept { output_.setGainDb(db); }

    void setCaptureStatusCallback(pa::audio::CaptureStatusCallback cb) { input_.setStatusCallback(std::move(cb)); }
    void setRenderStatusCallback(pa::audio::RenderStatusCallback cb) { output_.setStatusCallback(std::move(cb)); }

    bool startCapture(const NativeConfig& cfg) {
        stopCapture();
        ring_.clear();
        setVisualGainDb(cfg.visualGainDb);
        setAvgTimeMs(cfg.avgTimeMs);
        setPeakSettings(cfg.peakMode, cfg.peakHoldSec, cfg.peakDecayDbSec);
        clearPeak_.store(true, std::memory_order_release);

        pa::audio::AudioInputConfig inCfg;
        inCfg.deviceId = cfg.inputDeviceId;
        inCfg.requestedRate = cfg.sampleRate;
        inCfg.mode = cfg.wasapiMode;
        inCfg.channelMode = cfg.channelMode;
        if (!input_.start(inCfg)) return false;

        dspStop_.store(false, std::memory_order_release);
        dspThread_ = std::thread(&NativeAudioEngine::dspMain, this, cfg.fftSize, cfg.windowType);
        return true;
    }

    void stopCapture() {
        dspStop_.store(true, std::memory_order_release);
        if (dspThread_.joinable()) dspThread_.join();
        input_.stop();
    }

    bool startPink(const std::string& outId, float gainDb) { return output_.startPinkNoise(outId, gainDb); }
    void stopPink() { output_.stopPinkNoise(); }

    bool consumeFrame(pa::dsp::SpectrumFrame& out) noexcept {
        if (!triple_.consumeLatest()) return false;
        out = triple_.readBuffer();
        return true;
    }

private:
    void dspMain(std::size_t fftSize, pa::dsp::WindowType winType) {
        pa::dsp::FFTAnalyzer analyzer;
        std::uint32_t rate = input_.activeSampleRate();
        if (rate < 8000) rate = 48000;
        analyzer.prepare(fftSize, static_cast<double>(rate), winType);

        std::vector<float> pull(16384, 0.0f);
        auto lastTime = std::chrono::steady_clock::now();

        while (!dspStop_.load(std::memory_order_acquire)) {
            const std::uint32_t obs = input_.activeSampleRate();
            if (obs >= 8000 && obs != rate) {
                rate = obs;
                analyzer.prepare(fftSize, static_cast<double>(rate), winType);
            }
            analyzer.setVisualGainDb(visualGainDb_.load(std::memory_order_relaxed));
            analyzer.setAveragingTimeMs(avgTimeMs_.load(std::memory_order_relaxed));
            analyzer.peakHold().setMode(peakMode_.load(std::memory_order_relaxed));
            analyzer.peakHold().setHoldTimeSeconds(peakHoldSec_.load(std::memory_order_relaxed));
            analyzer.peakHold().setDecayDbPerSec(peakDecayDbSec_.load(std::memory_order_relaxed));
            if (clearPeak_.exchange(false, std::memory_order_acq_rel)) {
                analyzer.peakHold().reset();
            }

            std::size_t got = 0;
            for (;;) {
                const std::size_t n = ring_.pop(pull.data(), pull.size());
                if (n == 0) break;
                analyzer.pushSamples(pull.data(), n);
                got += n;
            }

            const auto now = std::chrono::steady_clock::now();
            const float dt = std::chrono::duration<float>(now - lastTime).count();
            if (got > 0 && dt >= 0.012f) {
                lastTime = now;
                analyzer.analyze(triple_.writeBuffer(), dt);
                triple_.publish();
            } else if (dt >= 0.050f && input_.state() == pa::audio::CaptureState::Running) {
                lastTime = now;
                analyzer.analyze(triple_.writeBuffer(), dt);
                triple_.publish();
            } else {
                std::this_thread::sleep_for(std::chrono::milliseconds(4));
            }
        }
    }

    pa::audio::AudioDeviceManager devMgr_;
    pa::core::LockFreeRingBuffer<float> ring_;
    pa::audio::AudioInput input_;
    pa::audio::AudioOutput output_;
    pa::core::TripleBuffer<pa::dsp::SpectrumFrame> triple_;
    std::thread dspThread_;
    std::atomic<bool> dspStop_{false};
    std::atomic<float> visualGainDb_{0.0f};
    std::atomic<float> avgTimeMs_{80.0f};
    std::atomic<bool> clearPeak_{false};
    std::atomic<pa::dsp::PeakHoldMode> peakMode_{pa::dsp::PeakHoldMode::Infinite};
    std::atomic<float> peakHoldSec_{2.0f};
    std::atomic<float> peakDecayDbSec_{6.0f};
};

// Global app state
struct AppState {
    HWND hwnd{nullptr};
    HWND hPlot{nullptr};
    HFONT fontUi{nullptr};
    HFONT fontBold{nullptr};
    HFONT fontSmall{nullptr};
    HBRUSH brushBg{nullptr};
    HBRUSH brushPanel{nullptr};
    HBRUSH brushCtrl{nullptr};

    // Controls
    HWND cbIn{nullptr}, cbOut{nullptr};
    HWND btnPink{nullptr}, btnStopPink{nullptr}, slPinkVol{nullptr}, lblPinkVol{nullptr}, btnSettings{nullptr}, btnAbout{nullptr};
    HWND btnStart{nullptr}, btnStop{nullptr}, btnPause{nullptr};
    HWND btnClearPeak{nullptr}, btnReset{nullptr}, btnZoomIn{nullptr}, btnZoomOut{nullptr}, btnFit{nullptr};

    NativeConfig cfg;
    NativeAudioEngine engine;
    std::vector<pa::audio::AudioDeviceInfo> inputDevs;
    std::vector<pa::audio::AudioDeviceInfo> outputDevs;

    pa::dsp::SpectrumFrame frame{};
    bool hasFrame{false};
    bool paused{false};

    std::wstring statusText{L"● PARADO"};
    COLORREF statusColor{RGB(182, 194, 217)};
    std::wstring pinkStatusText{L"PINK NOISE: OFF"};
    bool pinkActive{false};
    std::wstring cursorText{L"Cursor: — Hz  |  — dBFS"};

    // View bounds for Direct2D spectrum plot
    double viewMinFreq{20.0}, viewMaxFreq{20000.0};
    double viewMinDb{-100.0}, viewMaxDb{0.0};

    // Cursor & drag state
    bool cursorInside{false};
    POINT cursorPt{};
    bool dragging{false};
    POINT dragStartPt{};
    double dragMinF{20.0}, dragMaxF{20000.0}, dragMinDb{-100.0}, dragMaxDb{0.0};

    // Direct2D / DirectWrite resources for plot child window
    ID2D1Factory* d2dFactory{nullptr};
    IDWriteFactory* dwFactory{nullptr};
    ID2D1HwndRenderTarget* rt{nullptr};
    ID2D1SolidColorBrush* brush{nullptr};
    IDWriteTextFormat* tfSmall{nullptr};
    IDWriteTextFormat* tfHud{nullptr};
    IDWriteTextFormat* tfBadge{nullptr};

    std::chrono::steady_clock::time_point lastPlotPaint{};
};

AppState gApp;

// Direct2D helper functions
void discardPlotResources() {
    if (gApp.brush) { gApp.brush->Release(); gApp.brush = nullptr; }
    if (gApp.rt) { gApp.rt->Release(); gApp.rt = nullptr; }
}

HRESULT ensurePlotResources() {
    if (gApp.rt && gApp.brush) return S_OK;
    RECT rc{};
    GetClientRect(gApp.hPlot, &rc);
    const D2D1_SIZE_U sz = D2D1::SizeU(
        static_cast<UINT32>(std::max<LONG>(1, rc.right - rc.left)),
        static_cast<UINT32>(std::max<LONG>(1, rc.bottom - rc.top)));
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties();
    props.dpiX = 96.0f;
    props.dpiY = 96.0f;
    HRESULT hr = gApp.d2dFactory->CreateHwndRenderTarget(
        props, D2D1::HwndRenderTargetProperties(gApp.hPlot, sz), &gApp.rt);
    if (SUCCEEDED(hr) && gApp.rt) {
        hr = gApp.rt->CreateSolidColorBrush(D2D1::ColorF(0x090C11), &gApp.brush);
    }
    return hr;
}

D2D1_RECT_F getPlotRect(float w, float h) {
    return D2D1::RectF(56.0f, 26.0f, std::max(70.0f, w - 18.0f), std::max(40.0f, h - 32.0f));
}

double freqToX(double f, const D2D1_RECT_F& p) {
    const double fc = std::clamp(f, 1.0, 100000.0);
    const double lMin = std::log10(gApp.viewMinFreq);
    const double lMax = std::log10(gApp.viewMaxFreq);
    const double t = (std::log10(fc) - lMin) / std::max(1e-6, lMax - lMin);
    return static_cast<double>(p.left) + t * static_cast<double>(p.right - p.left);
}

double xToFreq(double x, const D2D1_RECT_F& p) {
    const double t = std::clamp((x - p.left) / std::max(1.0f, p.right - p.left), 0.0, 1.0);
    const double lMin = std::log10(gApp.viewMinFreq);
    const double lMax = std::log10(gApp.viewMaxFreq);
    return std::pow(10.0, lMin + t * (lMax - lMin));
}

double dbToY(double db, const D2D1_RECT_F& p) {
    const double t = (gApp.viewMaxDb - db) / std::max(1e-6, gApp.viewMaxDb - gApp.viewMinDb);
    return static_cast<double>(p.top) + t * static_cast<double>(p.bottom - p.top);
}

double yToDb(double y, const D2D1_RECT_F& p) {
    const double t = std::clamp((y - p.top) / std::max(1.0f, p.bottom - p.top), 0.0, 1.0);
    return gApp.viewMaxDb - t * (gApp.viewMaxDb - gApp.viewMinDb);
}

float sampleBins(const std::array<float, pa::dsp::kMaxSpectrumBins>& bins, double fLoHz, double fHiHz) {
    const double binW = gApp.frame.binWidthHz;
    if (binW <= 0.0 || gApp.frame.numBins < 2) return static_cast<float>(gApp.viewMinDb);
    const double maxIdx = static_cast<double>(gApp.frame.numBins - 1);
    const double iLoF = fLoHz / binW;
    const double iHiF = fHiHz / binW;
    const std::size_t iLo = static_cast<std::size_t>(std::clamp(std::floor(iLoF), 0.0, maxIdx));
    const std::size_t iHi = static_cast<std::size_t>(std::clamp(std::ceil(iHiF), 0.0, maxIdx));
    if (iHi > iLo + 1) {
        float m = bins[iLo];
        for (std::size_t i = iLo + 1; i <= iHi; ++i) {
            if (bins[i] > m) m = bins[i];
        }
        return m;
    }
    const double fc = 0.5 * (iLoF + iHiF);
    const std::size_t idx0 = static_cast<std::size_t>(std::clamp(std::floor(fc), 0.0, maxIdx - 1));
    const double frac = std::clamp(fc - static_cast<double>(idx0), 0.0, 1.0);
    return static_cast<float>(bins[idx0] * (1.0 - frac) + bins[idx0 + 1] * frac);
}

void drawTextD2D(ID2D1RenderTarget* rt, const std::wstring& txt, IDWriteTextFormat* tf,
                 const D2D1_RECT_F& r, ID2D1Brush* brush,
                 DWRITE_TEXT_ALIGNMENT hAlign = DWRITE_TEXT_ALIGNMENT_LEADING) {
    tf->SetTextAlignment(hAlign);
    rt->DrawTextW(txt.c_str(), static_cast<UINT32>(txt.size()), tf, r, brush);
}

void renderPlot() {
    // Always pull newest FFT frame before rendering so high-rate WM_MOUSEMOVE
    // can never starve WM_TIMER and freeze the live spectrum.
    if (!gApp.paused && gApp.engine.consumeFrame(gApp.frame)) {
        gApp.hasFrame = (gApp.frame.numBins > 2);
    }

    if (FAILED(ensurePlotResources()) || !gApp.rt || !gApp.brush) return;
    ID2D1HwndRenderTarget* rt = gApp.rt;
    ID2D1SolidColorBrush* br = gApp.brush;
    const D2D1_SIZE_F sz = rt->GetSize();
    const D2D1_RECT_F plot = getPlotRect(sz.width, sz.height);

    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0x0C0F14));

    br->SetColor(D2D1::ColorF(0x090C11));
    rt->FillRectangle(plot, br);

    // Horizontal dBFS grid
    const double spanDb = gApp.viewMaxDb - gApp.viewMinDb;
    const double dbStep = (spanDb > 110.0) ? 20.0 : ((spanDb < 45.0) ? 5.0 : 10.0);
    const double firstDb = std::ceil(gApp.viewMinDb / dbStep) * dbStep;
    for (double db = firstDb; db <= gApp.viewMaxDb + 0.01; db += dbStep) {
        const float y = static_cast<float>(dbToY(db, plot));
        if (y < plot.top || y > plot.bottom) continue;
        const bool isRef = (std::abs(db) < 0.01 || std::abs(db + 6.0) < 0.01 || std::abs(db + 20.0) < 0.01);
        br->SetColor(isRef ? D2D1::ColorF(0xFFC107, 0.42f) : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.13f));
        rt->DrawLine(D2D1::Point2F(plot.left, y), D2D1::Point2F(plot.right, y), br, 1.0f);

        br->SetColor(D2D1::ColorF(0x8D9BB3));
        wchar_t lbl[16]{};
        swprintf_s(lbl, L"%.0f", db);
        drawTextD2D(rt, lbl, gApp.tfSmall, D2D1::RectF(4.0f, y - 9.0f, plot.left - 8.0f, y + 9.0f),
                    br, DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    br->SetColor(D2D1::ColorF(0x8D9BB3));
    drawTextD2D(rt, L"dBFS", gApp.tfSmall, D2D1::RectF(4.0f, 4.0f, plot.left - 6.0f, 22.0f),
                br, DWRITE_TEXT_ALIGNMENT_TRAILING);

    // Minor & Major ISO frequency grid
    constexpr std::array<double, 25> kMinor{
        30,40,60,70,80,90,150,300,400,600,700,800,900,1500,3000,4000,6000,7000,8000,9000,12000,14000,16000,18000,20000
    };
    constexpr std::array<double, 13> kMajor{
        20,31.5,50,63,100,125,200,250,500,1000,2000,5000,10000
    };

    br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.055f));
    for (double f : kMinor) {
        if (f <= gApp.viewMinFreq || f >= gApp.viewMaxFreq) continue;
        const float x = static_cast<float>(freqToX(f, plot));
        rt->DrawLine(D2D1::Point2F(x, plot.top), D2D1::Point2F(x, plot.bottom), br, 1.0f);
    }

    float lastX = -100.0f;
    for (double f : kMajor) {
        if (f < gApp.viewMinFreq - 0.1 || f > gApp.viewMaxFreq + 0.1) continue;
        const float x = static_cast<float>(freqToX(f, plot));
        br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f));
        rt->DrawLine(D2D1::Point2F(x, plot.top), D2D1::Point2F(x, plot.bottom), br, 1.0f);
        if (x - lastX >= 36.0f) {
            br->SetColor(D2D1::ColorF(0x8D9BB3));
            drawTextD2D(rt, formatFreqShort(f), gApp.tfSmall,
                        D2D1::RectF(x - 24.0f, plot.bottom + 5.0f, x + 24.0f, plot.bottom + 24.0f),
                        br, DWRITE_TEXT_ALIGNMENT_CENTER);
            lastX = x;
        }
    }
    if (20000.0 <= gApp.viewMaxFreq + 1.0 && 20000.0 >= gApp.viewMinFreq) {
        const float x = static_cast<float>(freqToX(20000.0, plot));
        if (x - lastX >= 28.0f) {
            br->SetColor(D2D1::ColorF(0x8D9BB3));
            drawTextD2D(rt, L"20k", gApp.tfSmall,
                        D2D1::RectF(x - 24.0f, plot.bottom + 5.0f, x + 24.0f, plot.bottom + 24.0f),
                        br, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }

    // Legend & HUD header
    br->SetColor(D2D1::ColorF(0x29B6F6));
    drawTextD2D(rt, L"● Espectro Atual", gApp.tfHud, D2D1::RectF(plot.left + 8, 4, plot.left + 145, 24), br);
    br->SetColor(D2D1::ColorF(0xFF6D3B));
    drawTextD2D(rt, L"● Peak Hold", gApp.tfHud, D2D1::RectF(plot.left + 135, 4, plot.left + 260, 24), br);

    if (gApp.hasFrame && gApp.frame.dominantLevelDb > -120.0f) {
        wchar_t hud[128]{};
        swprintf_s(hud, L"Pico: %s @ %.1f dBFS  |  FFT %zu  |  %.1f kHz  |  Nativo Direct2D",
                   formatFreqDetailed(gApp.frame.dominantFreqHz).c_str(),
                   gApp.frame.dominantLevelDb,
                   gApp.frame.fftSize,
                   gApp.frame.sampleRate / 1000.0);
        br->SetColor(D2D1::ColorF(0xE6ECF5));
        drawTextD2D(rt, hud, gApp.tfHud, D2D1::RectF(plot.left, 4, plot.right - 4, 24),
                    br, DWRITE_TEXT_ALIGNMENT_TRAILING);
    }

    // Plot curves clipped to plot rect
    rt->PushAxisAlignedClip(plot, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    if (gApp.hasFrame) {
        const int plotW = static_cast<int>(plot.right - plot.left);
        if (plotW > 2) {
            ID2D1PathGeometry* liveGeo = nullptr;
            ID2D1PathGeometry* fillGeo = nullptr;
            ID2D1PathGeometry* peakGeo = nullptr;
            gApp.d2dFactory->CreatePathGeometry(&liveGeo);
            gApp.d2dFactory->CreatePathGeometry(&fillGeo);
            gApp.d2dFactory->CreatePathGeometry(&peakGeo);

            ID2D1GeometrySink* ls = nullptr;
            ID2D1GeometrySink* fs = nullptr;
            ID2D1GeometrySink* ps = nullptr;
            liveGeo->Open(&ls);
            fillGeo->Open(&fs);
            peakGeo->Open(&ps);

            fs->BeginFigure(D2D1::Point2F(plot.left, plot.bottom), D2D1_FIGURE_BEGIN_FILLED);
            for (int px = 0; px <= plotW; ++px) {
                const float x = plot.left + static_cast<float>(px);
                const double fLo = xToFreq(x - 0.5, plot);
                const double fHi = xToFreq(x + 0.5, plot);

                const float lDb = sampleBins(gApp.frame.currentDb, fLo, fHi);
                const float ly = static_cast<float>(std::clamp(dbToY(lDb, plot),
                                                               static_cast<double>(plot.top),
                                                               static_cast<double>(plot.bottom)));
                const float pDb = sampleBins(gApp.frame.peakHoldDb, fLo, fHi);
                const float py = static_cast<float>(std::clamp(dbToY(pDb, plot),
                                                               static_cast<double>(plot.top),
                                                               static_cast<double>(plot.bottom)));

                if (px == 0) {
                    ls->BeginFigure(D2D1::Point2F(x, ly), D2D1_FIGURE_BEGIN_HOLLOW);
                    ps->BeginFigure(D2D1::Point2F(x, py), D2D1_FIGURE_BEGIN_HOLLOW);
                } else {
                    ls->AddLine(D2D1::Point2F(x, ly));
                    ps->AddLine(D2D1::Point2F(x, py));
                }
                fs->AddLine(D2D1::Point2F(x, ly));
            }
            ls->EndFigure(D2D1_FIGURE_END_OPEN);
            ps->EndFigure(D2D1_FIGURE_END_OPEN);
            fs->AddLine(D2D1::Point2F(plot.right, plot.bottom));
            fs->EndFigure(D2D1_FIGURE_END_CLOSED);
            ls->Close(); ls->Release();
            ps->Close(); ps->Release();
            fs->Close(); fs->Release();

            // Gradient fill
            D2D1_GRADIENT_STOP stops[2]{
                {0.0f, D2D1::ColorF(0x29B6F6, 0.36f)},
                {1.0f, D2D1::ColorF(0x29B6F6, 0.02f)}
            };
            ID2D1GradientStopCollection* gsc = nullptr;
            rt->CreateGradientStopCollection(stops, 2, &gsc);
            if (gsc) {
                ID2D1LinearGradientBrush* lbr = nullptr;
                rt->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, plot.top), D2D1::Point2F(0, plot.bottom)),
                    gsc, &lbr);
                if (lbr) {
                    rt->FillGeometry(fillGeo, lbr);
                    lbr->Release();
                }
                gsc->Release();
            }

            // Peak Hold curve
            br->SetColor(D2D1::ColorF(0xFF6D3B));
            rt->DrawGeometry(peakGeo, br, 1.4f);

            // Live spectrum curve
            br->SetColor(D2D1::ColorF(0x29B6F6));
            rt->DrawGeometry(liveGeo, br, 1.8f);

            liveGeo->Release();
            fillGeo->Release();
            peakGeo->Release();
        }

        // Crosshair + Tooltip
        if (gApp.cursorInside) {
            const float cx = static_cast<float>(gApp.cursorPt.x);
            const float cy = static_cast<float>(gApp.cursorPt.y);
            br->SetColor(D2D1::ColorF(0xE6ECF5, 0.35f));
            rt->DrawLine(D2D1::Point2F(cx, plot.top), D2D1::Point2F(cx, plot.bottom), br, 1.0f);
            rt->DrawLine(D2D1::Point2F(plot.left, cy), D2D1::Point2F(plot.right, cy), br, 1.0f);

            const double f = xToFreq(cx, plot);
            const float lDb = sampleBins(gApp.frame.currentDb, f * 0.995, f * 1.005);
            const float pDb = sampleBins(gApp.frame.peakHoldDb, f * 0.995, f * 1.005);

            wchar_t tip[128]{};
            swprintf_s(tip, L"%s\nAtual: %.1f dBFS\nPeak: %.1f dBFS",
                       formatFreqDetailed(f).c_str(), lDb, pDb);

            float bx = cx + 14.0f;
            float by = cy - 58.0f;
            const float bw = 132.0f, bh = 50.0f;
            if (bx + bw > plot.right - 4) bx = cx - bw - 14.0f;
            if (by < plot.top + 4) by = cy + 14.0f;

            D2D1_ROUNDED_RECT box = D2D1::RoundedRect(D2D1::RectF(bx, by, bx + bw, by + bh), 5.0f, 5.0f);
            br->SetColor(D2D1::ColorF(0x0F141D, 0.92f));
            rt->FillRoundedRectangle(box, br);
            br->SetColor(D2D1::ColorF(0x29B6F6));
            rt->DrawRoundedRectangle(box, br, 1.0f);
            br->SetColor(D2D1::ColorF(0xE6ECF5));
            drawTextD2D(rt, tip, gApp.tfSmall, D2D1::RectF(bx + 8, by + 5, bx + bw - 6, by + bh - 4), br);
        }
    } else {
        br->SetColor(D2D1::ColorF(0x8D9BB3));
        drawTextD2D(rt, L"Clique em \"Iniciar Captura\" para analisar o espectro em tempo real",
                    gApp.tfHud, plot, br, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    if (gApp.paused) {
        const float cx = 0.5f * (plot.left + plot.right);
        D2D1_ROUNDED_RECT badge = D2D1::RoundedRect(D2D1::RectF(cx - 82, plot.top + 14, cx + 82, plot.top + 44), 6, 6);
        br->SetColor(D2D1::ColorF(0x5E4300, 0.90f));
        rt->FillRoundedRectangle(badge, br);
        br->SetColor(D2D1::ColorF(0xFFB300));
        rt->DrawRoundedRectangle(badge, br, 1.5f);
        br->SetColor(D2D1::ColorF(0xFFF3CC));
        drawTextD2D(rt, L"ANÁLISE PAUSADA", gApp.tfBadge, badge.rect, br, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    rt->PopAxisAlignedClip();

    // Plot border
    br->SetColor(D2D1::ColorF(0x253044));
    rt->DrawRectangle(plot, br, 1.0f);

    const HRESULT hr = rt->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        discardPlotResources();
    }
}

LRESULT CALLBACK PlotWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        renderPlot();
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        if (gApp.rt) {
            gApp.rt->Resize(D2D1::SizeU(LOWORD(lp), HIWORD(lp)));
        }
        return 0;
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&tme);
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        gApp.cursorPt = pt;

        RECT rc{}; GetClientRect(hwnd, &rc);
        const D2D1_RECT_F plot = getPlotRect(static_cast<float>(rc.right), static_cast<float>(rc.bottom));
        gApp.cursorInside = (pt.x >= plot.left && pt.x <= plot.right && pt.y >= plot.top && pt.y <= plot.bottom);

        if (gApp.dragging) {
            const double dx = static_cast<double>(pt.x - gApp.dragStartPt.x);
            const double dy = static_cast<double>(pt.y - gApp.dragStartPt.y);
            const double logSpan = std::log10(gApp.dragMaxF) - std::log10(gApp.dragMinF);
            const double dLog = -dx / std::max(1.0f, plot.right - plot.left) * logSpan;
            double lo = std::log10(gApp.dragMinF) + dLog;
            double hi = std::log10(gApp.dragMaxF) + dLog;
            if (lo < std::log10(20.0)) { hi += std::log10(20.0) - lo; lo = std::log10(20.0); }
            if (hi > std::log10(20000.0)) { lo -= hi - std::log10(20000.0); hi = std::log10(20000.0); }
            gApp.viewMinFreq = std::pow(10.0, lo);
            gApp.viewMaxFreq = std::pow(10.0, hi);

            const double dbSpan = gApp.dragMaxDb - gApp.dragMinDb;
            const double dDb = dy / std::max(1.0f, plot.bottom - plot.top) * dbSpan;
            gApp.viewMinDb = std::clamp(gApp.dragMinDb + dDb, -140.0, -dbSpan);
            gApp.viewMaxDb = gApp.viewMinDb + dbSpan;
        }
        if (gApp.cursorInside) {
            const double f = xToFreq(pt.x, plot);
            const float db = gApp.hasFrame
                ? sampleBins(gApp.frame.currentDb, f * 0.995, f * 1.005)
                : static_cast<float>(yToDb(pt.y, plot));
            wchar_t buf[96]{};
            swprintf_s(buf, L"Cursor: %s  |  %.1f dBFS", formatFreqDetailed(f).c_str(), db);
            gApp.cursorText = buf;
        } else {
            gApp.cursorText = L"Cursor: — Hz  |  — dBFS";
        }
        // Pull fresh FFT data right here too so rapid mouse motion stays fluid & live
        if (!gApp.paused && gApp.engine.consumeFrame(gApp.frame)) {
            gApp.hasFrame = (gApp.frame.numBins > 2);
        }
        // Update cursor readout bar without touching buttons
        RECT prc{};
        GetClientRect(gApp.hwnd, &prc);
        RECT cStrip{prc.right - 290, prc.bottom - 26, prc.right, prc.bottom};
        InvalidateRect(gApp.hwnd, &cStrip, FALSE);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_MOUSELEAVE:
        gApp.cursorInside = false;
        gApp.cursorText = L"Cursor: — Hz  |  — dBFS";
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_LBUTTONDOWN:
        SetCapture(hwnd);
        gApp.dragging = true;
        gApp.dragStartPt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        gApp.dragMinF = gApp.viewMinFreq;
        gApp.dragMaxF = gApp.viewMaxFreq;
        gApp.dragMinDb = gApp.viewMinDb;
        gApp.dragMaxDb = gApp.viewMaxDb;
        return 0;
    case WM_LBUTTONUP:
        if (gApp.dragging) {
            gApp.dragging = false;
            ReleaseCapture();
        }
        return 0;
    case WM_MOUSEWHEEL: {
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd, &pt);
        RECT rc{}; GetClientRect(hwnd, &rc);
        const D2D1_RECT_F plot = getPlotRect(static_cast<float>(rc.right), static_cast<float>(rc.bottom));
        if (pt.x < plot.left || pt.x > plot.right || pt.y < plot.top || pt.y > plot.bottom) return 0;

        const double factor = (GET_WHEEL_DELTA_WPARAM(wp) > 0) ? 0.80 : 1.25;
        if (GET_KEYSTATE_WPARAM(wp) & MK_SHIFT) {
            const double anchor = yToDb(pt.y, plot);
            const double total = std::clamp((gApp.viewMaxDb - gApp.viewMinDb) * factor, 20.0, 140.0);
            const double ratio = (gApp.viewMaxDb - anchor) / std::max(1e-6, gApp.viewMaxDb - gApp.viewMinDb);
            gApp.viewMaxDb = std::clamp(anchor + total * ratio, -20.0, 24.0);
            gApp.viewMinDb = std::clamp(gApp.viewMaxDb - total, -140.0, gApp.viewMaxDb - 20.0);
        } else {
            const double anchor = std::log10(xToFreq(pt.x, plot));
            const double lMin = std::log10(gApp.viewMinFreq);
            const double lMax = std::log10(gApp.viewMaxFreq);
            const double newSpan = std::clamp((lMax - lMin) * factor, 0.3, 3.0);
            const double ratio = (anchor - lMin) / std::max(1e-6, lMax - lMin);
            gApp.viewMinFreq = std::max(20.0, std::pow(10.0, anchor - newSpan * ratio));
            gApp.viewMaxFreq = std::min(20000.0, std::pow(10.0, std::log10(gApp.viewMinFreq) + newSpan));
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void refreshDevices() {
    SendMessageW(gApp.cbIn, CB_RESETCONTENT, 0, 0);
    SendMessageW(gApp.cbOut, CB_RESETCONTENT, 0, 0);

    gApp.inputDevs = gApp.engine.devices().inputDevices();
    int selIn = 0;
    for (int i = 0; i < static_cast<int>(gApp.inputDevs.size()); ++i) {
        std::wstring label = utf8ToWide(gApp.inputDevs[i].name);
        if (gApp.inputDevs[i].isDefault) label += L" (Padrão)";
        SendMessageW(gApp.cbIn, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        if (gApp.inputDevs[i].isDefault) selIn = i;
    }
    if (!gApp.inputDevs.empty()) {
        SendMessageW(gApp.cbIn, CB_SETCURSEL, selIn, 0);
        gApp.cfg.inputDeviceId = gApp.inputDevs[selIn].id;
    }

    gApp.outputDevs = gApp.engine.devices().outputDevices();
    int selOut = 0;
    for (int i = 0; i < static_cast<int>(gApp.outputDevs.size()); ++i) {
        std::wstring label = utf8ToWide(gApp.outputDevs[i].name);
        if (gApp.outputDevs[i].isDefault) label += L" (Padrão)";
        SendMessageW(gApp.cbOut, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        if (gApp.outputDevs[i].isDefault) selOut = i;
    }
    if (!gApp.outputDevs.empty()) {
        SendMessageW(gApp.cbOut, CB_SETCURSEL, selOut, 0);
        gApp.cfg.outputDeviceId = gApp.outputDevs[selOut].id;
    }
}

void layoutMainWindow(int w, int h) {
    constexpr int topH = 62;
    constexpr int botH = 54;
    constexpr int statusH = 26;
    const int pad = 10;

    // Top row
    int x = pad;
    MoveWindow(gApp.cbIn, x, 26, 250, 260, TRUE); x += 260;
    MoveWindow(gApp.cbOut, x, 26, 230, 260, TRUE); x += 242;
    MoveWindow(gApp.btnPink, x, 14, 185, 36, TRUE); x += 193;
    MoveWindow(gApp.btnStopPink, x, 14, 96, 36, TRUE); x += 106;
    MoveWindow(gApp.lblPinkVol, x, 10, 140, 16, TRUE);
    MoveWindow(gApp.slPinkVol, x, 28, 130, 24, TRUE);
    MoveWindow(gApp.btnSettings, std::max(x + 140, w - 216), 14, 122, 36, TRUE);
    MoveWindow(gApp.btnAbout, std::max(x + 268, w - 86), 14, 76, 36, TRUE);

    // Center Direct2D plot
    const int plotY = topH + 4;
    const int plotH = std::max(160, h - topH - botH - statusH - 12);
    MoveWindow(gApp.hPlot, pad, plotY, std::max(200, w - 2 * pad), plotH, TRUE);

    // Bottom bar
    const int by = plotY + plotH + 10;
    x = pad;
    MoveWindow(gApp.btnStart, x, by, 128, 34, TRUE); x += 135;
    MoveWindow(gApp.btnStop, x, by, 76, 34, TRUE); x += 83;
    MoveWindow(gApp.btnPause, x, by, 136, 34, TRUE); x += 148;
    MoveWindow(gApp.btnClearPeak, x, by, 132, 34, TRUE); x += 139;
    MoveWindow(gApp.btnReset, x, by, 120, 34, TRUE); x += 132;
    MoveWindow(gApp.btnZoomIn, x, by, 72, 34, TRUE); x += 79;
    MoveWindow(gApp.btnZoomOut, x, by, 72, 34, TRUE); x += 79;
    MoveWindow(gApp.btnFit, x, by, 76, 34, TRUE);
}

void drawCustomButton(LPDRAWITEMSTRUCT dis) {
    HDC hdc = dis->hDC;
    RECT r = dis->rcItem;
    const int id = static_cast<int>(dis->CtlID);
    const bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    const bool pressed = (dis->itemState & ODS_SELECTED) != 0;

    COLORREF bg = kRgbCtrl;
    COLORREF border = RGB(46, 59, 82);
    COLORREF txt = kRgbText;

    if (id == ID_BTN_START) { bg = RGB(13, 71, 47); border = RGB(0, 200, 83); txt = RGB(217, 255, 232); }
    else if (id == ID_BTN_STOP) { bg = RGB(61, 26, 33); border = RGB(183, 28, 59); txt = RGB(255, 214, 222); }
    else if (id == ID_BTN_PAUSE && gApp.paused) { bg = RGB(94, 67, 0); border = RGB(255, 179, 0); txt = RGB(255, 243, 204); }
    else if (id == ID_BTN_PINK) {
        if (gApp.pinkActive) { bg = RGB(161, 0, 200); border = RGB(243, 166, 255); txt = RGB(255, 255, 255); }
        else { bg = RGB(59, 27, 74); border = RGB(200, 64, 233); txt = RGB(246, 220, 255); }
    }

    if (disabled) { bg = RGB(18, 23, 32); border = RGB(31, 39, 53); txt = RGB(91, 103, 125); }
    else if (pressed) { bg = RGB(std::max(0, (int)GetRValue(bg) - 10), std::max(0, (int)GetGValue(bg) - 10), std::max(0, (int)GetBValue(bg) - 10)); }

    HBRUSH hbr = CreateSolidBrush(bg);
    HPEN hpen = CreatePen(PS_SOLID, (id == ID_BTN_PINK) ? 2 : 1, border);
    HGDIOBJ oldB = SelectObject(hdc, hbr);
    HGDIOBJ oldP = SelectObject(hdc, hpen);
    RoundRect(hdc, r.left, r.top, r.right, r.bottom, 8, 8);
    SelectObject(hdc, oldB);
    SelectObject(hdc, oldP);
    DeleteObject(hbr);
    DeleteObject(hpen);

    wchar_t buf[128]{};
    GetWindowTextW(dis->hwndItem, buf, 128);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, txt);
    SelectObject(hdc, (id == ID_BTN_PINK) ? gApp.fontBold : gApp.fontUi);
    DrawTextW(hdc, buf, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

void drawMeterAndStatus(HDC hdc, int w, int h) {
    RECT rc{};
    rc = {0, 0, w, 62};
    FillRect(hdc, &rc, gApp.brushPanel);

    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, gApp.fontSmall);
    SetTextColor(hdc, kRgbMuted);
    TextOutW(hdc, 10, 9, L"MICROFONE / ENTRADA", 19);
    TextOutW(hdc, 270, 9, L"SAÍDA DE ÁUDIO (PINK NOISE)", 27);

    // Bottom status strip + live input meter
    const int sy = h - 26;
    RECT sr = {0, sy, w, h};
    HBRUSH sb = CreateSolidBrush(RGB(9, 12, 16));
    FillRect(hdc, &sr, sb);
    DeleteObject(sb);

    SelectObject(hdc, gApp.fontSmall);
    SetTextColor(hdc, gApp.statusColor);
    TextOutW(hdc, 12, sy + 5, gApp.statusText.c_str(), static_cast<int>(gApp.statusText.size()));

    SetTextColor(hdc, gApp.pinkActive ? RGB(243, 166, 255) : kRgbMuted);
    TextOutW(hdc, 340, sy + 5, gApp.pinkStatusText.c_str(), static_cast<int>(gApp.pinkStatusText.size()));

    // Live RMS/Peak meter bar on right side of bottom bar
    const auto& m = gApp.engine.meters();
    const float pk = m.peakDbfs.load(std::memory_order_relaxed);
    const float rms = m.rmsDbfs.load(std::memory_order_relaxed);
    const bool clip = m.clipping.load(std::memory_order_relaxed);

    const int mr = w - 260;
    const int mw = 190;
    const int my = h - 72;
    RECT mRect{mr, my, mr + mw, my + 24};
    HBRUSH mBg = CreateSolidBrush(RGB(11, 14, 20));
    FillRect(hdc, &mRect, mBg);
    DeleteObject(mBg);
    float ratio = std::clamp((rms + 60.0f) / 60.0f, 0.0f, 1.0f);
    RECT mFill{mr + 2, my + 2, mr + 2 + static_cast<int>(ratio * (mw - 4)), my + 22};
    HBRUSH fBr = CreateSolidBrush(clip ? RGB(255, 61, 87) : (rms > -12.0f ? RGB(255, 179, 0) : RGB(0, 200, 100)));
    FillRect(hdc, &mFill, fBr);
    DeleteObject(fBr);

    wchar_t mTxt[64]{};
    if (pk <= -100.0f) swprintf_s(mTxt, L"IN: -inf dBFS");
    else swprintf_s(mTxt, L"PK %.1f | RMS %.1f", pk, rms);
    SetTextColor(hdc, kRgbText);
    DrawTextW(hdc, mTxt, -1, &mRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // CLIP badge
    RECT cRect{mr + mw + 8, my, mr + mw + 54, my + 24};
    HBRUSH cBr = CreateSolidBrush(clip ? RGB(213, 0, 41) : RGB(30, 23, 25));
    FillRect(hdc, &cRect, cBr);
    DeleteObject(cBr);
    SetTextColor(hdc, clip ? RGB(255, 255, 255) : RGB(125, 82, 91));
    DrawTextW(hdc, L"CLIP", -1, &cRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    // Cursor readout
    RECT cr{w - 280, sy + 3, w - 12, h - 3};
    SetTextColor(hdc, RGB(41, 182, 246));
    DrawTextW(hdc, gApp.cursorText.c_str(), -1, &cr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
}

// Simple modal Settings dialog (pure Win32)
LRESULT CALLBACK SettingsWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        auto addLbl = [&](const wchar_t* text, int y) {
            HWND h = CreateWindowW(L"STATIC", text, WS_CHILD | WS_VISIBLE, 18, y + 3, 180, 20, hwnd, nullptr, nullptr, nullptr);
            SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(gApp.fontUi), TRUE);
        };
        auto addCombo = [&](int id, int y) {
            HWND h = CreateWindowW(L"COMBOBOX", nullptr, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 205, y, 180, 200,
                                   hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
            SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(gApp.fontUi), TRUE);
            return h;
        };

        int y = 16;
        addLbl(L"Tamanho da FFT:", y);
        HWND cbFft = addCombo(ID_SET_FFT, y);
        for (const wchar_t* s : {L"2048 pontos", L"4096 pontos", L"8192 pontos", L"16384 pontos"})
            SendMessageW(cbFft, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s));
        int fIdx = (gApp.cfg.fftSize == 2048) ? 0 : (gApp.cfg.fftSize == 4096 ? 1 : (gApp.cfg.fftSize == 8192 ? 2 : 3));
        SendMessageW(cbFft, CB_SETCURSEL, fIdx, 0);

        y += 34;
        addLbl(L"Janela FFT:", y);
        HWND cbWin = addCombo(ID_SET_WIN, y);
        for (const wchar_t* s : {L"Hann (Padrão)", L"Hamming", L"Blackman-Harris"})
            SendMessageW(cbWin, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s));
        SendMessageW(cbWin, CB_SETCURSEL, static_cast<int>(gApp.cfg.windowType), 0);

        y += 34;
        addLbl(L"Modo WASAPI:", y);
        HWND cbMode = addCombo(ID_SET_MODE, y);
        for (const wchar_t* s : {L"Shared [RAW]", L"Shared", L"Exclusive"})
            SendMessageW(cbMode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s));
        SendMessageW(cbMode, CB_SETCURSEL, static_cast<int>(gApp.cfg.wasapiMode), 0);

        y += 34;
        addLbl(L"Peak Hold:", y);
        HWND cbPk = addCombo(ID_SET_PEAK_MODE, y);
        SendMessageW(cbPk, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Infinito"));
        SendMessageW(cbPk, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Decaimento (2s / 6 dB/s)"));
        SendMessageW(cbPk, CB_SETCURSEL, static_cast<int>(gApp.cfg.peakMode), 0);

        y += 48;
        HWND bOk = CreateWindowW(L"BUTTON", L"Aplicar", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                                 205, y, 86, 30, hwnd, reinterpret_cast<HMENU>(ID_SET_OK), nullptr, nullptr);
        HWND bCan = CreateWindowW(L"BUTTON", L"Cancelar", WS_CHILD | WS_VISIBLE,
                                  299, y, 86, 30, hwnd, reinterpret_cast<HMENU>(ID_SET_CANCEL), nullptr, nullptr);
        SendMessageW(bOk, WM_SETFONT, reinterpret_cast<WPARAM>(gApp.fontUi), TRUE);
        SendMessageW(bCan, WM_SETFONT, reinterpret_cast<WPARAM>(gApp.fontUi), TRUE);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == ID_SET_OK) {
            constexpr std::array<std::size_t, 4> kSizes{2048, 4096, 8192, 16384};
            const int fi = static_cast<int>(SendMessageW(GetDlgItem(hwnd, ID_SET_FFT), CB_GETCURSEL, 0, 0));
            const int wi = static_cast<int>(SendMessageW(GetDlgItem(hwnd, ID_SET_WIN), CB_GETCURSEL, 0, 0));
            const int mi = static_cast<int>(SendMessageW(GetDlgItem(hwnd, ID_SET_MODE), CB_GETCURSEL, 0, 0));
            const int pi = static_cast<int>(SendMessageW(GetDlgItem(hwnd, ID_SET_PEAK_MODE), CB_GETCURSEL, 0, 0));
            if (fi >= 0 && fi < 4) gApp.cfg.fftSize = kSizes[fi];
            if (wi >= 0 && wi < 3) gApp.cfg.windowType = static_cast<pa::dsp::WindowType>(wi);
            if (mi >= 0 && mi < 3) gApp.cfg.wasapiMode = static_cast<pa::audio::WasapiMode>(mi);
            gApp.cfg.peakMode = (pi == 1) ? pa::dsp::PeakHoldMode::Decay : pa::dsp::PeakHoldMode::Infinite;
            gApp.engine.setPeakSettings(gApp.cfg.peakMode, gApp.cfg.peakHoldSec, gApp.cfg.peakDecayDbSec);
            if (gApp.engine.isCapturing()) gApp.engine.startCapture(gApp.cfg);
            DestroyWindow(hwnd);
            return 0;
        }
        if (LOWORD(wp) == ID_SET_CANCEL) {
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void showNativeAboutAndCheckUpdate() {
    const auto info = pa::core::HotSwapUpdater::checkLatestRelease(/*preferNative=*/true);

    std::wstring updLine;
    if (!info.valid) {
        updLine = L"Status de Atualização: " + utf8ToWide(info.errorMessage);
    } else if (info.isNewer && !info.assetUrl.empty()) {
        updLine = L"🚀 NOVA VERSÃO DISPONÍVEL: " + utf8ToWide(info.tagName)
                + L" (" + utf8ToWide(info.assetName) + L")\n\n"
                + L"Deseja aplicar o HOT-SWAP agora?\n"
                + L"(Baixa com validação SHA-256, troca o .exe no lugar e reabre em ~1s com rollback automático se falhar.)";
    } else if (info.isNewer) {
        updLine = L"🚀 NOVA VERSÃO DISPONÍVEL: " + utf8ToWide(info.tagName)
                + L"\nDeseja abrir a página de releases no GitHub?";
    } else {
        updLine = L"✔ Você já está na versão mais recente (v" + utf8ToWide(pa::core::kAppVersion) + L").";
    }

    std::wstring msg = L"PA Analyzer Pro (Edição Nativa Zero-DLL)\n"
                       L"Versão: v" + utf8ToWide(pa::core::kAppVersion) + L"\n"
                       L"Autor: " + utf8ToWide(pa::core::kAppAuthor) + L"\n"
                       L"Licença: MIT License\n"
                       L"Repositório: " + utf8ToWide(pa::core::kGithubRepoUrl) + L"\n\n"
                       + updLine;

    if (info.valid && info.isNewer && !info.assetUrl.empty()) {
        const int res = MessageBoxW(gApp.hwnd, msg.c_str(), L"Hot-Swap Auto-Update — PA Analyzer Pro", MB_YESNO | MB_ICONQUESTION);
        if (res == IDYES) {
            const std::wstring exePath = pa::core::HotSwapUpdater::currentExecutablePath();
            const auto dl = pa::core::HotSwapUpdater::downloadAndStage(info.assetUrl, info.expectedSha256, exePath, nullptr);
            if (!dl.ok) {
                MessageBoxW(gApp.hwnd, utf8ToWide(dl.errorMessage).c_str(), L"Erro no Hot-Swap", MB_OK | MB_ICONERROR);
                return;
            }
            const auto sw = pa::core::HotSwapUpdater::applySwapAndRestart(exePath, exePath + L".new", L"--hotswap-updated", 900);
            if (!sw.ok) {
                MessageBoxW(gApp.hwnd, utf8ToWide(sw.errorMessage).c_str(), L"Erro no Hot-Swap (Rollback)", MB_OK | MB_ICONERROR);
                return;
            }
            PostMessageW(gApp.hwnd, WM_CLOSE, 0, 0);
        }
        return;
    }

    if (info.valid && info.isNewer) {
        const int res = MessageBoxW(gApp.hwnd, msg.c_str(), L"Sobre — PA Analyzer Pro", MB_YESNO | MB_ICONINFORMATION);
        if (res == IDYES) {
            ShellExecuteW(gApp.hwnd, L"open", utf8ToWide(pa::core::kGithubReleasesUrl).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        return;
    }

    MessageBoxW(gApp.hwnd, msg.c_str(), L"Sobre — PA Analyzer Pro", MB_OK | MB_ICONINFORMATION);
}

void openSettingsDialog() {
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = SettingsWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hbrBackground = gApp.brushPanel;
        wc.lpszClassName = L"PAAnalyzerNativeSettings";
        RegisterClassW(&wc);
        registered = true;
    }
    RECT pr{}; GetWindowRect(gApp.hwnd, &pr);
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, L"PAAnalyzerNativeSettings", L"Configurações — PA Analyzer",
                               WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                               pr.left + 320, pr.top + 200, 420, 250,
                               gApp.hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    BOOL dark = TRUE;
    DwmSetWindowAttribute(dlg, 20, &dark, sizeof(dark));
}

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        gApp.hwnd = hwnd;
        gApp.fontUi = CreateFontW(-13, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        gApp.fontBold = CreateFontW(-13, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        gApp.fontSmall = CreateFontW(-11, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                     OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        gApp.brushBg = CreateSolidBrush(kRgbBg);
        gApp.brushPanel = CreateSolidBrush(kRgbPanel);
        gApp.brushCtrl = CreateSolidBrush(kRgbCtrl);

        // Dark title bar (Windows 10/11)
        BOOL dark = TRUE;
        DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));

        auto mkBtn = [&](const wchar_t* text, int id) {
            HWND b = CreateWindowW(L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                   0, 0, 100, 32, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
            SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(gApp.fontUi), TRUE);
            return b;
        };

        gApp.cbIn = CreateWindowW(L"COMBOBOX", nullptr, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 0, 0, 200, 200,
                                  hwnd, reinterpret_cast<HMENU>(ID_CB_INPUT), nullptr, nullptr);
        gApp.cbOut = CreateWindowW(L"COMBOBOX", nullptr, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 0, 0, 200, 200,
                                   hwnd, reinterpret_cast<HMENU>(ID_CB_OUTPUT), nullptr, nullptr);
        SendMessageW(gApp.cbIn, WM_SETFONT, reinterpret_cast<WPARAM>(gApp.fontSmall), TRUE);
        SendMessageW(gApp.cbOut, WM_SETFONT, reinterpret_cast<WPARAM>(gApp.fontSmall), TRUE);

        gApp.btnPink = mkBtn(trW("GERAR PINK NOISE").c_str(), ID_BTN_PINK);
        gApp.btnStopPink = mkBtn(trW("Parar Pink").c_str(), ID_BTN_STOP_PINK);
        EnableWindow(gApp.btnStopPink, FALSE);
        gApp.lblPinkVol = CreateWindowW(L"STATIC", L"Level: -24.0 dBFS", WS_CHILD | WS_VISIBLE,
                                        0, 0, 120, 18, hwnd, reinterpret_cast<HMENU>(ID_LBL_PINK_VOL), nullptr, nullptr);
        SendMessageW(gApp.lblPinkVol, WM_SETFONT, reinterpret_cast<WPARAM>(gApp.fontSmall), TRUE);
        gApp.slPinkVol = CreateWindowW(TRACKBAR_CLASSW, nullptr, WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS,
                                       0, 0, 120, 24, hwnd, reinterpret_cast<HMENU>(ID_SL_PINK_VOL), nullptr, nullptr);
        SendMessageW(gApp.slPinkVol, TBM_SETRANGE, TRUE, MAKELPARAM(-120, -1));
        SendMessageW(gApp.slPinkVol, TBM_SETPOS, TRUE, static_cast<LPARAM>(gApp.cfg.pinkGainDb * 2));
        gApp.btnSettings = mkBtn(trW("Configurações").c_str(), ID_BTN_SETTINGS);
        gApp.btnAbout = mkBtn(trW("Sobre").c_str(), ID_BTN_ABOUT);

        gApp.btnStart = mkBtn(trW("Iniciar Captura").c_str(), ID_BTN_START);
        gApp.btnStop = mkBtn(trW("Parar").c_str(), ID_BTN_STOP);
        EnableWindow(gApp.btnStop, FALSE);
        gApp.btnPause = mkBtn(trW("Pausar Análise").c_str(), ID_BTN_PAUSE);
        EnableWindow(gApp.btnPause, FALSE);
        gApp.btnClearPeak = mkBtn(trW("Limpar Peak Hold").c_str(), ID_BTN_CLEAR_PEAK);
        gApp.btnReset = mkBtn(trW("Resetar Gráfico").c_str(), ID_BTN_RESET);
        gApp.btnZoomIn = mkBtn(L"Zoom +", ID_BTN_ZOOM_IN);
        gApp.btnZoomOut = mkBtn(L"Zoom -", ID_BTN_ZOOM_OUT);
        gApp.btnFit = mkBtn(trW("Ajustar").c_str(), ID_BTN_FIT);

        // Register Direct2D plot child window
        WNDCLASSW pwc{};
        pwc.lpfnWndProc = PlotWndProc;
        pwc.hInstance = GetModuleHandleW(nullptr);
        pwc.hCursor = LoadCursorW(nullptr, IDC_CROSS);
        pwc.lpszClassName = L"PAAnalyzerD2DPlot";
        RegisterClassW(&pwc);
        gApp.hPlot = CreateWindowW(L"PAAnalyzerD2DPlot", nullptr, WS_CHILD | WS_VISIBLE,
                                   10, 66, 800, 480, hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);

        refreshDevices();
        gApp.engine.devices().setDeviceChangeCallback([hwnd](const std::string&, pa::audio::DeviceDirection, bool) {
            PostMessageW(hwnd, WM_APP_STATUS, 888, 0);
        });

        gApp.engine.setCaptureStatusCallback([hwnd](const pa::audio::CaptureStatus& st) {
            auto* copy = new std::wstring();
            if (st.state == pa::audio::CaptureState::Running) {
                wchar_t b[160]{};
                swprintf_s(b, L"● %s | %u Hz | %u ch", utf8ToWide(st.message).c_str(), st.activeSampleRate, st.activeChannels);
                *copy = b;
            } else {
                *copy = L"● " + utf8ToWide(st.message);
            }
            PostMessageW(hwnd, WM_APP_STATUS, static_cast<WPARAM>(st.state), reinterpret_cast<LPARAM>(copy));
        });
        gApp.engine.setRenderStatusCallback([hwnd](bool active, const std::string& msg) {
            gApp.pinkActive = active;
            gApp.pinkStatusText = utf8ToWide(msg);
            PostMessageW(hwnd, WM_APP_STATUS, 999, active ? 1 : 0);
        });

        SetTimer(hwnd, kTimerUiId, 16, nullptr); // 60 FPS
        return 0;
    }
    case WM_APP_STATUS:
        if (wp == 888) {
            refreshDevices();
            return 0;
        }
        if (wp == 999) {
            const bool active = (lp != 0);
            SetWindowTextW(gApp.btnPink, trW(active ? "PINK NOISE ATIVO" : "GERAR PINK NOISE").c_str());
            EnableWindow(gApp.btnStopPink, active);
            InvalidateRect(gApp.btnPink, nullptr, FALSE);
        } else {
            auto* text = reinterpret_cast<std::wstring*>(lp);
            if (text) {
                gApp.statusText = *text;
                delete text;
            }
            const auto st = static_cast<pa::audio::CaptureState>(wp);
            gApp.statusColor = (st == pa::audio::CaptureState::Running) ? RGB(0, 230, 118)
                             : (st == pa::audio::CaptureState::Error ? RGB(255, 107, 129) : RGB(182, 194, 217));
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_SIZE:
        layoutMainWindow(LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_CTLCOLORSTATIC: {
        HDC hdc = reinterpret_cast<HDC>(wp);
        SetTextColor(hdc, kRgbMuted);
        SetBkColor(hdc, kRgbPanel);
        return reinterpret_cast<LRESULT>(gApp.brushPanel);
    }
    case WM_DRAWITEM:
        drawCustomButton(reinterpret_cast<LPDRAWITEMSTRUCT>(lp));
        return TRUE;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdcScreen = BeginPaint(hwnd, &ps);
        RECT rc{}; GetClientRect(hwnd, &rc);
        const int w = std::max<int>(1, rc.right - rc.left);
        const int h = std::max<int>(1, rc.bottom - rc.top);

        // Double-buffer parent chrome & meter strip to eliminate all flicker
        HDC hdcMem = CreateCompatibleDC(hdcScreen);
        HBITMAP hbm = CreateCompatibleBitmap(hdcScreen, w, h);
        HGDIOBJ oldBm = SelectObject(hdcMem, hbm);
        FillRect(hdcMem, &rc, gApp.brushBg);
        drawMeterAndStatus(hdcMem, w, h);
        BitBlt(hdcScreen, ps.rcPaint.left, ps.rcPaint.top,
               ps.rcPaint.right - ps.rcPaint.left,
               ps.rcPaint.bottom - ps.rcPaint.top,
               hdcMem, ps.rcPaint.left, ps.rcPaint.top, SRCCOPY);
        SelectObject(hdcMem, oldBm);
        DeleteObject(hbm);
        DeleteDC(hdcMem);

        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_HSCROLL:
        if (reinterpret_cast<HWND>(lp) == gApp.slPinkVol) {
            const int pos = static_cast<int>(SendMessageW(gApp.slPinkVol, TBM_GETPOS, 0, 0));
            gApp.cfg.pinkGainDb = static_cast<float>(pos) * 0.5f;
            wchar_t lbl[64]{};
            const auto lang = pa::core::i18n::activeLanguage();
            const wchar_t* prefix = (lang == pa::core::i18n::ActiveLanguage::EnUS) ? L"Level"
                                  : (lang == pa::core::i18n::ActiveLanguage::Es ? L"Nivel" : L"Nível");
            swprintf_s(lbl, L"%s: %.1f dBFS", prefix, gApp.cfg.pinkGainDb);
            SetWindowTextW(gApp.lblPinkVol, lbl);
            gApp.engine.setPinkGainDb(gApp.cfg.pinkGainDb);
        }
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_BTN_START:
            gApp.paused = false;
            SetWindowTextW(gApp.btnPause, trW("Pausar Análise").c_str());
            if (gApp.engine.startCapture(gApp.cfg)) {
                EnableWindow(gApp.btnStart, FALSE);
                EnableWindow(gApp.btnStop, TRUE);
                EnableWindow(gApp.btnPause, TRUE);
            }
            break;
        case ID_BTN_STOP:
            gApp.engine.stopCapture();
            gApp.paused = false;
            SetWindowTextW(gApp.btnPause, trW("Pausar Análise").c_str());
            EnableWindow(gApp.btnStart, TRUE);
            EnableWindow(gApp.btnStop, FALSE);
            EnableWindow(gApp.btnPause, FALSE);
            break;
        case ID_BTN_PAUSE:
            gApp.paused = !gApp.paused;
            SetWindowTextW(gApp.btnPause, trW(gApp.paused ? "Continuar Análise" : "Pausar Análise").c_str());
            InvalidateRect(gApp.btnPause, nullptr, FALSE);
            InvalidateRect(gApp.hPlot, nullptr, FALSE);
            break;
        case ID_BTN_PINK:
            if (gApp.engine.isPinkActive()) gApp.engine.stopPink();
            else gApp.engine.startPink(gApp.cfg.outputDeviceId, gApp.cfg.pinkGainDb);
            break;
        case ID_BTN_STOP_PINK:
            gApp.engine.stopPink();
            break;
        case ID_BTN_CLEAR_PEAK:
            gApp.engine.requestPeakClear();
            break;
        case ID_BTN_RESET:
            gApp.viewMinFreq = 20.0; gApp.viewMaxFreq = 20000.0;
            gApp.viewMinDb = -100.0; gApp.viewMaxDb = 0.0;
            InvalidateRect(gApp.hPlot, nullptr, FALSE);
            break;
        case ID_BTN_ZOOM_IN: {
            const double c = 0.5 * (std::log10(gApp.viewMinFreq) + std::log10(gApp.viewMaxFreq));
            const double hs = std::max(0.15, 0.5 * (std::log10(gApp.viewMaxFreq) - std::log10(gApp.viewMinFreq)) * 0.72);
            gApp.viewMinFreq = std::max(20.0, std::pow(10.0, c - hs));
            gApp.viewMaxFreq = std::min(20000.0, std::pow(10.0, c + hs));
            InvalidateRect(gApp.hPlot, nullptr, FALSE);
            break;
        }
        case ID_BTN_ZOOM_OUT: {
            const double c = 0.5 * (std::log10(gApp.viewMinFreq) + std::log10(gApp.viewMaxFreq));
            const double hs = std::min(1.5, 0.5 * (std::log10(gApp.viewMaxFreq) - std::log10(gApp.viewMinFreq)) * 1.38);
            gApp.viewMinFreq = std::max(20.0, std::pow(10.0, c - hs));
            gApp.viewMaxFreq = std::min(20000.0, std::pow(10.0, c + hs));
            InvalidateRect(gApp.hPlot, nullptr, FALSE);
            break;
        }
        case ID_BTN_FIT:
            if (gApp.hasFrame) {
                float pk = -140.0f;
                for (std::size_t k = 1; k < gApp.frame.numBins; ++k) {
                    pk = std::max(pk, std::max(gApp.frame.currentDb[k], gApp.frame.peakHoldDb[k]));
                }
                gApp.viewMaxDb = std::clamp(std::ceil((pk + 8.0) / 10.0) * 10.0, -40.0, 12.0);
                gApp.viewMinDb = std::max(-130.0, gApp.viewMaxDb - 90.0);
                InvalidateRect(gApp.hPlot, nullptr, FALSE);
            }
            break;
        case ID_BTN_SETTINGS:
            openSettingsDialog();
            break;
        case ID_BTN_ABOUT:
            showNativeAboutAndCheckUpdate();
            break;
        case ID_CB_INPUT:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                const int i = static_cast<int>(SendMessageW(gApp.cbIn, CB_GETCURSEL, 0, 0));
                if (i >= 0 && i < static_cast<int>(gApp.inputDevs.size())) {
                    gApp.cfg.inputDeviceId = gApp.inputDevs[i].id;
                    if (gApp.engine.isCapturing()) gApp.engine.startCapture(gApp.cfg);
                }
            }
            break;
        case ID_CB_OUTPUT:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                const int i = static_cast<int>(SendMessageW(gApp.cbOut, CB_GETCURSEL, 0, 0));
                if (i >= 0 && i < static_cast<int>(gApp.outputDevs.size())) {
                    gApp.cfg.outputDeviceId = gApp.outputDevs[i].id;
                    if (gApp.engine.isPinkActive()) gApp.engine.startPink(gApp.cfg.outputDeviceId, gApp.cfg.pinkGainDb);
                }
            }
            break;
        }
        return 0;
    case WM_LBUTTONDOWN: {
        // Click on meter area clears clipping latch
        RECT rc{}; GetClientRect(hwnd, &rc);
        if (GET_X_LPARAM(lp) >= rc.right - 265 && GET_Y_LPARAM(lp) >= rc.bottom - 76 && GET_Y_LPARAM(lp) <= rc.bottom - 40) {
            gApp.engine.clearClip();
        }
        return 0;
    }
    case WM_TIMER:
        if (wp == kTimerUiId) {
            if (!gApp.paused && gApp.engine.consumeFrame(gApp.frame)) {
                gApp.hasFrame = (gApp.frame.numBins > 2);
                InvalidateRect(gApp.hPlot, nullptr, FALSE);
            }
            // Only repaint the meter & clip badge area on the right (never over buttons!)
            RECT rc{}; GetClientRect(hwnd, &rc);
            RECT meterOnly{rc.right - 270, rc.bottom - 76, rc.right, rc.bottom - 42};
            InvalidateRect(hwnd, &meterOnly, FALSE);
        }
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd, kTimerUiId);
        gApp.engine.stopPink();
        gApp.engine.stopCapture();
        discardPlotResources();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int /*nCmdShow*/) {
    pa::core::HotSwapUpdater::cleanupStaleFiles();
    {
        DWORD langPref = 0;
        DWORD cb = sizeof(langPref);
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\PAAnalyzer\\PAAnalyzer\\ui", L"languagePref",
                         RRF_RT_REG_DWORD, nullptr, &langPref, &cb) == ERROR_SUCCESS && langPref <= 3) {
            pa::core::i18n::setLanguagePreference(static_cast<pa::core::i18n::LanguagePref>(langPref));
        } else {
            pa::core::i18n::setLanguagePreference(pa::core::i18n::LanguagePref::SystemAuto);
        }
    }
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_BAR_CLASSES};
    InitCommonControlsEx(&icc);

    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &gApp.d2dFactory);
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                        reinterpret_cast<IUnknown**>(&gApp.dwFactory));
    if (gApp.dwFactory) {
        gApp.dwFactory->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                         11.0f, L"pt-BR", &gApp.tfSmall);
        gApp.dwFactory->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_BOLD,
                                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                         12.0f, L"pt-BR", &gApp.tfHud);
        gApp.dwFactory->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_BOLD,
                                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                         13.0f, L"pt-BR", &gApp.tfBadge);
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInst;
    wc.hIcon = static_cast<HICON>(LoadImageW(hInst, L"IDI_ICON1", IMAGE_ICON, 0, 0, LR_DEFAULTSIZE));
    wc.hIconSm = static_cast<HICON>(LoadImageW(hInst, L"IDI_ICON1", IMAGE_ICON, 16, 16, 0));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"PAAnalyzerNativeMain";
    RegisterClassExW(&wc);

    const std::wstring winTitle = L"PA Analyzer Pro v" + utf8ToWide(pa::core::kAppVersion)
                                + trW(" (Nativo Zero-DLL) — Análise de Espectro & Alinhamento de PA");
    HWND hwnd = CreateWindowExW(
        0, L"PAAnalyzerNativeMain",
        winTitle.c_str(),
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, 1320, 760,
        nullptr, nullptr, hInst, nullptr);

    ShowWindow(hwnd, SW_SHOWMAXIMIZED);
    UpdateWindow(hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (gApp.tfSmall) gApp.tfSmall->Release();
    if (gApp.tfHud) gApp.tfHud->Release();
    if (gApp.tfBadge) gApp.tfBadge->Release();
    if (gApp.dwFactory) gApp.dwFactory->Release();
    if (gApp.d2dFactory) gApp.d2dFactory->Release();
    return static_cast<int>(msg.wParam);
}
