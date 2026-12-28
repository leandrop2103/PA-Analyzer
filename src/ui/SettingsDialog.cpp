#include "pa_analyzer/ui/SettingsDialog.hpp"
#include "pa_analyzer/ui/UiTr.hpp"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace pa::ui {

SettingsDialog::SettingsDialog(const core::AppConfiguration& current,
                               const std::vector<std::uint32_t>& availableSampleRates,
                               QWidget* parent)
    : QDialog(parent)
    , config_(current) {
    setWindowTitle(trUi("Configurações Avançadas — PA Analyzer"));
    setMinimumWidth(680);

    auto* mainLayout = new QVBoxLayout(this);
    auto* cols = new QHBoxLayout();

    auto* leftCol = new QVBoxLayout();
    auto* rightCol = new QVBoxLayout();

    // 1. Audio Capture Group
    auto* audioGroup = new QGroupBox(trUi("Captura & Roteamento WASAPI"), this);
    auto* audioForm = new QFormLayout(audioGroup);

    cbSampleRate_ = new QComboBox(audioGroup);
    if (availableSampleRates.empty()) {
        for (auto r : {44100u, 48000u, 96000u}) cbSampleRate_->addItem(QStringLiteral("%1 Hz").arg(r), r);
    } else {
        for (const auto rate : availableSampleRates) {
            cbSampleRate_->addItem(QStringLiteral("%1 Hz").arg(rate), rate);
        }
    }
    if (const int idx = cbSampleRate_->findData(config_.sampleRate); idx >= 0) {
        cbSampleRate_->setCurrentIndex(idx);
    }
    audioForm->addRow(trUi("Taxa de Amostragem:"), cbSampleRate_);

    cbWasapiMode_ = new QComboBox(audioGroup);
    cbWasapiMode_->addItem(trUi("Shared [RAW] (Recomendado — desativa APOs)"), static_cast<int>(audio::WasapiMode::SharedRaw));
    cbWasapiMode_->addItem(trUi("Shared (Padrão Windows)"), static_cast<int>(audio::WasapiMode::Shared));
    cbWasapiMode_->addItem(trUi("Exclusive (Acesso direto ao hardware)"), static_cast<int>(audio::WasapiMode::Exclusive));
    if (const int idx = cbWasapiMode_->findData(static_cast<int>(config_.wasapiMode)); idx >= 0) {
        cbWasapiMode_->setCurrentIndex(idx);
    }
    audioForm->addRow(trUi("Modo WASAPI:"), cbWasapiMode_);

    cbChannelMode_ = new QComboBox(audioGroup);
    cbChannelMode_->addItem(trUi("Mono Mix (Média dos canais)"), static_cast<int>(audio::ChannelMode::MonoMix));
    cbChannelMode_->addItem(trUi("Canal 1 (L — Microfone Medição)"), static_cast<int>(audio::ChannelMode::Channel0));
    cbChannelMode_->addItem(trUi("Canal 2 (R)"), static_cast<int>(audio::ChannelMode::Channel1));
    cbChannelMode_->addItem(trUi("Canal 3"), static_cast<int>(audio::ChannelMode::Channel2));
    cbChannelMode_->addItem(trUi("Canal 4"), static_cast<int>(audio::ChannelMode::Channel3));
    if (const int idx = cbChannelMode_->findData(static_cast<int>(config_.channelMode)); idx >= 0) {
        cbChannelMode_->setCurrentIndex(idx);
    }
    audioForm->addRow(trUi("Canal de Medição:"), cbChannelMode_);

    cbRefSource_ = new QComboBox(audioGroup);
    cbRefSource_->addItem(trUi("Canal 2 (R — Cabo Mesa/Processador)"), static_cast<int>(audio::ReferenceSource::InputChannel1));
    cbRefSource_->addItem(trUi("Canal 1 (L)"), static_cast<int>(audio::ReferenceSource::InputChannel0));
    cbRefSource_->addItem(trUi("Gerador Interno (Loopback 1-Mic)"), static_cast<int>(audio::ReferenceSource::InternalGenerator));
    if (const int idx = cbRefSource_->findData(static_cast<int>(config_.referenceSource)); idx >= 0) {
        cbRefSource_->setCurrentIndex(idx);
    }
    audioForm->addRow(trUi("Canal de Referência (TF):"), cbRefSource_);

    leftCol->addWidget(audioGroup);

    // 2. FFT / DSP Group
    auto* dspGroup = new QGroupBox(trUi("Analisador FFT & RTA"), this);
    auto* dspForm = new QFormLayout(dspGroup);

    cbFftSize_ = new QComboBox(dspGroup);
    for (std::size_t n : {2048u, 4096u, 8192u, 16384u}) {
        cbFftSize_->addItem(trUi("%1 pontos").arg(n), static_cast<qulonglong>(n));
    }
    if (const int idx = cbFftSize_->findData(static_cast<qulonglong>(config_.fftSize)); idx >= 0) {
        cbFftSize_->setCurrentIndex(idx);
    }
    dspForm->addRow(trUi("Tamanho da FFT:"), cbFftSize_);

    cbWindowType_ = new QComboBox(dspGroup);
    cbWindowType_->addItem(trUi("Hann (Padrão)"), static_cast<int>(dsp::WindowType::Hann));
    cbWindowType_->addItem(QStringLiteral("Hamming"), static_cast<int>(dsp::WindowType::Hamming));
    cbWindowType_->addItem(QStringLiteral("Blackman-Harris (-92 dB)"), static_cast<int>(dsp::WindowType::BlackmanHarris));
    if (const int idx = cbWindowType_->findData(static_cast<int>(config_.windowType)); idx >= 0) {
        cbWindowType_->setCurrentIndex(idx);
    }
    dspForm->addRow(trUi("Janela:"), cbWindowType_);

    spAvgMs_ = new QDoubleSpinBox(dspGroup);
    spAvgMs_->setRange(0.0, 5000.0);
    spAvgMs_->setSingleStep(25.0);
    spAvgMs_->setSuffix(QStringLiteral(" ms"));
    spAvgMs_->setValue(config_.averagingTimeMs);
    dspForm->addRow(trUi("Média Temporal RTA:"), spAvgMs_);

    spVisualGainDb_ = new QDoubleSpinBox(dspGroup);
    spVisualGainDb_->setRange(-24.0, 48.0);
    spVisualGainDb_->setSingleStep(1.0);
    spVisualGainDb_->setSuffix(QStringLiteral(" dB"));
    spVisualGainDb_->setValue(config_.visualGainDb);
    dspForm->addRow(trUi("Ganho Visual (display):"), spVisualGainDb_);

    leftCol->addWidget(dspGroup);

    // 3. Dual-Channel Transfer Function Group
    auto* tfGroup = new QGroupBox(trUi("Função de Transferência Dual-Channel H1(f)"), this);
    auto* tfForm = new QFormLayout(tfGroup);

    spTfAvgMs_ = new QDoubleSpinBox(tfGroup);
    spTfAvgMs_->setRange(50.0, 10000.0);
    spTfAvgMs_->setSingleStep(50.0);
    spTfAvgMs_->setSuffix(QStringLiteral(" ms"));
    spTfAvgMs_->setValue(config_.tfAveragingTimeMs);
    tfForm->addRow(trUi("Média Cross-Espectral:"), spTfAvgMs_);

    spCohThresh_ = new QDoubleSpinBox(tfGroup);
    spCohThresh_->setRange(0.0, 95.0);
    spCohThresh_->setSingleStep(5.0);
    spCohThresh_->setSuffix(QStringLiteral(" %"));
    spCohThresh_->setValue(config_.coherenceThreshold * 100.0f);
    spCohThresh_->setToolTip(trUi("Oculta/esmaece trechos de Magnitude e Fase com coerência abaixo deste valor."));
    tfForm->addRow(QStringLiteral("Coherence Blanking:"), spCohThresh_);

    rightCol->addWidget(tfGroup);

    // 4. Peak Hold Group
    auto* peakGroup = new QGroupBox(QStringLiteral("Peak Hold"), this);
    auto* peakForm = new QFormLayout(peakGroup);

    cbPeakMode_ = new QComboBox(peakGroup);
    cbPeakMode_->addItem(trUi("Infinito (até limpar)"), static_cast<int>(dsp::PeakHoldMode::Infinite));
    cbPeakMode_->addItem(trUi("Retenção + Decaimento"), static_cast<int>(dsp::PeakHoldMode::Decay));
    if (const int idx = cbPeakMode_->findData(static_cast<int>(config_.peakHoldMode)); idx >= 0) {
        cbPeakMode_->setCurrentIndex(idx);
    }
    peakForm->addRow(trUi("Modo Peak Hold:"), cbPeakMode_);

    spPeakHoldSec_ = new QDoubleSpinBox(peakGroup);
    spPeakHoldSec_->setRange(0.0, 30.0);
    spPeakHoldSec_->setSingleStep(0.5);
    spPeakHoldSec_->setSuffix(QStringLiteral(" s"));
    spPeakHoldSec_->setValue(config_.peakHoldTimeSec);
    peakForm->addRow(trUi("Tempo de Retenção:"), spPeakHoldSec_);

    spPeakDecayDbSec_ = new QDoubleSpinBox(peakGroup);
    spPeakDecayDbSec_->setRange(0.5, 40.0);
    spPeakDecayDbSec_->setSingleStep(0.5);
    spPeakDecayDbSec_->setSuffix(QStringLiteral(" dB/s"));
    spPeakDecayDbSec_->setValue(config_.peakDecayDbPerSec);
    peakForm->addRow(trUi("Taxa de Decaimento:"), spPeakDecayDbSec_);

    auto updatePeakFields = [this]() {
        const bool isDecay = (cbPeakMode_->currentData().toInt() == static_cast<int>(dsp::PeakHoldMode::Decay));
        spPeakHoldSec_->setEnabled(isDecay);
        spPeakDecayDbSec_->setEnabled(isDecay);
    };
    connect(cbPeakMode_, qOverload<int>(&QComboBox::currentIndexChanged), this, updatePeakFields);
    updatePeakFields();

    rightCol->addWidget(peakGroup);

    // 5. Display range
    auto* dispGroup = new QGroupBox(trUi("Escala Vertical RTA (Base dBFS)"), this);
    auto* dispForm = new QFormLayout(dispGroup);

    spMinDb_ = new QDoubleSpinBox(dispGroup);
    spMinDb_->setRange(-140.0, -30.0);
    spMinDb_->setSingleStep(5.0);
    spMinDb_->setSuffix(QStringLiteral(" dBFS"));
    spMinDb_->setValue(config_.minDb);
    dispForm->addRow(trUi("Mínimo:"), spMinDb_);

    spMaxDb_ = new QDoubleSpinBox(dispGroup);
    spMaxDb_->setRange(-30.0, 20.0);
    spMaxDb_->setSingleStep(5.0);
    spMaxDb_->setSuffix(QStringLiteral(" dBFS"));
    spMaxDb_->setValue(config_.maxDb);
    dispForm->addRow(trUi("Máximo:"), spMaxDb_);

    rightCol->addWidget(dispGroup);

    // 6. Interface Language Group
    auto* langGroup = new QGroupBox(trUi("Idioma / Language / Idioma"), this);
    auto* langForm = new QFormLayout(langGroup);
    cbLanguage_ = new QComboBox(langGroup);
    cbLanguage_->addItem(trUi("Auto (Idioma do Sistema)"), static_cast<int>(core::i18n::LanguagePref::SystemAuto));
    cbLanguage_->addItem(QStringLiteral("English (US)"), static_cast<int>(core::i18n::LanguagePref::EnUS));
    cbLanguage_->addItem(QStringLiteral("Español"), static_cast<int>(core::i18n::LanguagePref::Es));
    cbLanguage_->addItem(QStringLiteral("Português (Brasil)"), static_cast<int>(core::i18n::LanguagePref::PtBR));
    if (const int idx = cbLanguage_->findData(static_cast<int>(config_.languagePref)); idx >= 0) {
        cbLanguage_->setCurrentIndex(idx);
    }
    langForm->addRow(trUi("Idioma da Interface:"), cbLanguage_);
    rightCol->addWidget(langGroup);

    cols->addLayout(leftCol, 1);
    cols->addLayout(rightCol, 1);
    mainLayout->addLayout(cols);

    auto* note = new QLabel(
        trUi("Nota Técnica: Medições de fase/delay em tempo real exigem 2 canais físicos sincronizados "
                       "(Microfone + Cabo de Referência). O modo Loopback Interno inclui a latência dos buffers de áudio do Windows."),
        this);
    note->setWordWrap(true);
    note->setStyleSheet(QStringLiteral("color: #8D9BB3; font-size: 8.5pt; padding: 4px 2px;"));
    mainLayout->addWidget(note);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(trUi("Aplicar"));
    buttons->button(QDialogButtonBox::Cancel)->setText(trUi("Cancelar"));
    connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::applyChanges);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    mainLayout->addWidget(buttons);
}

void SettingsDialog::applyChanges() {
    config_.sampleRate = cbSampleRate_->currentData().toUInt();
    config_.wasapiMode = static_cast<audio::WasapiMode>(cbWasapiMode_->currentData().toInt());
    config_.channelMode = static_cast<audio::ChannelMode>(cbChannelMode_->currentData().toInt());
    config_.referenceSource = static_cast<audio::ReferenceSource>(cbRefSource_->currentData().toInt());

    config_.fftSize = static_cast<std::size_t>(cbFftSize_->currentData().toULongLong());
    config_.windowType = static_cast<dsp::WindowType>(cbWindowType_->currentData().toInt());
    config_.averagingTimeMs = static_cast<float>(spAvgMs_->value());
    config_.visualGainDb = static_cast<float>(spVisualGainDb_->value());

    config_.tfAveragingTimeMs = static_cast<float>(spTfAvgMs_->value());
    config_.coherenceThreshold = static_cast<float>(spCohThresh_->value() * 0.01);

    config_.peakHoldMode = static_cast<dsp::PeakHoldMode>(cbPeakMode_->currentData().toInt());
    config_.peakHoldTimeSec = static_cast<float>(spPeakHoldSec_->value());
    config_.peakDecayDbPerSec = static_cast<float>(spPeakDecayDbSec_->value());

    config_.minDb = static_cast<float>(spMinDb_->value());
    config_.maxDb = static_cast<float>(spMaxDb_->value());
    if (config_.maxDb <= config_.minDb + 15.0f) {
        config_.maxDb = config_.minDb + 20.0f;
    }
    if (cbLanguage_) {
        config_.languagePref = static_cast<core::i18n::LanguagePref>(cbLanguage_->currentData().toInt());
    }

    accept();
}

} // namespace pa::ui
