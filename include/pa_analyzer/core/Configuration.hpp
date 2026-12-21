#pragma once

#include "pa_analyzer/audio/AudioTypes.hpp"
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

    // Calibrated SPL & Traffic-Light Show Monitoring
    bool splCalibrated{false};
    float splOffsetDb{120.0f}; ///< Added to dBFS ONLY when `splCalibrated == true`
    int leqWindowSeconds{60};
    float splWarnThresholdDb{98.0f};   ///< Traffic-light Amber threshold (dBA SPL or -12 dBFS)
    float splLimitThresholdDb{103.0f}; ///< Traffic-light Red threshold (dBA SPL or -3 dBFS)

    // Signal Generator (safe initial level!)
    float pinkNoiseGainDb{dsp::PinkNoiseGenerator::kDefaultGainDb};
    dsp::GeneratorWaveform generatorWaveform{dsp::GeneratorWaveform::PinkNoise};
    float generatorSineFreqHz{1000.0f};
};

void loadConfiguration(AppConfiguration& cfg);
void saveConfiguration(const AppConfiguration& cfg);

} // namespace pa::core
