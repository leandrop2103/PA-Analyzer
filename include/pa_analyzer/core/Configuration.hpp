#pragma once

#include "pa_analyzer/audio/AudioTypes.hpp"
#include "pa_analyzer/core/I18n.hpp"
#include "pa_analyzer/dsp/FractionalOctave.hpp"
#include "pa_analyzer/dsp/PeakHold.hpp"
#include "pa_analyzer/dsp/PinkNoiseGenerator.hpp"
#include "pa_analyzer/dsp/WindowFunctions.hpp"
#include "pa_analyzer/dsp/filters/WeightingCurves.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

namespace pa::core {

struct AppConfiguration {
    // UI Language (defaults to automatic OS language detection)
    i18n::LanguagePref languagePref{i18n::LanguagePref::SystemAuto};

    // Audio I/O
    std::string inputDeviceId;
    std::string outputDeviceId;
    std::uint32_t sampleRate{48000};
    audio::WasapiMode wasapiMode{audio::WasapiMode::SharedRaw};
    audio::ChannelMode channelMode{audio::ChannelMode::Channel0};
    audio::ReferenceSource referenceSource{audio::ReferenceSource::InputChannel1};

    // Active View & RTA Pro
    audio::AnalyzerViewMode viewMode{audio::AnalyzerViewMode::RtaSpectrum};
    dsp::RtaMode rtaMode{dsp::RtaMode::RawFft};
    bool showSpectrogram{true};
    bool infiniteAveraging{false};

    // FFT / DSP
    std::size_t fftSize{4096};
    dsp::WindowType windowType{dsp::WindowType::Hann};
    float averagingTimeMs{125.0f}; // Fast (125 ms) default
    float visualGainDb{0.0f};
    dsp::filters::WeightingCurve weighting{dsp::filters::WeightingCurve::Z};

    // Dual-Channel Transfer Function
    float tfAveragingTimeMs{500.0f};
    float coherenceThreshold{0.35f}; ///< Coherence blanking below 35%
    float referenceDelayMs{0.0f};

    // Peak Hold
    dsp::PeakHoldMode peakHoldMode{dsp::PeakHoldMode::Infinite};
    float peakHoldTimeSec{2.0f};
    float peakDecayDbPerSec{6.0f};

    // Display ranges
    float minDb{-100.0f};
    float maxDb{0.0f};
    float minFreqHz{20.0f};
    float maxFreqHz{20000.0f};

    // Calibrated SPL, Decibel Meter & Configurable Alarm Limits
    bool splCalibrated{false};
    audio::SplCalibrationMode splCalibrationMode{audio::SplCalibrationMode::UncalibratedDbfs};
    float splOffsetDb{120.0f}; ///< Added to dBFS ONLY when `splCalibrated == true`
    int leqWindowSeconds{60};
    int splPrimaryMetric{0};           ///< 0=dBA Fast, 1=dBA Slow, 2=LAeq, 3=dBC Fast, 4=dBC Slow, 5=LCeq, 6=dBZ Fast, 7=Peak C
    int splHistorySpanSeconds{300};    ///< 60s, 300s (5m), or 900s (15m)
    bool splVisualAlarmEnabled{true};  ///< Pulsing red visual alarm when active metric >= limit
    float splWarnThresholdDb{95.0f};   ///< Amber warning threshold in calibrated/estimated dB SPL
    float splLimitThresholdDb{102.0f}; ///< Red alarm limit in calibrated/estimated dB SPL
    float splWarnDbfs{-14.0f};         ///< Amber warning threshold when operating in uncalibrated dBFS
    float splLimitDbfs{-6.0f};         ///< Red alarm limit when operating in uncalibrated dBFS

    // Signal Generator (safe initial level!)
    float pinkNoiseGainDb{dsp::PinkNoiseGenerator::kDefaultGainDb};
    dsp::GeneratorWaveform generatorWaveform{dsp::GeneratorWaveform::PinkNoise};
    float generatorSineFreqHz{1000.0f};
};

void loadConfiguration(AppConfiguration& cfg);
void saveConfiguration(const AppConfiguration& cfg);

} // namespace pa::core
