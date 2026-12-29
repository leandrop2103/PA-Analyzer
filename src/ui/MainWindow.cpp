#include "pa_analyzer/ui/MainWindow.hpp"

#include "pa_analyzer/core/I18n.hpp"
#include "pa_analyzer/core/Version.hpp"
#include "pa_analyzer/dsp/PaAlignmentTools.hpp"
#include "pa_analyzer/ui/AboutUpdateDialog.hpp"
#include "pa_analyzer/ui/DecibelMeterWidget.hpp"
#include "pa_analyzer/ui/LevelMeterWidget.hpp"
#include "pa_analyzer/ui/OsmLabDialog.hpp"
#include "pa_analyzer/ui/PaAlignmentAssistantDialog.hpp"
#include "pa_analyzer/ui/SettingsDialog.hpp"
#include "pa_analyzer/ui/SpectrogramWidget.hpp"
#include "pa_analyzer/ui/SpectrumWidget.hpp"
#include "pa_analyzer/ui/SplHudWidget.hpp"
#include "pa_analyzer/ui/UiTr.hpp"

#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMetaObject>
#include <QProcess>
#include <QPushButton>
#include <QSlider>
#include <QStatusBar>
#include <QStyle>
#include <QVBoxLayout>

#include <cmath>

namespace pa::ui {

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
    , updater_(new GitHubUpdater(this)) {
    core::loadConfiguration(config_);
    setWindowTitle(trUi("%1 v%2 — RTA, Espectrograma, Função de Transferência & SPL/Leq")
                       .arg(QString::fromUtf8(core::kAppName), QString::fromUtf8(core::kAppVersion)));
    resize(1440, 860);
    setMinimumSize(1080, 680);

    buildUi();
    refreshDeviceLists();
    syncModeVisibility();

    // Silent automatic GitHub update check 2.5 seconds after startup
    connect(updater_, &GitHubUpdater::releaseChecked, this, [this](const ReleaseInfo& info) {
        if (!silentUpdateCheckPending_) return;
        silentUpdateCheckPending_ = false;
        if (info.valid && info.isNewer) {
            AboutDialog dlg(updater_, engine_.isCapturing(), this);
            dlg.presentReleaseResult(info);
            dlg.exec();
        }
    });
    if (GitHubUpdater::autoCheckEnabled()) {
        QTimer::singleShot(2500, this, [this]() {
            silentUpdateCheckPending_ = true;
            updater_->checkLatestRelease();
        });
    }

    engine_.setSplCalibration(config_.splCalibrated, config_.splOffsetDb);
    engine_.setLeqWindowSeconds(config_.leqWindowSeconds);
    syncSplWidgetsConfig();

    engine_.setCaptureStatusCallback([this](const audio::CaptureStatus& status) {
        QMetaObject::invokeMethod(this, [this, status]() {
            updateCaptureStatusUi(status);
        }, Qt::QueuedConnection);
    });

    engine_.setRenderStatusCallback([this](bool active, const std::string& msg) {
        QMetaObject::invokeMethod(this, [this, active, msg]() {
            updatePinkNoiseStatusUi(active, msg);
        }, Qt::QueuedConnection);
    });

    engine_.deviceManager().setDeviceChangeCallback([this](const std::string&, audio::DeviceDirection, bool) {
        QMetaObject::invokeMethod(this, [this]() {
            refreshDeviceLists();
        }, Qt::QueuedConnection);
    });

    connect(&uiTimer_, &QTimer::timeout, this, &MainWindow::onUiTick);
    uiTimer_.start(16); // ~60 FPS UI loop

    // Remote Wi-Fi tablet/phone control actions
    connect(&remoteServer_, &core::RemoteWebServer::remoteResetPeakHoldRequested, this, &MainWindow::onClearPeakHold);
    connect(&remoteServer_, &core::RemoteWebServer::remoteResetLeqRequested, this, [this]() {
        engine_.requestSplReset();
        if (decibelMeterWidget_) decibelMeterWidget_->resetSessionStats();
        if (floatingDecibelWidget_) floatingDecibelWidget_->resetSessionStats();
    });
    connect(&remoteServer_, &core::RemoteWebServer::remoteCaptureTraceRequested, this, &MainWindow::onCaptureTrace);
}

MainWindow::~MainWindow() {
    uiTimer_.stop();
    engine_.stopPinkNoise();
    engine_.stopCapture();
}

void MainWindow::closeEvent(QCloseEvent* event) {
    uiTimer_.stop();
    engine_.stopPinkNoise();
    engine_.stopCapture();
    core::saveConfiguration(config_);
    QMainWindow::closeEvent(event);
}

void MainWindow::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        onCaptureTrace();
        event->accept();
        return;
    }
    QMainWindow::keyPressEvent(event);
}

void MainWindow::buildUi() {
    auto* central = new QWidget(this);
    auto* rootLayout = new QVBoxLayout(central);
    rootLayout->setContentsMargins(10, 8, 10, 6);
    rootLayout->setSpacing(6);

    // ==================================================================
    // 1. Top Panel: Audio Devices + Expanded Signal Generator
    // ==================================================================
    auto* topPanel = new QFrame(central);
    topPanel->setObjectName(QStringLiteral("panelFrame"));
    auto* topLayout = new QHBoxLayout(topPanel);
    topLayout->setContentsMargins(10, 6, 10, 6);
    topLayout->setSpacing(8);

    auto* inCol = new QVBoxLayout();
    inCol->setSpacing(2);
    auto* lblIn = new QLabel(trUi("MICROFONE / INTERFACE"), topPanel);
    lblIn->setObjectName(QStringLiteral("sectionLabel"));
    cbInputDevice_ = new QComboBox(topPanel);
    cbInputDevice_->setMinimumWidth(210);
    cbInputDevice_->setMaximumWidth(280);
    inCol->addWidget(lblIn);
    inCol->addWidget(cbInputDevice_);
    topLayout->addLayout(inCol);

    auto* outCol = new QVBoxLayout();
    outCol->setSpacing(2);
    auto* lblOut = new QLabel(trUi("SAÍDA DE ÁUDIO (GERADOR)"), topPanel);
    lblOut->setObjectName(QStringLiteral("sectionLabel"));
    cbOutputDevice_ = new QComboBox(topPanel);
    cbOutputDevice_->setMinimumWidth(195);
    cbOutputDevice_->setMaximumWidth(260);
    outCol->addWidget(lblOut);
    outCol->addWidget(cbOutputDevice_);
    topLayout->addLayout(outCol);

    btnRefreshDevs_ = new QPushButton(QStringLiteral("⟳"), topPanel);
    btnRefreshDevs_->setMaximumWidth(34);
    btnRefreshDevs_->setToolTip(trUi("Atualizar lista de microfones e interfaces de áudio USB/WASAPI"));
    topLayout->addWidget(btnRefreshDevs_);

    auto* wfCol = new QVBoxLayout();
    wfCol->setSpacing(2);
    auto* lblWf = new QLabel(trUi("TIPO DE SINAL"), topPanel);
    lblWf->setObjectName(QStringLiteral("sectionLabel"));
    auto* wfRow = new QHBoxLayout();
    wfRow->setSpacing(4);
    cbWaveform_ = new QComboBox(topPanel);
    cbWaveform_->addItem(trUi("Pink Noise (-3 dB/oct)"), static_cast<int>(dsp::GeneratorWaveform::PinkNoise));
    cbWaveform_->addItem(trUi("P-Noise (Periódico FFT)"), static_cast<int>(dsp::GeneratorWaveform::PeriodicPink));
    cbWaveform_->addItem(trUi("Senoide (Sine)"), static_cast<int>(dsp::GeneratorWaveform::Sine));
    cbWaveform_->addItem(trUi("Sweep Log (20-20k)"), static_cast<int>(dsp::GeneratorWaveform::LogSweep));
    if (const int idx = cbWaveform_->findData(static_cast<int>(config_.generatorWaveform)); idx >= 0) {
        cbWaveform_->setCurrentIndex(idx);
    }
    spSineFreq_ = new QDoubleSpinBox(topPanel);
    spSineFreq_->setRange(20.0, 20000.0);
    spSineFreq_->setDecimals(0);
    spSineFreq_->setSingleStep(50.0);
    spSineFreq_->setSuffix(QStringLiteral(" Hz"));
    spSineFreq_->setValue(config_.generatorSineFreqHz);
    spSineFreq_->setVisible(config_.generatorWaveform == dsp::GeneratorWaveform::Sine);
    wfRow->addWidget(cbWaveform_);
    wfRow->addWidget(spSineFreq_);
    wfCol->addWidget(lblWf);
    wfCol->addLayout(wfRow);
    topLayout->addLayout(wfCol);

    btnPinkNoise_ = new QPushButton(trUi("GERAR PINK NOISE"), topPanel);
    btnPinkNoise_->setObjectName(QStringLiteral("btnPinkNoise"));
    btnPinkNoise_->setProperty("active", false);
    btnPinkNoise_->setMinimumWidth(182);
    topLayout->addWidget(btnPinkNoise_);

    btnStopPink_ = new QPushButton(trUi("Parar"), topPanel);
    btnStopPink_->setEnabled(false);
    topLayout->addWidget(btnStopPink_);

    auto* pinkVolCol = new QVBoxLayout();
    pinkVolCol->setSpacing(2);
    lblPinkVol_ = new QLabel(trUi("Nível: %1 dBFS").arg(config_.pinkNoiseGainDb, 0, 'f', 1), topPanel);
    lblPinkVol_->setObjectName(QStringLiteral("sectionLabel"));
    slPinkVol_ = new QSlider(Qt::Horizontal, topPanel);
    slPinkVol_->setRange(static_cast<int>(dsp::PinkNoiseGenerator::kMinGainDb * 2),
                         static_cast<int>(dsp::PinkNoiseGenerator::kMaxGainDb * 2));
    slPinkVol_->setValue(static_cast<int>(config_.pinkNoiseGainDb * 2));
    slPinkVol_->setMinimumWidth(105);
    slPinkVol_->setMaximumWidth(135);
    pinkVolCol->addWidget(lblPinkVol_);
    pinkVolCol->addWidget(slPinkVol_);
    topLayout->addLayout(pinkVolCol);

    topLayout->addStretch(1);

    const QString langTag = (core::i18n::activeLanguage() == core::i18n::ActiveLanguage::EnUS)
        ? QStringLiteral("🌐 EN")
        : (core::i18n::activeLanguage() == core::i18n::ActiveLanguage::Es ? QStringLiteral("🌐 ES") : QStringLiteral("🌐 PT"));
    btnLanguage_ = new QPushButton(langTag, topPanel);
    btnLanguage_->setToolTip(trUi("Idioma / Language / Idioma"));

    btnRawAudio_ = new QPushButton(trUi("Áudio Cru"), topPanel);
    btnRawAudio_->setToolTip(trUi("Diagnóstico RAW/APOs, forçar WASAPI Exclusive, detector de AGC e abrir Som do Windows"));
    btnSettings_ = new QPushButton(trUi("Configurações"), topPanel);
    btnAbout_ = new QPushButton(trUi("Sobre"), topPanel);
    btnAbout_->setToolTip(trUi("Informações do PA Analyzer, autor, versão v%1 e atualização automática via GitHub")
                              .arg(QString::fromUtf8(core::kAppVersion)));
    topLayout->addWidget(btnLanguage_);
    topLayout->addWidget(btnRawAudio_);
    topLayout->addWidget(btnSettings_);
    topLayout->addWidget(btnAbout_);

    rootLayout->addWidget(topPanel);

    // ==================================================================
    // 2. SPL & Leq Traffic-Light Show Monitor Strip
    // ==================================================================
    splHud_ = new SplHudWidget(central);
    rootLayout->addWidget(splHud_);

    // ==================================================================
    // 3. Smaart Pro Toolbar: Mode (RTA vs TF) + Fractional Octave + Delay Finder + Traces
    // ==================================================================
    auto* modePanel = new QFrame(central);
    modePanel->setObjectName(QStringLiteral("panelFrame"));
    auto* modeLayout = new QHBoxLayout(modePanel);
    modeLayout->setContentsMargins(10, 5, 10, 5);
    modeLayout->setSpacing(8);

    cbViewMode_ = new QComboBox(modePanel);
    cbViewMode_->addItem(trUi("Modo: RTA / Espectro"), static_cast<int>(audio::AnalyzerViewMode::RtaSpectrum));
    cbViewMode_->addItem(trUi("Modo: Transfer Function H1 (Dual-CH)"), static_cast<int>(audio::AnalyzerViewMode::TransferFunction));
    cbViewMode_->addItem(trUi("Modo: Decibelímetro (SPL / Alarme)"), static_cast<int>(audio::AnalyzerViewMode::DecibelMeter));
    if (const int idx = cbViewMode_->findData(static_cast<int>(config_.viewMode)); idx >= 0) {
        cbViewMode_->setCurrentIndex(idx);
    }
    modeLayout->addWidget(cbViewMode_);

    cbRtaMode_ = new QComboBox(modePanel);
    cbRtaMode_->addItem(trUi("FFT Pura"), static_cast<int>(dsp::RtaMode::RawFft));
    cbRtaMode_->addItem(trUi("RTA 1/1 Oitava (Barras)"), static_cast<int>(dsp::RtaMode::Octave1_1));
    cbRtaMode_->addItem(trUi("RTA 1/3 Oitava (Barras)"), static_cast<int>(dsp::RtaMode::Octave1_3));
    cbRtaMode_->addItem(trUi("Suavizado 1/6 Oitava"), static_cast<int>(dsp::RtaMode::Smooth1_6));
    cbRtaMode_->addItem(trUi("Suavizado 1/12 Oitava"), static_cast<int>(dsp::RtaMode::Smooth1_12));
    cbRtaMode_->addItem(trUi("Suavizado 1/24 Oitava"), static_cast<int>(dsp::RtaMode::Smooth1_24));
    cbRtaMode_->addItem(trUi("Suavizado 1/48 Oitava"), static_cast<int>(dsp::RtaMode::Smooth1_48));
    if (const int idx = cbRtaMode_->findData(static_cast<int>(config_.rtaMode)); idx >= 0) {
        cbRtaMode_->setCurrentIndex(idx);
    }
    modeLayout->addWidget(cbRtaMode_);

    cbAvgPreset_ = new QComboBox(modePanel);
    cbAvgPreset_->addItem(trUi("Média: Fast (125 ms)"), 125);
    cbAvgPreset_->addItem(trUi("Média: Slow (1.0 s)"), 1000);
    cbAvgPreset_->addItem(trUi("Média: 500 ms"), 500);
    cbAvgPreset_->addItem(trUi("Média: Rápida (50 ms)"), 50);
    cbAvgPreset_->addItem(trUi("Média: Infinita (FIFO)"), -1);
    cbAvgPreset_->addItem(trUi("Sem Média"), 0);
    if (config_.infiniteAveraging) {
        cbAvgPreset_->setCurrentIndex(4);
    } else if (std::abs(config_.averagingTimeMs - 1000.0f) < 30.0f) {
        cbAvgPreset_->setCurrentIndex(1);
    }
    modeLayout->addWidget(cbAvgPreset_);

    cbWeighting_ = new QComboBox(modePanel);
    cbWeighting_->addItem(trUi("Pond: Z (Flat)"), static_cast<int>(dsp::filters::WeightingCurve::Z));
    cbWeighting_->addItem(trUi("Pond: A (dBA)"), static_cast<int>(dsp::filters::WeightingCurve::A));
    cbWeighting_->addItem(trUi("Pond: C (dBC)"), static_cast<int>(dsp::filters::WeightingCurve::C));
    if (const int idx = cbWeighting_->findData(static_cast<int>(config_.weighting)); idx >= 0) {
        cbWeighting_->setCurrentIndex(idx);
    }
    modeLayout->addWidget(cbWeighting_);

    btnSpectrogram_ = new QPushButton(trUi("Espectrograma"), modePanel);
    btnSpectrogram_->setCheckable(true);
    btnSpectrogram_->setChecked(config_.showSpectrogram);
    modeLayout->addWidget(btnSpectrogram_);

    // Contextual Dual-Channel Transfer Function controls
    tfControlsBox_ = new QWidget(modePanel);
    auto* tfRow = new QHBoxLayout(tfControlsBox_);
    tfRow->setContentsMargins(0, 0, 0, 0);
    tfRow->setSpacing(6);

    cbRefSource_ = new QComboBox(tfControlsBox_);
    cbRefSource_->addItem(trUi("Ref: Ch 2 (Interface)"), static_cast<int>(audio::ReferenceSource::InputChannel1));
    cbRefSource_->addItem(trUi("Ref: Ch 1 (Interface)"), static_cast<int>(audio::ReferenceSource::InputChannel0));
    cbRefSource_->addItem(trUi("Ref: Gerador Interno"), static_cast<int>(audio::ReferenceSource::InternalGenerator));
    if (const int idx = cbRefSource_->findData(static_cast<int>(config_.referenceSource)); idx >= 0) {
        cbRefSource_->setCurrentIndex(idx);
    }

    btnAutoDelay_ = new QPushButton(trUi("Auto Delay (Find)"), tfControlsBox_);
    btnAutoDelay_->setObjectName(QStringLiteral("btnStart"));
    btnAutoDelay_->setToolTip(trUi("Calcula via GCC-PHAT o atraso acústico em ms/metros e alinha a curva de Fase automaticamente"));

    spRefDelay_ = new QDoubleSpinBox(tfControlsBox_);
    spRefDelay_->setRange(-500.0, 500.0);
    spRefDelay_->setDecimals(2);
    spRefDelay_->setSingleStep(0.25);
    spRefDelay_->setSuffix(QStringLiteral(" ms"));
    spRefDelay_->setValue(config_.referenceDelayMs);
    spRefDelay_->setToolTip(trUi("Atraso de compensação aplicado ao canal de referência"));

    btnResetTf_ = new QPushButton(trUi("Reset TF"), tfControlsBox_);

    tfRow->addWidget(cbRefSource_);
    tfRow->addWidget(btnAutoDelay_);
    tfRow->addWidget(spRefDelay_);
    tfRow->addWidget(btnResetTf_);
    modeLayout->addWidget(tfControlsBox_);

    modeLayout->addStretch(1);

    // Trace Capture, Pre-Event Feedback Finder & Aguinaldo Ramos PA Alignment Assistant
    btnFeedbackFinder_ = new QPushButton(trUi("Caça-Microfonia"), modePanel);
    btnFeedbackFinder_->setCheckable(true);
    btnFeedbackFinder_->setToolTip(trUi("Destaca em tempo real os Top 5 picos estreitos de microfonia (F1..F5) e o fader GEQ 1/3 de oitava exato para corte"));

    btnAlignmentAssistant_ = new QPushButton(trUi("Assistente PA (Guia)"), modePanel);
    btnAlignmentAssistant_->setStyleSheet(QStringLiteral(
        "QPushButton { background-color: #16324A; border: 1px solid #29B6F6; color: #AEEBFF; font-weight: bold; padding: 4px 10px; border-radius: 5px; }"
        "QPushButton:hover { background-color: #1D4363; }"));
    btnAlignmentAssistant_->setToolTip(trUi("Checklist Guiado (5 etapas), Calculadoras Delay 3ms/m + Cardioide, Polaridade Sub+Top, Cobertura e Caça-Microfonia"));

    btnOsmLab_ = new QPushButton(trUi("Lab OSM"), modePanel);
    btnOsmLab_->setStyleSheet(QStringLiteral(
        "QPushButton { background-color: #2A1940; border: 1px solid #AB47BC; color: #F3D1FF; font-weight: bold; padding: 4px 10px; border-radius: 5px; }"
        "QPushButton:hover { background-color: #382257; }"));
    btnOsmLab_->setToolTip(trUi("Soma Vetorial (A±B), Modelador EQ/Crossover, IR Linear/ETC + Group Delay + WAV e API Remota Wi-Fi"));

    btnCaptureTrace_ = new QPushButton(trUi("Capturar Trace [Espaço]"), modePanel);
    btnCaptureTrace_->setToolTip(trUi("Congela uma memória da curva atual na tela (atalho: Barra de Espaço)"));
    btnTracesMenu_ = new QPushButton(trUi("Traces / Alvo / CSV ▾"), modePanel);

    modeLayout->addWidget(btnFeedbackFinder_);
    modeLayout->addWidget(btnAlignmentAssistant_);
    modeLayout->addWidget(btnOsmLab_);
    modeLayout->addWidget(btnCaptureTrace_);
    modeLayout->addWidget(btnTracesMenu_);

    rootLayout->addWidget(modePanel);

    // Integrated mic warning banner
    lblMicWarning_ = new QLabel(
        trUi("⚠ Microfone integrado detectado: para alinhamento profissional de PA e fase/delay real, utilize interface USB de 2 canais + microfone de medição."),
        central);
    lblMicWarning_->setStyleSheet(QStringLiteral(
        "background-color: #2B220A; border: 1px solid #806214; border-radius: 5px; "
        "color: #FFD970; padding: 3px 10px; font-size: 8.5pt;"));
    lblMicWarning_->setVisible(false);
    rootLayout->addWidget(lblMicWarning_);

    // ==================================================================
    // 4. Central Spectrum / Transfer Function Plot + Docked Waterfall Spectrograph
    // ==================================================================
    spectrumWidget_ = new SpectrumWidget(central);
    spectrumWidget_->setTraceManager(&traceManager_);
    spectrumWidget_->setViewMode(config_.viewMode);
    spectrumWidget_->setRtaMode(config_.rtaMode);
    spectrumWidget_->setCoherenceThreshold(config_.coherenceThreshold);
    spectrumWidget_->setSplDisplayCalibration(config_.splCalibrated, config_.splOffsetDb);
    spectrumWidget_->setDefaultRange(config_.minFreqHz, config_.maxFreqHz, config_.minDb, config_.maxDb);
    rootLayout->addWidget(spectrumWidget_, 3);

    spectrogramWidget_ = new SpectrogramWidget(central);
    spectrogramWidget_->setViewRange(config_.minFreqHz, config_.maxFreqHz, config_.minDb, config_.maxDb);
    rootLayout->addWidget(spectrogramWidget_, 1);

    decibelMeterWidget_ = new DecibelMeterWidget(true, central);
    decibelMeterWidget_->applyConfiguration(config_);
    decibelMeterWidget_->setVisible(false);
    rootLayout->addWidget(decibelMeterWidget_, 4);

    // ==================================================================
    // 5. Bottom Control Bar
    // ==================================================================
    auto* botPanel = new QFrame(central);
    botPanel->setObjectName(QStringLiteral("panelFrame"));
    auto* botLayout = new QHBoxLayout(botPanel);
    botLayout->setContentsMargins(10, 6, 10, 6);
    botLayout->setSpacing(8);

    btnStart_ = new QPushButton(trUi("Iniciar Captura"), botPanel);
    btnStart_->setObjectName(QStringLiteral("btnStart"));
    btnStop_ = new QPushButton(trUi("Parar"), botPanel);
    btnStop_->setObjectName(QStringLiteral("btnStop"));
    btnStop_->setEnabled(false);

    btnPause_ = new QPushButton(trUi("Pausar Análise"), botPanel);
    btnPause_->setObjectName(QStringLiteral("btnPause"));
    btnPause_->setProperty("paused", false);
    btnPause_->setEnabled(false);

    btnClearPeak_ = new QPushButton(trUi("Limpar Peak Hold"), botPanel);
    btnResetGraph_ = new QPushButton(trUi("Resetar Gráfico"), botPanel);
    btnResetGraph_->setToolTip(trUi("Zoom por retângulo: clique e arraste no gráfico  |  Clique direito ou duplo clique: resetar zoom  |  Mover: Ctrl+arrastar ou arrastar com botão direito/meio"));
    btnClearGuides_ = new QPushButton(trUi("Limpar Guias"), botPanel);
    btnClearGuides_->setToolTip(trUi("Remove todas as linhas-guia. Dica: puxe da escala dB (esquerda) para criar uma guia vertical de frequência, ou da escala Hz (inferior) para uma guia horizontal de nível. Arraste a guia para fora do gráfico ou clique com o botão direito para apagá-la."));
    btnZoomIn_ = new QPushButton(trUi("Zoom +"), botPanel);
    btnZoomOut_ = new QPushButton(trUi("Zoom -"), botPanel);
    btnFitView_ = new QPushButton(trUi("Ajustar"), botPanel);

    botLayout->addWidget(btnStart_);
    botLayout->addWidget(btnStop_);
    botLayout->addWidget(btnPause_);
    botLayout->addSpacing(6);
    botLayout->addWidget(btnClearPeak_);
    botLayout->addWidget(btnResetGraph_);
    botLayout->addWidget(btnClearGuides_);
    botLayout->addSpacing(6);
    botLayout->addWidget(btnZoomIn_);
    botLayout->addWidget(btnZoomOut_);
    botLayout->addWidget(btnFitView_);

    botLayout->addStretch(1);

    levelMeter_ = new LevelMeterWidget(botPanel);
    levelMeter_->setMinimumWidth(195);
    botLayout->addWidget(levelMeter_);

    lblClipBadge_ = new QLabel(QStringLiteral("CLIP"), botPanel);
    lblClipBadge_->setObjectName(QStringLiteral("clipBadge"));
    lblClipBadge_->setProperty("clipping", false);
    lblClipBadge_->setAlignment(Qt::AlignCenter);
    lblClipBadge_->setMinimumWidth(48);
    botLayout->addWidget(lblClipBadge_);

    rootLayout->addWidget(botPanel);
    setCentralWidget(central);

    // Status bar
    lblCaptureBadge_ = new QLabel(trUi("● PARADO"), this);
    lblCaptureBadge_->setObjectName(QStringLiteral("statusBadge"));
    lblPinkBadge_ = new QLabel(trUi("GERADOR: OFF"), this);
    lblPinkBadge_->setObjectName(QStringLiteral("statusBadge"));
    lblCursorReadout_ = new QLabel(trUi("Cursor: — Hz  |  —"), this);
    lblCursorReadout_->setObjectName(QStringLiteral("readoutLabel"));

    statusBar()->addWidget(lblCaptureBadge_);
    statusBar()->addWidget(lblPinkBadge_);
    statusBar()->addPermanentWidget(lblCursorReadout_);

    // Connections
    connect(btnStart_, &QPushButton::clicked, this, &MainWindow::onStartCapture);
    connect(btnStop_, &QPushButton::clicked, this, &MainWindow::onStopCapture);
    connect(btnPause_, &QPushButton::clicked, this, &MainWindow::onTogglePause);
    connect(btnPinkNoise_, &QPushButton::clicked, this, &MainWindow::onTogglePinkNoise);
    connect(btnStopPink_, &QPushButton::clicked, this, &MainWindow::onStopPinkNoise);
    connect(slPinkVol_, &QSlider::valueChanged, this, &MainWindow::onPinkNoiseVolumeChanged);
    connect(cbWaveform_, qOverload<int>(&QComboBox::currentIndexChanged), this, &MainWindow::onGeneratorWaveformChanged);
    connect(spSineFreq_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &MainWindow::onGeneratorSineFreqChanged);

    connect(cbViewMode_, qOverload<int>(&QComboBox::currentIndexChanged), this, &MainWindow::onViewModeChanged);
    connect(cbRtaMode_, qOverload<int>(&QComboBox::currentIndexChanged), this, &MainWindow::onRtaModeChanged);
    connect(cbAvgPreset_, qOverload<int>(&QComboBox::currentIndexChanged), this, &MainWindow::onAveragingPresetChanged);
    connect(cbWeighting_, qOverload<int>(&QComboBox::currentIndexChanged), this, &MainWindow::onWeightingChanged);
    connect(btnSpectrogram_, &QPushButton::clicked, this, &MainWindow::onToggleSpectrogram);

    connect(cbRefSource_, qOverload<int>(&QComboBox::currentIndexChanged), this, &MainWindow::onRefSourceChanged);
    connect(btnAutoDelay_, &QPushButton::clicked, this, &MainWindow::onAutoDelayFind);
    connect(spRefDelay_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &MainWindow::onManualRefDelayChanged);
    connect(btnResetTf_, &QPushButton::clicked, this, &MainWindow::onResetTransferFunction);

    connect(btnFeedbackFinder_, &QPushButton::toggled, this, &MainWindow::onToggleFeedbackFinder);
    connect(btnAlignmentAssistant_, &QPushButton::clicked, this, &MainWindow::onOpenAlignmentAssistant);
    connect(btnOsmLab_, &QPushButton::clicked, this, &MainWindow::onOpenOsmLab);
    connect(btnCaptureTrace_, &QPushButton::clicked, this, &MainWindow::onCaptureTrace);
    connect(btnTracesMenu_, &QPushButton::clicked, this, &MainWindow::onShowTracesMenu);
    connect(splHud_, &SplHudWidget::openDecibelMeterClicked, this, [this]() {
        const auto targetMode = (config_.viewMode == audio::AnalyzerViewMode::DecibelMeter)
            ? audio::AnalyzerViewMode::RtaSpectrum
            : audio::AnalyzerViewMode::DecibelMeter;
        if (const int idx = cbViewMode_->findData(static_cast<int>(targetMode)); idx >= 0) {
            cbViewMode_->setCurrentIndex(idx);
        }
    });
    connect(splHud_, &SplHudWidget::calibrateClicked, this, &MainWindow::onOpenSplCalibration);
    connect(splHud_, &SplHudWidget::resetLeqClicked, this, [this]() {
        engine_.requestSplReset();
        if (decibelMeterWidget_) decibelMeterWidget_->resetSessionStats();
        if (floatingDecibelWidget_) floatingDecibelWidget_->resetSessionStats();
    });

    connect(decibelMeterWidget_, &DecibelMeterWidget::calibrateRequested, this, &MainWindow::onOpenSplCalibration);
    connect(decibelMeterWidget_, &DecibelMeterWidget::resetSessionRequested, this, [this]() {
        engine_.requestSplReset();
        if (floatingDecibelWidget_) floatingDecibelWidget_->resetSessionStats();
    });
    connect(decibelMeterWidget_, &DecibelMeterWidget::detachWindowRequested, this, &MainWindow::onOpenFloatingDecibelMeter);
    connect(decibelMeterWidget_, &DecibelMeterWidget::configurationEdited, this, [this](const core::AppConfiguration& edited) {
        config_.splPrimaryMetric = edited.splPrimaryMetric;
        config_.splHistorySpanSeconds = edited.splHistorySpanSeconds;
        config_.splVisualAlarmEnabled = edited.splVisualAlarmEnabled;
        config_.splWarnThresholdDb = edited.splWarnThresholdDb;
        config_.splLimitThresholdDb = edited.splLimitThresholdDb;
        config_.splWarnDbfs = edited.splWarnDbfs;
        config_.splLimitDbfs = edited.splLimitDbfs;
        core::saveConfiguration(config_);
        syncSplWidgetsConfig();
    });

    connect(btnClearPeak_, &QPushButton::clicked, this, &MainWindow::onClearPeakHold);
    connect(btnResetGraph_, &QPushButton::clicked, this, &MainWindow::onResetGraph);
    connect(btnClearGuides_, &QPushButton::clicked, spectrumWidget_, &SpectrumWidget::clearRulerGuides);
    connect(btnZoomIn_, &QPushButton::clicked, spectrumWidget_, &SpectrumWidget::zoomIn);
    connect(btnZoomOut_, &QPushButton::clicked, spectrumWidget_, &SpectrumWidget::zoomOut);
    connect(btnFitView_, &QPushButton::clicked, spectrumWidget_, &SpectrumWidget::fitToSignal);
    connect(btnRefreshDevs_, &QPushButton::clicked, this, &MainWindow::refreshDeviceLists);
    connect(btnLanguage_, &QPushButton::clicked, this, &MainWindow::onShowLanguageMenu);
    connect(btnRawAudio_, &QPushButton::clicked, this, &MainWindow::onOpenRawAudioDialog);
    connect(btnSettings_, &QPushButton::clicked, this, &MainWindow::onOpenSettings);
    connect(btnAbout_, &QPushButton::clicked, this, &MainWindow::onOpenAbout);
    connect(cbInputDevice_, qOverload<int>(&QComboBox::currentIndexChanged), this, &MainWindow::onInputDeviceChanged);
    connect(cbOutputDevice_, qOverload<int>(&QComboBox::currentIndexChanged), this, &MainWindow::onOutputDeviceChanged);
    connect(spectrumWidget_, &SpectrumWidget::cursorMoved, this, &MainWindow::onCursorMoved);
    connect(spectrumWidget_, &SpectrumWidget::viewRangeChanged, spectrogramWidget_, &SpectrogramWidget::setViewRange);
    connect(levelMeter_, &LevelMeterWidget::clippingResetRequested, this, [this]() {
        engine_.clearClippingLatch();
    });

    onGeneratorWaveformChanged(cbWaveform_->currentIndex());
}

void MainWindow::syncModeVisibility() {
    const bool isTf  = (config_.viewMode == audio::AnalyzerViewMode::TransferFunction);
    const bool isSpl = (config_.viewMode == audio::AnalyzerViewMode::DecibelMeter);
    const bool isRta = (config_.viewMode == audio::AnalyzerViewMode::RtaSpectrum);

    tfControlsBox_->setVisible(isTf);
    cbRtaMode_->setVisible(!isSpl);
    cbAvgPreset_->setVisible(!isSpl);
    cbWeighting_->setVisible(isRta);
    btnSpectrogram_->setVisible(isRta);
    btnFeedbackFinder_->setVisible(isRta);

    spectrumWidget_->setVisible(!isSpl);
    spectrogramWidget_->setVisible(isRta && config_.showSpectrogram);
    if (decibelMeterWidget_) {
        decibelMeterWidget_->setVisible(isSpl);
    }
    if (!isSpl) {
        spectrumWidget_->setViewMode(config_.viewMode);
    }
}

void MainWindow::syncSplWidgetsConfig() {
    splHud_->setThresholds(config_.splWarnThresholdDb, config_.splLimitThresholdDb,
                           config_.splWarnDbfs, config_.splLimitDbfs);
    splHud_->setCalibrationMode(config_.splCalibrationMode);
    splHud_->setVisualAlarmEnabled(config_.splVisualAlarmEnabled);
    spectrumWidget_->setSplDisplayCalibration(config_.splCalibrated, config_.splOffsetDb);
    if (decibelMeterWidget_) {
        decibelMeterWidget_->applyConfiguration(config_);
    }
    if (floatingDecibelWidget_) {
        floatingDecibelWidget_->applyConfiguration(config_);
    }
}

void MainWindow::refreshDeviceLists() {
    refreshingDevices_ = true;

    const auto inputs = engine_.deviceManager().inputDevices();
    cbInputDevice_->clear();
    int selectedIn = 0;
    for (int i = 0; i < static_cast<int>(inputs.size()); ++i) {
        const auto& dev = inputs[i];
        QString label = QString::fromStdString(dev.name);
        if (dev.isDefault) label += trUi(" (Padrão)");
        cbInputDevice_->addItem(label, QString::fromStdString(dev.id));
        cbInputDevice_->setItemData(i, dev.likelyIntegratedMic, Qt::UserRole + 1);
        cbInputDevice_->setItemData(i, dev.sysFxDisabled, Qt::UserRole + 2);
        if ((!config_.inputDeviceId.empty() && dev.id == config_.inputDeviceId)
            || (config_.inputDeviceId.empty() && dev.isDefault)) {
            selectedIn = i;
        }
    }
    if (cbInputDevice_->count() > 0) {
        cbInputDevice_->setCurrentIndex(selectedIn);
        config_.inputDeviceId = cbInputDevice_->currentData().toString().toStdString();
    }

    const auto outputs = engine_.deviceManager().outputDevices();
    cbOutputDevice_->clear();
    int selectedOut = 0;
    for (int i = 0; i < static_cast<int>(outputs.size()); ++i) {
        const auto& dev = outputs[i];
        QString label = QString::fromStdString(dev.name);
        if (dev.isDefault) label += trUi(" (Padrão)");
        cbOutputDevice_->addItem(label, QString::fromStdString(dev.id));
        if ((!config_.outputDeviceId.empty() && dev.id == config_.outputDeviceId)
            || (config_.outputDeviceId.empty() && dev.isDefault)) {
            selectedOut = i;
        }
    }
    if (cbOutputDevice_->count() > 0) {
        cbOutputDevice_->setCurrentIndex(selectedOut);
        config_.outputDeviceId = cbOutputDevice_->currentData().toString().toStdString();
    }

    refreshingDevices_ = false;
    updateIntegratedMicWarning();
}

void MainWindow::updateIntegratedMicWarning() {
    lastSysFxDisabled_ = cbInputDevice_->currentData(Qt::UserRole + 2).toBool();
    const bool likelyInternal = cbInputDevice_->currentData(Qt::UserRole + 1).toBool();
    if (agcDetector_.isSuspected()) {
        lblMicWarning_->setText(
            trUi("⚠ POSSÍVEL COMPRESSÃO/AGC DETECTADA: o nível caiu ~%1 dB em poucos segundos de sinal contínuo. "
                           "Clique em \"Áudio Cru\" para forçar WASAPI Exclusive ou desativar Aprimoramentos de Áudio do Windows.")
                .arg(agcDetector_.detectedDropDb(), 0, 'f', 1));
        lblMicWarning_->setVisible(true);
        return;
    }
    if (likelyInternal && cbInputDevice_->count() > 0) {
        lblMicWarning_->setText(
            trUi("⚠ Microfone integrado/webcam detectado: pode conter DSP/supressão de ruído interna. "
                           "Use \"Áudio Cru\" (Exclusive/RAW) ou interface USB de medição para alinhamento profissional."));
        lblMicWarning_->setVisible(true);
        return;
    }
    lblMicWarning_->setVisible(false);
}

void MainWindow::onInputDeviceChanged(int) {
    if (refreshingDevices_) return;
    config_.inputDeviceId = cbInputDevice_->currentData().toString().toStdString();
    updateIntegratedMicWarning();
    if (engine_.isCapturing()) {
        engine_.startCapture(config_);
    }
}

void MainWindow::onOutputDeviceChanged(int) {
    if (refreshingDevices_) return;
    config_.outputDeviceId = cbOutputDevice_->currentData().toString().toStdString();
    if (engine_.isPinkNoiseActive()) {
        engine_.startPinkNoise(config_.outputDeviceId, config_.pinkNoiseGainDb, config_.fftSize);
    }
}

void MainWindow::onStartCapture() {
    config_.inputDeviceId = cbInputDevice_->currentData().toString().toStdString();
    agcDetector_.reset();
    paused_ = false;
    btnPause_->setText(trUi("Pausar Análise"));
    btnPause_->setProperty("paused", false);
    btnPause_->style()->unpolish(btnPause_);
    btnPause_->style()->polish(btnPause_);
    spectrumWidget_->setPausedOverlay(false);

    if (engine_.startCapture(config_)) {
        btnStart_->setEnabled(false);
        btnStop_->setEnabled(true);
        btnPause_->setEnabled(true);
    }
}

void MainWindow::onStopCapture() {
    engine_.stopCapture();
    paused_ = false;
    btnStart_->setEnabled(true);
    btnStop_->setEnabled(false);
    btnPause_->setEnabled(false);
    btnPause_->setText(trUi("Pausar Análise"));
    btnPause_->setProperty("paused", false);
    btnPause_->style()->unpolish(btnPause_);
    btnPause_->style()->polish(btnPause_);
    spectrumWidget_->setPausedOverlay(false);
}

void MainWindow::onTogglePause() {
    paused_ = !paused_;
    btnPause_->setText(paused_ ? trUi("Continuar Análise") : trUi("Pausar Análise"));
    btnPause_->setProperty("paused", paused_);
    btnPause_->style()->unpolish(btnPause_);
    btnPause_->style()->polish(btnPause_);
    spectrumWidget_->setPausedOverlay(paused_);
}

void MainWindow::onTogglePinkNoise() {
    if (engine_.isPinkNoiseActive()) {
        onStopPinkNoise();
        return;
    }
    config_.outputDeviceId = cbOutputDevice_->currentData().toString().toStdString();
    engine_.setGeneratorWaveform(config_.generatorWaveform);
    engine_.setGeneratorSineFreqHz(config_.generatorSineFreqHz);
    engine_.startPinkNoise(config_.outputDeviceId, config_.pinkNoiseGainDb, config_.fftSize);
}

void MainWindow::onStopPinkNoise() {
    engine_.stopPinkNoise();
}

void MainWindow::onPinkNoiseVolumeChanged(int value) {
    config_.pinkNoiseGainDb = static_cast<float>(value) * 0.5f;
    lblPinkVol_->setText(trUi("Nível: %1 dBFS").arg(config_.pinkNoiseGainDb, 0, 'f', 1));
    engine_.setPinkNoiseGainDb(config_.pinkNoiseGainDb);
}

void MainWindow::onGeneratorWaveformChanged(int) {
    const auto wf = static_cast<dsp::GeneratorWaveform>(cbWaveform_->currentData().toInt());
    config_.generatorWaveform = wf;
    spSineFreq_->setVisible(wf == dsp::GeneratorWaveform::Sine);
    engine_.setGeneratorWaveform(wf);
    if (!engine_.isPinkNoiseActive()) {
        btnPinkNoise_->setText(wf == dsp::GeneratorWaveform::PinkNoise
            ? trUi("GERAR PINK NOISE")
            : trUi("GERAR SINAL"));
    }
}

void MainWindow::onGeneratorSineFreqChanged(double hz) {
    config_.generatorSineFreqHz = static_cast<float>(hz);
    engine_.setGeneratorSineFreqHz(config_.generatorSineFreqHz);
}

void MainWindow::onViewModeChanged(int) {
    config_.viewMode = static_cast<audio::AnalyzerViewMode>(cbViewMode_->currentData().toInt());
    engine_.setViewMode(config_.viewMode);
    syncModeVisibility();
}

void MainWindow::onRtaModeChanged(int) {
    config_.rtaMode = static_cast<dsp::RtaMode>(cbRtaMode_->currentData().toInt());
    engine_.setRtaMode(config_.rtaMode);
    spectrumWidget_->setRtaMode(config_.rtaMode);
}

void MainWindow::onAveragingPresetChanged(int) {
    const int val = cbAvgPreset_->currentData().toInt();
    if (val < 0) {
        config_.infiniteAveraging = true;
        engine_.setInfiniteAveraging(true);
    } else {
        config_.infiniteAveraging = false;
        config_.averagingTimeMs = static_cast<float>(val);
        engine_.setInfiniteAveraging(false);
        engine_.setAveragingTimeMs(config_.averagingTimeMs);
    }
}

void MainWindow::onWeightingChanged(int) {
    config_.weighting = static_cast<dsp::filters::WeightingCurve>(cbWeighting_->currentData().toInt());
    engine_.setSpectralWeighting(config_.weighting);
}

void MainWindow::onToggleSpectrogram() {
    config_.showSpectrogram = btnSpectrogram_->isChecked();
    syncModeVisibility();
}

void MainWindow::onRefSourceChanged(int) {
    config_.referenceSource = static_cast<audio::ReferenceSource>(cbRefSource_->currentData().toInt());
    engine_.setReferenceSource(config_.referenceSource);
}

void MainWindow::onAutoDelayFind() {
    engine_.requestAutoDelayFind();
    // Read back newly applied delay shortly after DSP worker locks onto GCC-PHAT peak
    QTimer::singleShot(80, this, [this]() {
        const float lockedMs = engine_.referenceDelayMs();
        config_.referenceDelayMs = lockedMs;
        spRefDelay_->blockSignals(true);
        spRefDelay_->setValue(lockedMs);
        spRefDelay_->blockSignals(false);
    });
}

void MainWindow::onManualRefDelayChanged(double ms) {
    config_.referenceDelayMs = static_cast<float>(ms);
    engine_.setReferenceDelayMs(config_.referenceDelayMs);
}

void MainWindow::onResetTransferFunction() {
    engine_.requestTfReset();
}

void MainWindow::onCaptureTrace() {
    if (config_.viewMode == audio::AnalyzerViewMode::TransferFunction) {
        if (hasTfFrame_) {
            traceManager_.captureTransferTrace(
                lastTfFrame_.magnitudeDb.data(),
                lastTfFrame_.phaseDeg.data(),
                lastTfFrame_.coherence.data(),
                lastTfFrame_.numBins,
                lastTfFrame_.binWidthHz);
            spectrumWidget_->update();
        }
    } else if (hasSpectrumFrame_) {
        traceManager_.captureRtaTrace(lastFrame_);
        spectrumWidget_->update();
    }
}

void MainWindow::onShowTracesMenu() {
    QMenu menu(this);

    const auto& traces = traceManager_.traces();
    if (!traces.empty()) {
        for (std::size_t i = 0; i < traces.size(); ++i) {
            const auto& t = traces[i];
            QAction* act = menu.addAction(QStringLiteral("%1 %2")
                .arg(t.visible ? QStringLiteral("☑") : QStringLiteral("☐"))
                .arg(QString::fromStdString(t.name)));
            connect(act, &QAction::triggered, this, [this, i]() {
                traceManager_.toggleTraceVisibility(i);
                spectrumWidget_->update();
            });
        }
        menu.addSeparator();
    }

    QAction* actSpatialAvg = menu.addAction(trUi("Criar Média Espacial dos Traces Visíveis"));
    connect(actSpatialAvg, &QAction::triggered, this, [this]() {
        const bool isTf = (config_.viewMode == audio::AnalyzerViewMode::TransferFunction);
        if (!traceManager_.createSpatialAverage(isTf)) {
            QMessageBox::information(this, trUi("Média Espacial"),
                                     trUi("Capture pelo menos 2 traces visíveis no modo atual para calcular a média espacial."));
        }
        spectrumWidget_->update();
    });

    // Target Curve submenu
    QMenu* targetMenu = menu.addMenu(trUi("Target Curve (Curva-Alvo)"));
    auto addTargetOpt = [&](const QString& label, core::TargetCurvePreset preset) {
        QAction* a = targetMenu->addAction(label);
        a->setCheckable(true);
        a->setChecked(traceManager_.targetPreset() == preset);
        connect(a, &QAction::triggered, this, [this, preset]() {
            traceManager_.setTargetPreset(preset);
            // Position target curve around a sensible reference (-20 dBFS default)
            traceManager_.setTargetOffsetDb(-20.0f);
            spectrumWidget_->update();
        });
    };
    addTargetOpt(trUi("Desligada"), core::TargetCurvePreset::Off);
    addTargetOpt(trUi("Referência Plana (Flat)"), core::TargetCurvePreset::Flat);
    addTargetOpt(trUi("House Curve PA (+LF Contour / -HF Tilt)"), core::TargetCurvePreset::PaHouseCurve);

    QAction* actLoadTargetCsv = targetMenu->addAction(trUi("Carregar Target Curve de CSV..."));
    connect(actLoadTargetCsv, &QAction::triggered, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(this, trUi("Carregar Target Curve CSV"), QString(),
                                                          trUi("Arquivos CSV (*.csv);;Todos (*.*)"));
        if (!path.isEmpty()) {
            traceManager_.loadCustomTargetCsv(path.toStdString());
            spectrumWidget_->update();
        }
    });

    menu.addSeparator();

    QAction* actExportLive = menu.addAction(trUi("Exportar Medição Atual (.csv)..."));
    connect(actExportLive, &QAction::triggered, this, [this]() {
        if (!hasSpectrumFrame_) return;
        const QString path = QFileDialog::getSaveFileName(this, trUi("Exportar Espectro CSV"),
                                                          QStringLiteral("medicao_pa.csv"),
                                                          trUi("Arquivos CSV (*.csv)"));
        if (!path.isEmpty()) {
            core::TraceManager::exportRtaCsv(path.toStdString(), lastFrame_, config_.splOffsetDb, config_.splCalibrated);
        }
    });

    if (!traces.empty()) {
        QAction* actExportTrace = menu.addAction(trUi("Exportar Último Trace Salvo (.csv)..."));
        connect(actExportTrace, &QAction::triggered, this, [this]() {
            if (traceManager_.traces().empty()) return;
            const QString path = QFileDialog::getSaveFileName(this, trUi("Exportar Trace CSV"),
                                                              QStringLiteral("trace_pa.csv"),
                                                              trUi("Arquivos CSV (*.csv)"));
            if (!path.isEmpty()) {
                core::TraceManager::exportTraceCsv(path.toStdString(), traceManager_.traces().back());
            }
        });
        QAction* actExportFrd = menu.addAction(trUi("Exportar Último Trace Salvo (.frd)..."));
        connect(actExportFrd, &QAction::triggered, this, [this]() {
            if (traceManager_.traces().empty()) return;
            const QString path = QFileDialog::getSaveFileName(this, trUi("Exportar Trace FRD"),
                                                              QStringLiteral("trace_pa.frd"),
                                                              trUi("Frequency Response Data (*.frd)"));
            if (!path.isEmpty()) {
                core::TraceManager::exportTraceFrd(path.toStdString(), traceManager_.traces().back());
            }
        });
    }

    menu.addSeparator();
    QAction* actSaveProj = menu.addAction(trUi("Salvar Projeto Completo (.paproj)..."));
    connect(actSaveProj, &QAction::triggered, this, [this]() {
        const QString path = QFileDialog::getSaveFileName(this, trUi("Salvar Projeto PA Analyzer"),
                                                          QStringLiteral("evento_pa.paproj"),
                                                          trUi("Projeto PA Analyzer (*.paproj)"));
        if (!path.isEmpty() && !traceManager_.saveProjectJson(path.toStdString())) {
            QMessageBox::warning(this, trUi("Projeto"), trUi("Falha ao salvar o arquivo .paproj."));
        }
    });
    QAction* actOpenProj = menu.addAction(trUi("Abrir Projeto Completo (.paproj)..."));
    connect(actOpenProj, &QAction::triggered, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(this, trUi("Abrir Projeto PA Analyzer"),
                                                          QString(), trUi("Projeto PA Analyzer (*.paproj)"));
        if (!path.isEmpty() && traceManager_.loadProjectJson(path.toStdString())) {
            spectrumWidget_->update();
            if (osmLabDialog_) osmLabDialog_->refreshTraceLists();
        }
    });

    QAction* actImportCsv = menu.addAction(trUi("Importar Trace de CSV..."));
    connect(actImportCsv, &QAction::triggered, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(this, trUi("Importar Trace CSV"), QString(),
                                                          trUi("Arquivos CSV (*.csv);;Todos (*.*)"));
        if (!path.isEmpty() && traceManager_.importTraceCsv(path.toStdString())) {
            spectrumWidget_->update();
        }
    });

    if (!traces.empty()) {
        menu.addSeparator();
        QAction* actClearAll = menu.addAction(trUi("Limpar Todos os Traces"));
        connect(actClearAll, &QAction::triggered, this, [this]() {
            traceManager_.clearAll();
            spectrumWidget_->update();
        });
    }

    menu.exec(btnTracesMenu_->mapToGlobal(QPoint(0, btnTracesMenu_->height())));
}

void MainWindow::onToggleFeedbackFinder(bool checked) {
    if (assistantDialog_) {
        assistantDialog_->setFeedbackOverlayChecked(checked);
    }
    if (!checked) {
        spectrumWidget_->setFeedbackPeaksOverlay(false, {});
        return;
    }
    if (hasSpectrumFrame_) {
        const float minProm = assistantDialog_ ? assistantDialog_->feedbackMinProminenceDb() : 6.5f;
        const auto peaks = dsp::detectFeedbackPeaks(
            lastFrame_.currentDb.data(), lastFrame_.numBins, lastFrame_.binWidthHz, 5, minProm, -85.0f);
        spectrumWidget_->setFeedbackPeaksOverlay(true, peaks);
    }
}

void MainWindow::onOpenAlignmentAssistant() {
    if (!assistantDialog_) {
        assistantDialog_ = new PaAlignmentAssistantDialog(&traceManager_, this);
        assistantDialog_->setFeedbackOverlayChecked(btnFeedbackFinder_->isChecked());

        connect(assistantDialog_, &PaAlignmentAssistantDialog::feedbackOverlayToggled, this, [this](bool en) {
            btnFeedbackFinder_->setChecked(en);
        });
        connect(assistantDialog_, &PaAlignmentAssistantDialog::tracesUpdated, this, [this]() {
            spectrumWidget_->update();
        });
        connect(assistantDialog_, &PaAlignmentAssistantDialog::applyReferenceDelayRequested, this, [this](float ms) {
            spRefDelay_->setValue(ms);
        });
        connect(assistantDialog_, &PaAlignmentAssistantDialog::safePinkNoiseRequested, this, [this](float gainDbfs) {
            if (const int idx = cbWaveform_->findData(static_cast<int>(dsp::GeneratorWaveform::PinkNoise)); idx >= 0) {
                cbWaveform_->setCurrentIndex(idx);
            }
            slPinkVol_->setValue(static_cast<int>(std::round(gainDbfs * 2.0f)));
            if (!engine_.isPinkNoiseActive()) {
                onTogglePinkNoise();
            }
        });
    }

    if (hasSpectrumFrame_) {
        assistantDialog_->updateLiveSpectrum(lastFrame_, config_.splCalibrated, config_.splOffsetDb);
    }
    assistantDialog_->show();
    assistantDialog_->raise();
    assistantDialog_->activateWindow();
}

void MainWindow::onOpenOsmLab() {
    if (!osmLabDialog_) {
        osmLabDialog_ = new OsmLabDialog(&traceManager_, &remoteServer_, this);
        connect(osmLabDialog_, &OsmLabDialog::tracesUpdated, this, [this]() {
            spectrumWidget_->update();
        });
    }
    osmLabDialog_->refreshTraceLists();
    osmLabDialog_->updateServerStatus();
    if (hasTfFrame_) {
        osmLabDialog_->updateLiveTransferFrame(lastTfFrame_);
    }
    osmLabDialog_->show();
    osmLabDialog_->raise();
    osmLabDialog_->activateWindow();
}

void MainWindow::onOpenSplCalibration() {
    SplCalibrationDialog dlg(
        config_,
        [this]() { return engine_.currentUncalibratedSlowZDb(); },
        [this]() { return engine_.currentUncalibratedSlowADb(); },
        [this]() { return engine_.currentUncalibratedSlowCDb(); },
        this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    config_ = dlg.updatedConfiguration();
    core::saveConfiguration(config_);

    engine_.setSplCalibration(config_.splCalibrated, config_.splOffsetDb);
    engine_.setLeqWindowSeconds(config_.leqWindowSeconds);
    syncSplWidgetsConfig();
}

void MainWindow::onOpenFloatingDecibelMeter() {
    if (!floatingDecibelDialog_) {
        floatingDecibelDialog_ = new QDialog(this);
        floatingDecibelDialog_->setWindowTitle(trUi("Decibelímetro FOH (Janela Destacada) — PA Analyzer Pro"));
        floatingDecibelDialog_->resize(920, 560);
        floatingDecibelDialog_->setMinimumSize(680, 430);

        auto* lay = new QVBoxLayout(floatingDecibelDialog_);
        lay->setContentsMargins(8, 8, 8, 8);
        floatingDecibelWidget_ = new DecibelMeterWidget(false, floatingDecibelDialog_);
        floatingDecibelWidget_->applyConfiguration(config_);
        lay->addWidget(floatingDecibelWidget_, 1);

        connect(floatingDecibelWidget_, &DecibelMeterWidget::calibrateRequested, this, &MainWindow::onOpenSplCalibration);
        connect(floatingDecibelWidget_, &DecibelMeterWidget::resetSessionRequested, this, [this]() {
            engine_.requestSplReset();
            if (decibelMeterWidget_) decibelMeterWidget_->resetSessionStats();
        });
        connect(floatingDecibelWidget_, &DecibelMeterWidget::configurationEdited, this, [this](const core::AppConfiguration& edited) {
            config_.splPrimaryMetric = edited.splPrimaryMetric;
            config_.splHistorySpanSeconds = edited.splHistorySpanSeconds;
            config_.splVisualAlarmEnabled = edited.splVisualAlarmEnabled;
            config_.splWarnThresholdDb = edited.splWarnThresholdDb;
            config_.splLimitThresholdDb = edited.splLimitThresholdDb;
            config_.splWarnDbfs = edited.splWarnDbfs;
            config_.splLimitDbfs = edited.splLimitDbfs;
            core::saveConfiguration(config_);
            syncSplWidgetsConfig();
        });
    }

    floatingDecibelDialog_->show();
    floatingDecibelDialog_->raise();
    floatingDecibelDialog_->activateWindow();

    if (config_.viewMode == audio::AnalyzerViewMode::DecibelMeter) {
        if (const int idx = cbViewMode_->findData(static_cast<int>(audio::AnalyzerViewMode::RtaSpectrum)); idx >= 0) {
            cbViewMode_->setCurrentIndex(idx);
        }
    }
}

void MainWindow::onClearPeakHold() {
    engine_.requestPeakHoldClear();
}

void MainWindow::onResetGraph() {
    spectrumWidget_->resetView();
}

void MainWindow::onOpenAbout() {
    silentUpdateCheckPending_ = false;
    AboutDialog dlg(updater_, engine_.isCapturing(), this);
    dlg.exec();
}

void MainWindow::onShowLanguageMenu() {
    QMenu menu(this);
    auto addLang = [&](const QString& label, core::i18n::LanguagePref pref) {
        QAction* act = menu.addAction(label);
        act->setCheckable(true);
        act->setChecked(config_.languagePref == pref);
        connect(act, &QAction::triggered, this, [this, pref]() {
            if (config_.languagePref == pref) return;
            config_.languagePref = pref;
            core::i18n::setLanguagePreference(pref);
            core::saveConfiguration(config_);
            emit languageSwitchRequested();
        });
    };
    addLang(trUi("Auto (Idioma do Sistema)"), core::i18n::LanguagePref::SystemAuto);
    menu.addSeparator();
    addLang(QStringLiteral("🇺🇸 English (US)"), core::i18n::LanguagePref::EnUS);
    addLang(QStringLiteral("🇪🇸 Español"), core::i18n::LanguagePref::Es);
    addLang(QStringLiteral("🇧🇷 Português (Brasil)"), core::i18n::LanguagePref::PtBR);
    menu.exec(btnLanguage_->mapToGlobal(QPoint(0, btnLanguage_->height())));
}

void MainWindow::onOpenRawAudioDialog() {
    QDialog dlg(this);
    dlg.setWindowTitle(trUi("Modo Áudio Cru & Diagnóstico de APOs — PA Analyzer"));
    dlg.setMinimumWidth(540);
    auto* root = new QVBoxLayout(&dlg);
    root->setSpacing(10);

    auto* statusFrame = new QFrame(&dlg);
    statusFrame->setObjectName(QStringLiteral("panelFrame"));
    auto* sf = new QVBoxLayout(statusFrame);

    const bool isExclusive = (engine_.isCapturing() && engine_.activeWasapiMode() == audio::WasapiMode::Exclusive);
    const bool isRaw = (engine_.isCapturing() && engine_.activeWasapiMode() == audio::WasapiMode::SharedRaw);

    const QString modeLine = !engine_.isCapturing()
        ? trUi("<b>Modo WASAPI atual:</b> Captura parada (configurado: %1)")
              .arg(config_.wasapiMode == audio::WasapiMode::Exclusive ? QStringLiteral("Exclusive")
                   : (config_.wasapiMode == audio::WasapiMode::SharedRaw ? QStringLiteral("Shared [RAW]") : QStringLiteral("Shared")))
        : (isExclusive
               ? trUi("<b>Modo WASAPI ativo:</b> <span style='color:#00E676;'>✔ EXCLUSIVE (CRU — 0 APOs, 0 Mixer)</span>")
               : (isRaw
                      ? trUi("<b>Modo WASAPI ativo:</b> <span style='color:#00E676;'>✔ SHARED [RAW] (solicitou desativar APOs)</span>")
                      : trUi("<b>Modo WASAPI ativo:</b> <span style='color:#FFB300;'>⚠ SHARED (driver recusou RAW — APOs podem atuar)</span>")));

    const QString sysFxLine = lastSysFxDisabled_
        ? trUi("<b>Aprimoramentos Windows (SysFx):</b> <span style='color:#00E676;'>✔ DESATIVADOS no dispositivo</span>")
        : trUi("<b>Aprimoramentos Windows (SysFx):</b> <span style='color:#FFB300;'>⚠ PODEM ESTAR ATIVOS (recomendado desativar)</span>");

    const QString agcLine = agcDetector_.isSuspected()
        ? trUi("<b>Detector AGC / Supressão de Ruído:</b> <span style='color:#FF6B81;'>⚠ QUEDA SUSPEITA de ~%1 dB detectada!</span>")
              .arg(agcDetector_.detectedDropDb(), 0, 'f', 1)
        : trUi("<b>Detector AGC / Supressão de Ruído:</b> <span style='color:#00E676;'>✔ Nenhuma atenuação suspeita detectada</span>");

    auto* lblDiag = new QLabel(modeLine + QStringLiteral("<br>") + sysFxLine + QStringLiteral("<br>") + agcLine, statusFrame);
    lblDiag->setWordWrap(true);
    lblDiag->setTextFormat(Qt::RichText);
    sf->addWidget(lblDiag);
    root->addWidget(statusFrame);

    auto* info = new QLabel(
        trUi("<b>Limitação de Hardware:</b> Se uma webcam ou headset USB comprime/filtra o som "
                       "<i>dentro do próprio chip</i> antes de enviar via USB, nenhum software ou driver do Windows "
                       "consegue recuperar o áudio antes disso. Para medições profissionais de PA, use uma "
                       "<b>interface USB class-compliant</b> ou microfone de medição (ex.: UMIK-1)."),
        &dlg);
    info->setWordWrap(true);
    info->setStyleSheet(QStringLiteral("color: #B6C2D9; font-size: 8.8pt;"));
    root->addWidget(info);

    auto* btnRow = new QHBoxLayout();
    auto* btnForceEx = new QPushButton(trUi("Forçar Modo Cru (Exclusive)"), &dlg);
    btnForceEx->setObjectName(QStringLiteral("btnStart"));
    auto* btnOpenSound = new QPushButton(trUi("Abrir Som do Windows (Gravação)"), &dlg);
    auto* btnClose = new QPushButton(trUi("Fechar"), &dlg);
    btnRow->addWidget(btnForceEx);
    btnRow->addWidget(btnOpenSound);
    btnRow->addStretch(1);
    btnRow->addWidget(btnClose);
    root->addLayout(btnRow);

    connect(btnForceEx, &QPushButton::clicked, &dlg, [this, &dlg]() {
        config_.wasapiMode = audio::WasapiMode::Exclusive;
        core::saveConfiguration(config_);
        agcDetector_.reset();
        if (engine_.isCapturing()) {
            engine_.startCapture(config_);
        }
        dlg.accept();
    });
    connect(btnOpenSound, &QPushButton::clicked, &dlg, []() {
#ifdef _WIN32
        QProcess::startDetached(QStringLiteral("rundll32.exe"),
                                {QStringLiteral("shell32.dll,Control_RunDLL"), QStringLiteral("mmsys.cpl,,1")});
#else
        if (!QProcess::startDetached(QStringLiteral("pavucontrol"), {})) {
            QProcess::startDetached(QStringLiteral("gnome-control-center"), {QStringLiteral("sound")});
        }
#endif
    });
    connect(btnClose, &QPushButton::clicked, &dlg, &QDialog::accept);
    dlg.exec();
}

void MainWindow::onOpenSettings() {
    const auto rates = engine_.deviceManager().probeSupportedSampleRates(
        config_.inputDeviceId, audio::DeviceDirection::Input);

    SettingsDialog dlg(config_, rates, this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }

    const core::AppConfiguration updated = dlg.resultConfiguration();
    const bool langChanged = (updated.languagePref != config_.languagePref);
    const bool needsRestart = engine_.isCapturing() && (
        updated.sampleRate != config_.sampleRate ||
        updated.wasapiMode != config_.wasapiMode ||
        updated.fftSize != config_.fftSize ||
        updated.windowType != config_.windowType);

    config_ = updated;
    core::i18n::setLanguagePreference(config_.languagePref);
    core::saveConfiguration(config_);
    if (langChanged) {
        emit languageSwitchRequested();
        return;
    }

    spectrumWidget_->setDefaultRange(config_.minFreqHz, config_.maxFreqHz, config_.minDb, config_.maxDb);
    spectrumWidget_->setCoherenceThreshold(config_.coherenceThreshold);
    engine_.setVisualGainDb(config_.visualGainDb);
    engine_.setAveragingTimeMs(config_.averagingTimeMs);
    engine_.setTfAveragingTimeMs(config_.tfAveragingTimeMs);
    engine_.setChannelMode(config_.channelMode);
    engine_.setReferenceSource(config_.referenceSource);
    engine_.setPeakHoldSettings(config_.peakHoldMode, config_.peakHoldTimeSec, config_.peakDecayDbPerSec);

    if (const int idx = cbRefSource_->findData(static_cast<int>(config_.referenceSource)); idx >= 0) {
        cbRefSource_->blockSignals(true);
        cbRefSource_->setCurrentIndex(idx);
        cbRefSource_->blockSignals(false);
    }

    if (needsRestart) {
        engine_.startCapture(config_);
    }
}

void MainWindow::updateCaptureStatusUi(const audio::CaptureStatus& status) {
    lastRawModeAccepted_ = status.rawModeAccepted;
    lastCaptureModeLabel_ = status.message;
    switch (status.state) {
    case audio::CaptureState::Running:
        lblCaptureBadge_->setText(QStringLiteral("● %1 | %2 Hz | %3 ch")
            .arg(trUi(status.message))
            .arg(status.activeSampleRate)
            .arg(status.activeChannels));
        if (status.rawModeAccepted) {
            lblCaptureBadge_->setStyleSheet(QStringLiteral("color: #00E676; border-color: #145C38; background: #0E2318;"));
        } else {
            lblCaptureBadge_->setStyleSheet(QStringLiteral("color: #FFB300; border-color: #6B500F; background: #261E09;"));
        }
        break;
    case audio::CaptureState::DeviceLost:
    case audio::CaptureState::Reconnecting:
        lblCaptureBadge_->setText(QStringLiteral("● %1").arg(trUi(status.message)));
        lblCaptureBadge_->setStyleSheet(QStringLiteral("color: #FFB300; border-color: #6B500F; background: #261E09;"));
        break;
    case audio::CaptureState::Error:
        lblCaptureBadge_->setText(trUi("● ERRO: %1").arg(trUi(status.message)));
        lblCaptureBadge_->setStyleSheet(QStringLiteral("color: #FF6B81; border-color: #7A2332; background: #2B1117;"));
        break;
    case audio::CaptureState::Stopped:
    default:
        lblCaptureBadge_->setText(trUi("● PARADO"));
        lblCaptureBadge_->setStyleSheet(QString());
        break;
    }
}

void MainWindow::updatePinkNoiseStatusUi(bool active, const std::string& msg) {
    btnPinkNoise_->setProperty("active", active);
    if (active) {
        btnPinkNoise_->setText(trUi("SINAL ATIVO"));
    } else {
        btnPinkNoise_->setText(config_.generatorWaveform == dsp::GeneratorWaveform::PinkNoise
            ? trUi("GERAR PINK NOISE")
            : trUi("GERAR SINAL"));
    }
    btnPinkNoise_->style()->unpolish(btnPinkNoise_);
    btnPinkNoise_->style()->polish(btnPinkNoise_);
    btnStopPink_->setEnabled(active);

    if (active) {
        lblPinkBadge_->setText(QStringLiteral("● %1").arg(trUi(msg)));
        lblPinkBadge_->setStyleSheet(QStringLiteral("color: #F3A6FF; border-color: #9C27B0; background: #30103B;"));
    } else {
        lblPinkBadge_->setText(trUi("GERADOR: OFF"));
        lblPinkBadge_->setStyleSheet(QString());
    }
}

void MainWindow::onCursorMoved(const QString& readout, bool) {
    lblCursorReadout_->setText(readout);
}

void MainWindow::onUiTick() {
    // 1. Live raw input meters, clipping latch, AGC detector, and SPL/Leq HUD
    const auto& meters = engine_.inputMeters();
    const float peakDb = meters.peakDbfs.load(std::memory_order_relaxed);
    const float rmsDb = meters.rmsDbfs.load(std::memory_order_relaxed);
    const bool clip = meters.clipping.load(std::memory_order_relaxed);
    levelMeter_->setLevels(peakDb, rmsDb, clip);
    const auto splSnap = engine_.splSnapshot();
    splHud_->updateSnapshot(splSnap);
    if (!paused_) {
        if (decibelMeterWidget_) {
            decibelMeterWidget_->pushSnapshot(splSnap, 0.016f);
        }
        if (floatingDecibelWidget_ && floatingDecibelDialog_ && floatingDecibelDialog_->isVisible()) {
            floatingDecibelWidget_->pushSnapshot(splSnap, 0.016f);
        }
    }

    if (engine_.isCapturing()) {
        const bool wasAgc = agcDetector_.isSuspected();
        const bool nowAgc = agcDetector_.update(rmsDb, 0.016f);
        if (wasAgc != nowAgc) {
            updateIntegratedMicWarning();
        }
    }

    if (lblClipBadge_->property("clipping").toBool() != clip) {
        lblClipBadge_->setProperty("clipping", clip);
        lblClipBadge_->style()->unpolish(lblClipBadge_);
        lblClipBadge_->style()->polish(lblClipBadge_);
    }

    // 2. Freeze plot & spectrograph updates when PAUSED while audio capture continues
    if (!paused_) {
        if (engine_.consumeLatestFrame(lastFrame_)) {
            hasSpectrumFrame_ = true;
            spectrumWidget_->setSpectrumFrame(lastFrame_);
            if (config_.viewMode == audio::AnalyzerViewMode::RtaSpectrum && config_.showSpectrogram) {
                spectrogramWidget_->pushSpectrumFrame(lastFrame_);
            }

            if (++assistantTickCounter_ >= 6) {
                assistantTickCounter_ = 0;
                if (btnFeedbackFinder_->isChecked()) {
                    const float minProm = assistantDialog_ ? assistantDialog_->feedbackMinProminenceDb() : 6.5f;
                    const auto peaks = dsp::detectFeedbackPeaks(
                        lastFrame_.currentDb.data(), lastFrame_.numBins, lastFrame_.binWidthHz, 5, minProm, -85.0f);
                    spectrumWidget_->setFeedbackPeaksOverlay(true, peaks);
                }
                if (assistantDialog_ && assistantDialog_->isVisible()) {
                    assistantDialog_->updateLiveSpectrum(lastFrame_, config_.splCalibrated, config_.splOffsetDb);
                }
            }
        }
        if (config_.viewMode == audio::AnalyzerViewMode::TransferFunction
            && engine_.consumeLatestTransferFrame(lastTfFrame_)) {
            hasTfFrame_ = true;
            spectrumWidget_->setTransferFrame(lastTfFrame_);
            if (osmLabDialog_ && osmLabDialog_->isVisible()) {
                osmLabDialog_->updateLiveTransferFrame(lastTfFrame_);
            }
        }
    }

    // 3. Push compact live telemetry snapshot to Remote Wi-Fi Web Server (~5 Hz when running)
    if (remoteServer_.isRunning() && (++remoteTickCounter_ >= 12)) {
        remoteTickCounter_ = 0;
        core::RemoteTelemetrySnapshot ts;
        ts.capturing = engine_.isCapturing();
        ts.splCalibrated = config_.splCalibrated;
        ts.alarmLimitDb = config_.splCalibrated ? config_.splLimitThresholdDb : config_.splLimitDbfs;
        ts.leqADb = splSnap.leqA;
        ts.fastADb = splSnap.fastA;
        ts.slowADb = splSnap.slowA;
        ts.fastCDb = splSnap.fastC;
        ts.peakCDb = splSnap.peakC;
        ts.sampleRate = engine_.activeSampleRate();
        if (decibelMeterWidget_) {
            const auto& trk = decibelMeterWidget_->sessionTracker();
            ts.primaryDb = trk.currentDb();
            ts.alarmActive = trk.isLimitExceededNow();
            ts.exceedanceCount = trk.exceedanceCount();
        } else {
            ts.primaryDb = config_.splCalibrated ? splSnap.leqA : splSnap.fastA;
        }
        if (hasSpectrumFrame_ && lastFrame_.numBins >= 4 && lastFrame_.binWidthHz > 0.0) {
            ts.dominantFreqHz = lastFrame_.dominantFreqHz;
            ts.dominantLevelDb = lastFrame_.dominantLevelDb + (config_.splCalibrated ? config_.splOffsetDb : 0.0f);
            constexpr int kPts = 96;
            ts.spectrumPointsFreqHz.reserve(kPts);
            ts.spectrumPointsDb.reserve(kPts);
            const double logMin = std::log10(20.0);
            const double logMax = std::log10(20000.0);
            for (int i = 0; i < kPts; ++i) {
                const double f = std::pow(10.0, logMin + (static_cast<double>(i) / (kPts - 1)) * (logMax - logMin));
                const auto idx = static_cast<std::size_t>(std::clamp(std::llround(f / lastFrame_.binWidthHz), 0LL, static_cast<long long>(lastFrame_.numBins - 1)));
                ts.spectrumPointsFreqHz.push_back(static_cast<float>(f));
                ts.spectrumPointsDb.push_back(lastFrame_.currentDb[idx]);
            }
        }
        remoteServer_.updateTelemetry(ts);
        if (osmLabDialog_ && osmLabDialog_->isVisible()) {
            osmLabDialog_->updateServerStatus();
        }
    }
}

} // namespace pa::ui
