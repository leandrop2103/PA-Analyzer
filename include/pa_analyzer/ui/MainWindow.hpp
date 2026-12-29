#pragma once

#include "pa_analyzer/core/AudioEngine.hpp"
#include "pa_analyzer/core/Configuration.hpp"
#include "pa_analyzer/core/RemoteWebServer.hpp"
#include "pa_analyzer/core/TraceManager.hpp"
#include "pa_analyzer/dsp/AgcDetector.hpp"
#include "pa_analyzer/dsp/FFTAnalyzer.hpp"
#include "pa_analyzer/dsp/TransferFunctionAnalyzer.hpp"

#include <QMainWindow>
#include <QTimer>

class QComboBox;
class QDialog;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSlider;
class QWidget;

namespace pa::ui {

class DecibelMeterWidget;
class GitHubUpdater;
class LevelMeterWidget;
class OsmLabDialog;
class PaAlignmentAssistantDialog;
class SpectrogramWidget;
class SpectrumWidget;
class SplHudWidget;

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

signals:
    void languageSwitchRequested();

protected:
    void closeEvent(QCloseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private slots:
    void onStartCapture();
    void onStopCapture();
    void onTogglePause();
    void onTogglePinkNoise();
    void onStopPinkNoise();
    void onPinkNoiseVolumeChanged(int value);
    void onGeneratorWaveformChanged(int index);
    void onGeneratorSineFreqChanged(double hz);

    void onViewModeChanged(int index);
    void onRtaModeChanged(int index);
    void onAveragingPresetChanged(int index);
    void onWeightingChanged(int index);
    void onToggleSpectrogram();

    void onRefSourceChanged(int index);
    void onAutoDelayFind();
    void onManualRefDelayChanged(double ms);
    void onResetTransferFunction();

    void onCaptureTrace();
    void onShowTracesMenu();
    void onToggleFeedbackFinder(bool checked);
    void onOpenAlignmentAssistant();
    void onOpenOsmLab();
    void onOpenSplCalibration();
    void onOpenFloatingDecibelMeter();

    void onClearPeakHold();
    void onResetGraph();
    void onOpenSettings();
    void onOpenRawAudioDialog();
    void onShowLanguageMenu();
    void onOpenAbout();
    void onInputDeviceChanged(int index);
    void onOutputDeviceChanged(int index);
    void onUiTick();
    void onCursorMoved(const QString& readout, bool insidePlot);

private:
    void buildUi();
    void refreshDeviceLists();
    void syncModeVisibility();
    void syncSplWidgetsConfig();
    void updateCaptureStatusUi(const audio::CaptureStatus& status);
    void updatePinkNoiseStatusUi(bool active, const std::string& msg);
    void updateIntegratedMicWarning();

    core::AppConfiguration config_;
    core::AudioEngine engine_;
    core::TraceManager traceManager_;
    core::RemoteWebServer remoteServer_;
    dsp::AgcDetector agcDetector_;
    dsp::SpectrumFrame lastFrame_{};
    dsp::TransferFunctionFrame lastTfFrame_{};
    bool lastRawModeAccepted_{false};
    bool lastSysFxDisabled_{false};
    std::string lastCaptureModeLabel_;
    bool hasSpectrumFrame_{false};
    bool hasTfFrame_{false};
    bool paused_{false};
    bool refreshingDevices_{false};

    // Top bar: Devices & Expanded Signal Generator
    QComboBox* cbInputDevice_{nullptr};
    QComboBox* cbOutputDevice_{nullptr};
    QComboBox* cbWaveform_{nullptr};
    QDoubleSpinBox* spSineFreq_{nullptr};
    QPushButton* btnPinkNoise_{nullptr};
    QPushButton* btnStopPink_{nullptr};
    QSlider* slPinkVol_{nullptr};
    QLabel* lblPinkVol_{nullptr};
    QPushButton* btnRefreshDevs_{nullptr};
    QPushButton* btnLanguage_{nullptr};
    QPushButton* btnRawAudio_{nullptr};
    QPushButton* btnSettings_{nullptr};
    QPushButton* btnAbout_{nullptr};
    GitHubUpdater* updater_{nullptr};
    bool silentUpdateCheckPending_{false};

    // SPL & Leq Traffic-Light Show Monitor Bar
    SplHudWidget* splHud_{nullptr};

    // Smaart Pro Mode / RTA / TF / Traces Toolbar
    QComboBox* cbViewMode_{nullptr};
    QComboBox* cbRtaMode_{nullptr};
    QComboBox* cbAvgPreset_{nullptr};
    QComboBox* cbWeighting_{nullptr};
    QPushButton* btnSpectrogram_{nullptr};

    QWidget* tfControlsBox_{nullptr};
    QComboBox* cbRefSource_{nullptr};
    QPushButton* btnAutoDelay_{nullptr};
    QDoubleSpinBox* spRefDelay_{nullptr};
    QPushButton* btnResetTf_{nullptr};

    QPushButton* btnCaptureTrace_{nullptr};
    QPushButton* btnTracesMenu_{nullptr};
    QPushButton* btnFeedbackFinder_{nullptr};
    QPushButton* btnAlignmentAssistant_{nullptr};
    QPushButton* btnOsmLab_{nullptr};
    PaAlignmentAssistantDialog* assistantDialog_{nullptr};
    OsmLabDialog* osmLabDialog_{nullptr};
    int assistantTickCounter_{0};
    int remoteTickCounter_{0};

    // Plots, Decibel Meter & Bottom Controls
    SpectrumWidget* spectrumWidget_{nullptr};
    SpectrogramWidget* spectrogramWidget_{nullptr};
    DecibelMeterWidget* decibelMeterWidget_{nullptr};
    QDialog* floatingDecibelDialog_{nullptr};
    DecibelMeterWidget* floatingDecibelWidget_{nullptr};
    LevelMeterWidget* levelMeter_{nullptr};

    QPushButton* btnStart_{nullptr};
    QPushButton* btnStop_{nullptr};
    QPushButton* btnPause_{nullptr};
    QPushButton* btnClearPeak_{nullptr};
    QPushButton* btnResetGraph_{nullptr};
    QPushButton* btnClearGuides_{nullptr};
    QPushButton* btnZoomIn_{nullptr};
    QPushButton* btnZoomOut_{nullptr};
    QPushButton* btnFitView_{nullptr};

    QLabel* lblCaptureBadge_{nullptr};
    QLabel* lblPinkBadge_{nullptr};
    QLabel* lblClipBadge_{nullptr};
    QLabel* lblCursorReadout_{nullptr};
    QLabel* lblMicWarning_{nullptr};

    QTimer uiTimer_;
};

} // namespace pa::ui
