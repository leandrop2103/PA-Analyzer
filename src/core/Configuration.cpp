#include "pa_analyzer/core/Configuration.hpp"

#include <QSettings>

#include <algorithm>

namespace pa::core {

void loadConfiguration(AppConfiguration& cfg) {
    QSettings settings("PAAnalyzer", "PAAnalyzer");

    const int langVal = std::clamp(settings.value("ui/languagePref", 0).toInt(), 0, 3);
    cfg.languagePref = static_cast<i18n::LanguagePref>(langVal);
    if (!i18n::hasCliLanguageOverride()) {
        i18n::setLanguagePreference(cfg.languagePref);
    }

    cfg.inputDeviceId = settings.value("audio/inputDeviceId", "").toString().toStdString();
    cfg.outputDeviceId = settings.value("audio/outputDeviceId", "").toString().toStdString();
    cfg.sampleRate = settings.value("audio/sampleRate", 48000).toUInt();
    cfg.wasapiMode = static_cast<audio::WasapiMode>(settings.value("audio/wasapiMode", 0).toInt());
    cfg.channelMode = static_cast<audio::ChannelMode>(settings.value("audio/channelMode", -1).toInt());
    cfg.referenceSource = static_cast<audio::ReferenceSource>(settings.value("audio/referenceSource", 0).toInt());

    cfg.viewMode = static_cast<audio::AnalyzerViewMode>(settings.value("view/mode", 0).toInt());
    cfg.rtaMode = static_cast<dsp::RtaMode>(settings.value("view/rtaMode", 0).toInt());
    cfg.showSpectrogram = settings.value("view/showSpectrogram", true).toBool();
    cfg.infiniteAveraging = settings.value("dsp/infiniteAveraging", false).toBool();

    const std::size_t fft = settings.value("dsp/fftSize", 4096).toULongLong();
    if (fft == 2048 || fft == 4096 || fft == 8192 || fft == 16384) {
        cfg.fftSize = fft;
    }
    cfg.windowType = static_cast<dsp::WindowType>(settings.value("dsp/windowType", 0).toInt());
    cfg.averagingTimeMs = std::clamp(settings.value("dsp/averagingTimeMs", 125.0f).toFloat(), 0.0f, 5000.0f);
    cfg.visualGainDb = std::clamp(settings.value("dsp/visualGainDb", 0.0f).toFloat(), -24.0f, 48.0f);
    cfg.weighting = static_cast<dsp::filters::WeightingCurve>(settings.value("dsp/weighting", 0).toInt());

    cfg.tfAveragingTimeMs = std::clamp(settings.value("tf/averagingTimeMs", 500.0f).toFloat(), 50.0f, 10000.0f);
    cfg.coherenceThreshold = std::clamp(settings.value("tf/coherenceThreshold", 0.35f).toFloat(), 0.0f, 0.95f);
    cfg.referenceDelayMs = std::clamp(settings.value("tf/referenceDelayMs", 0.0f).toFloat(), -500.0f, 500.0f);

    cfg.peakHoldMode = static_cast<dsp::PeakHoldMode>(settings.value("peak/mode", 0).toInt());
    cfg.peakHoldTimeSec = std::clamp(settings.value("peak/holdTimeSec", 2.0f).toFloat(), 0.0f, 30.0f);
    cfg.peakDecayDbPerSec = std::clamp(settings.value("peak/decayDbPerSec", 6.0f).toFloat(), 0.5f, 40.0f);

    cfg.minDb = std::clamp(settings.value("display/minDb", -100.0f).toFloat(), -140.0f, -20.0f);
    cfg.maxDb = std::clamp(settings.value("display/maxDb", 0.0f).toFloat(), -40.0f, 20.0f);

    cfg.splCalibrated = settings.value("spl/calibrated", false).toBool();
    const int savedCalMode = settings.value("spl/calibrationMode", cfg.splCalibrated ? 1 : 0).toInt();
    cfg.splCalibrationMode = cfg.splCalibrated
        ? (savedCalMode == 2 ? audio::SplCalibrationMode::ExternalReference : audio::SplCalibrationMode::AcousticCalibrator)
        : audio::SplCalibrationMode::UncalibratedDbfs;
    cfg.splOffsetDb = std::clamp(settings.value("spl/offsetDb", 120.0f).toFloat(), 40.0f, 180.0f);
    cfg.leqWindowSeconds = std::clamp(settings.value("spl/leqWindowSec", 60).toInt(), 5, 900);
    cfg.splPrimaryMetric = std::clamp(settings.value("spl/primaryMetric", 0).toInt(), 0, 7);
    cfg.splHistorySpanSeconds = std::clamp(settings.value("spl/historySpanSec", 300).toInt(), 60, 900);
    cfg.splVisualAlarmEnabled = settings.value("spl/visualAlarmEnabled", true).toBool();
    cfg.splWarnThresholdDb = std::clamp(settings.value("spl/warnThresholdDb", 95.0f).toFloat(), 40.0f, 135.0f);
    cfg.splLimitThresholdDb = std::clamp(settings.value("spl/limitThresholdDb", 102.0f).toFloat(), 45.0f, 140.0f);
    cfg.splWarnDbfs = std::clamp(settings.value("spl/warnDbfs", -14.0f).toFloat(), -100.0f, -0.5f);
    cfg.splLimitDbfs = std::clamp(settings.value("spl/limitDbfs", -6.0f).toFloat(), -95.0f, 0.0f);

    cfg.pinkNoiseGainDb = std::clamp(
        settings.value("pinkNoise/gainDb", dsp::PinkNoiseGenerator::kDefaultGainDb).toFloat(),
        dsp::PinkNoiseGenerator::kMinGainDb,
        dsp::PinkNoiseGenerator::kMaxGainDb);
    cfg.generatorWaveform = static_cast<dsp::GeneratorWaveform>(settings.value("pinkNoise/waveform", 0).toInt());
    cfg.generatorSineFreqHz = std::clamp(settings.value("pinkNoise/sineFreqHz", 1000.0f).toFloat(), 20.0f, 20000.0f);
}

void saveConfiguration(const AppConfiguration& cfg) {
    QSettings settings("PAAnalyzer", "PAAnalyzer");

    settings.setValue("ui/languagePref", static_cast<int>(cfg.languagePref));
    settings.setValue("audio/inputDeviceId", QString::fromStdString(cfg.inputDeviceId));
    settings.setValue("audio/outputDeviceId", QString::fromStdString(cfg.outputDeviceId));
    settings.setValue("audio/sampleRate", cfg.sampleRate);
    settings.setValue("audio/wasapiMode", static_cast<int>(cfg.wasapiMode));
    settings.setValue("audio/channelMode", static_cast<int>(cfg.channelMode));
    settings.setValue("audio/referenceSource", static_cast<int>(cfg.referenceSource));

    settings.setValue("view/mode", static_cast<int>(cfg.viewMode));
    settings.setValue("view/rtaMode", static_cast<int>(cfg.rtaMode));
    settings.setValue("view/showSpectrogram", cfg.showSpectrogram);
    settings.setValue("dsp/infiniteAveraging", cfg.infiniteAveraging);

    settings.setValue("dsp/fftSize", static_cast<qulonglong>(cfg.fftSize));
    settings.setValue("dsp/windowType", static_cast<int>(cfg.windowType));
    settings.setValue("dsp/averagingTimeMs", cfg.averagingTimeMs);
    settings.setValue("dsp/visualGainDb", cfg.visualGainDb);
    settings.setValue("dsp/weighting", static_cast<int>(cfg.weighting));

    settings.setValue("tf/averagingTimeMs", cfg.tfAveragingTimeMs);
    settings.setValue("tf/coherenceThreshold", cfg.coherenceThreshold);
    settings.setValue("tf/referenceDelayMs", cfg.referenceDelayMs);

    settings.setValue("peak/mode", static_cast<int>(cfg.peakHoldMode));
    settings.setValue("peak/holdTimeSec", cfg.peakHoldTimeSec);
    settings.setValue("peak/decayDbPerSec", cfg.peakDecayDbPerSec);

    settings.setValue("display/minDb", cfg.minDb);
    settings.setValue("display/maxDb", cfg.maxDb);

    settings.setValue("spl/calibrated", cfg.splCalibrated);
    settings.setValue("spl/calibrationMode", static_cast<int>(cfg.splCalibrationMode));
    settings.setValue("spl/offsetDb", cfg.splOffsetDb);
    settings.setValue("spl/leqWindowSec", cfg.leqWindowSeconds);
    settings.setValue("spl/primaryMetric", cfg.splPrimaryMetric);
    settings.setValue("spl/historySpanSec", cfg.splHistorySpanSeconds);
    settings.setValue("spl/visualAlarmEnabled", cfg.splVisualAlarmEnabled);
    settings.setValue("spl/warnThresholdDb", cfg.splWarnThresholdDb);
    settings.setValue("spl/limitThresholdDb", cfg.splLimitThresholdDb);
    settings.setValue("spl/warnDbfs", cfg.splWarnDbfs);
    settings.setValue("spl/limitDbfs", cfg.splLimitDbfs);

    settings.setValue("pinkNoise/gainDb", cfg.pinkNoiseGainDb);
    settings.setValue("pinkNoise/waveform", static_cast<int>(cfg.generatorWaveform));
    settings.setValue("pinkNoise/sineFreqHz", cfg.generatorSineFreqHz);
}

} // namespace pa::core
