#include "pa_analyzer/ui/SplHudWidget.hpp"

#include "pa_analyzer/ui/Theme.hpp"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace pa::ui {

SplHudWidget::SplHudWidget(QWidget* parent)
    : QWidget(parent) {
    setMinimumHeight(46);
    setMaximumHeight(50);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(8, 4, 8, 4);
    layout->setSpacing(6);
    layout->addStretch(1);

    btnOpenMeter_ = new QPushButton(QStringLiteral("Decibelímetro"), this);
    btnOpenMeter_->setMaximumWidth(118);
    btnOpenMeter_->setStyleSheet(QStringLiteral(
        "QPushButton { background-color: #133326; border: 1px solid #00E676; color: #9FFFCB; font-weight: bold; border-radius: 5px; padding: 4px 8px; }"
        "QPushButton:hover { background-color: #1A4735; }"));
    btnOpenMeter_->setToolTip(QStringLiteral("Abrir painel completo do Decibelímetro (mostrador gigante, limite de alarme, histórico e CSV)"));

    btnResetLeq_ = new QPushButton(QStringLiteral("Zerar Leq"), this);
    btnResetLeq_->setMaximumWidth(84);
    btnResetLeq_->setToolTip(QStringLiteral("Reinicia o integrador de média energética Leq, MIN/MAX e picos SPL"));

    btnCalibrate_ = new QPushButton(QStringLiteral("Calibrar SPL"), this);
    btnCalibrate_->setMaximumWidth(108);
    btnCalibrate_->setToolTip(QStringLiteral("Calibrar com calibrador acústico (94/114 dB), igualar com decibelímetro externo ou ajustar limites"));

    layout->addWidget(btnOpenMeter_);
    layout->addWidget(btnResetLeq_);
    layout->addWidget(btnCalibrate_);

    connect(btnOpenMeter_, &QPushButton::clicked, this, &SplHudWidget::openDecibelMeterClicked);
    connect(btnCalibrate_, &QPushButton::clicked, this, &SplHudWidget::calibrateClicked);
    connect(btnResetLeq_, &QPushButton::clicked, this, &SplHudWidget::resetLeqClicked);
}

void SplHudWidget::setThresholds(float warnDb, float limitDb, float warnDbfs, float limitDbfs) noexcept {
    warnDb_ = warnDb;
    limitDb_ = std::max(warnDb + 0.5f, limitDb);
    warnDbfs_ = warnDbfs;
    limitDbfs_ = std::max(warnDbfs + 0.5f, limitDbfs);
    update();
}

void SplHudWidget::setCalibrationMode(audio::SplCalibrationMode mode) noexcept {
    calMode_ = mode;
    update();
}

void SplHudWidget::updateSnapshot(const dsp::SplSnapshot& snap) {
    snap_ = snap;
    alarmPhase_ += 0.22f;
    if (alarmPhase_ > 6.283185f) alarmPhase_ -= 6.283185f;
    update();
}

void SplHudWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const float evalVal = snap_.calibrated ? std::max(snap_.fastA, snap_.leqA) : snap_.fastA;
    const float effWarn = snap_.calibrated ? warnDb_ : warnDbfs_;
    const float effLim  = snap_.calibrated ? limitDb_ : limitDbfs_;
    const bool overLim  = (evalVal >= effLim && evalVal > -130.0f);
    const bool overWarn = (!overLim && evalVal >= effWarn && evalVal > -130.0f);

    const QRect box = rect().adjusted(0, 1, 0, -1);
    if (overLim && visualAlarmEnabled_) {
        const float pulse = 0.5f + 0.5f * std::sin(alarmPhase_ * 2.0f);
        p.setBrush(QColor(static_cast<int>(45 + 35 * pulse), 10, 18));
        p.setPen(QPen(QColor(255, static_cast<int>(25 + 65 * pulse), 68), 1.8));
    } else {
        p.setBrush(theme::kBgPanel);
        p.setPen(theme::kBorder);
    }
    p.drawRoundedRect(box, 7, 7);

    QColor trafficBg("#0F291E");
    QColor trafficBorder("#00C853");
    QColor trafficText("#69F0AE");
    if (overLim) {
        trafficBg = QColor("#4A0E1C");
        trafficBorder = QColor("#FF1744");
        trafficText = QColor("#FF8A80");
    } else if (overWarn) {
        trafficBg = QColor("#382806");
        trafficBorder = QColor("#FFB300");
        trafficText = QColor("#FFE57F");
    }

    auto fmtVal = [](float v) -> QString {
        if (v <= -135.0f) return QStringLiteral("—");
        return QString::number(v, 'f', 1);
    };

    const QString unit = snap_.calibrated ? QStringLiteral("dB SPL") : QStringLiteral("dBFS");
    const QString leqSpan = (snap_.leqWindowSeconds >= 60)
        ? QStringLiteral("%1m").arg(snap_.leqWindowSeconds / 60)
        : QStringLiteral("%1s").arg(snap_.leqWindowSeconds);

    // 1. Calibration status pill
    QRect calPill(10, 8, 152, height() - 16);
    const bool isEst = (snap_.calibrated && calMode_ == audio::SplCalibrationMode::ExternalReference);
    if (snap_.calibrated && !isEst) {
        p.setBrush(QColor("#0E291B"));
        p.setPen(QPen(QColor("#00E676"), 1.0));
    } else if (isEst) {
        p.setBrush(QColor("#0E2333"));
        p.setPen(QPen(QColor("#29B6F6"), 1.0));
    } else {
        p.setBrush(QColor("#29200C"));
        p.setPen(QPen(QColor("#FFB300"), 1.0));
    }
    p.drawRoundedRect(calPill, 5, 5);

    QFont fSmall = font();
    fSmall.setPointSizeF(7.8);
    fSmall.setBold(true);
    p.setFont(fSmall);
    p.setPen(!snap_.calibrated ? QColor("#FFD54F") : (isEst ? QColor("#81D4FA") : QColor("#69F0AE")));
    p.drawText(calPill, Qt::AlignCenter,
               !snap_.calibrated ? QStringLiteral("● MODO dBFS (NÃO CAL)")
                                 : (isEst ? QStringLiteral("● SPL ESTIMADO (REF)")
                                          : QStringLiteral("● SPL CALIBRADO (IEC)")));

    // 2. Main Traffic-Light LAeq / Alarm block
    int x = calPill.right() + 10;
    QRect leqRect(x, 6, 198, height() - 12);
    p.setBrush(trafficBg);
    p.setPen(QPen(trafficBorder, 1.5));
    p.drawRoundedRect(leqRect, 6, 6);

    QFont fBig = font();
    fBig.setPointSizeF(11.5);
    fBig.setBold(true);
    p.setFont(fBig);
    p.setPen(trafficText);
    const QString mainText = overLim
        ? QStringLiteral("🚨 LIMITE! %1").arg(fmtVal(evalVal))
        : QStringLiteral("LAeq(%1): %2").arg(leqSpan, fmtVal(snap_.leqA));
    p.drawText(leqRect.adjusted(10, 0, -8, 0), Qt::AlignVCenter | Qt::AlignLeft, mainText);

    // 3. Secondary metric cards
    x = leqRect.right() + 10;
    const int availRight = width() - 340;

    struct Metric {
        QString label;
        QString value;
        QColor color;
    };
    const std::array<Metric, 4> metrics{{
        {QStringLiteral("A (Fast / Slow)"),
         QStringLiteral("%1 / %2 %3").arg(fmtVal(snap_.fastA), fmtVal(snap_.slowA), unit),
         QColor("#29B6F6")},
        {QStringLiteral("C (Fast / Slow)"),
         QStringLiteral("%1 / %2 %3").arg(fmtVal(snap_.fastC), fmtVal(snap_.slowC), unit),
         QColor("#80CBC4")},
        {QStringLiteral("Limite Alarme"),
         QStringLiteral("%1 %2").arg(QString::number(effLim, 'f', 1), unit),
         overLim ? QColor("#FF5252") : QColor("#CE93D8")},
        {QStringLiteral("Peak C / Z"),
         QStringLiteral("%1 / %2 %3").arg(fmtVal(snap_.peakC), fmtVal(snap_.peakZ), unit),
         QColor("#FFAB91")}
    }};

    QFont fTitle = font();
    fTitle.setPointSizeF(7.5);
    fTitle.setBold(true);
    QFont fVal = font();
    fVal.setPointSizeF(9.2);
    fVal.setBold(true);

    for (const auto& m : metrics) {
        if (x + 146 > availRight) break;
        QRect card(x, 6, 150, height() - 12);
        p.setBrush(QColor("#0F141D"));
        p.setPen(theme::kBorder);
        p.drawRoundedRect(card, 5, 5);

        p.setFont(fTitle);
        p.setPen(theme::kTextSecondary);
        p.drawText(card.adjusted(8, 3, -6, 0), Qt::AlignTop | Qt::AlignLeft, m.label);

        p.setFont(fVal);
        p.setPen(m.color);
        p.drawText(card.adjusted(8, 0, -6, -4), Qt::AlignBottom | Qt::AlignLeft, m.value);

        x += 156;
    }
}

// ============================================================================
// SplCalibrationDialog
// ============================================================================

SplCalibrationDialog::SplCalibrationDialog(const core::AppConfiguration& current,
                                           std::function<float()> readLiveSlowZDbfs,
                                           std::function<float()> readLiveSlowADbfs,
                                           std::function<float()> readLiveSlowCDbfs,
                                           QWidget* parent)
    : QDialog(parent)
    , cfg_(current)
    , readLiveSlowZDbfs_(std::move(readLiveSlowZDbfs))
    , readLiveSlowADbfs_(std::move(readLiveSlowADbfs))
    , readLiveSlowCDbfs_(std::move(readLiveSlowCDbfs)) {
    setWindowTitle(QStringLiteral("Calibração SPL, Referência Externa & Limites de Alarme — PA Analyzer"));
    setMinimumWidth(530);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(8);

    // 1A. Official Acoustic Calibrator
    auto* calGroup = new QGroupBox(QStringLiteral("1. Calibração Oficial com Calibrador Acústico (IEC 61672)"), this);
    auto* calForm = new QFormLayout(calGroup);

    cbRefTone_ = new QComboBox(calGroup);
    cbRefTone_->addItem(QStringLiteral("94.0 dB SPL @ 1 kHz (1 Pa)"), 94.0);
    cbRefTone_->addItem(QStringLiteral("114.0 dB SPL @ 1 kHz (10 Pa)"), 114.0);
    cbRefTone_->addItem(QStringLiteral("104.0 dB SPL @ 1 kHz"), 104.0);
    calForm->addRow(QStringLiteral("Calibrador de Referência:"), cbRefTone_);

    lblLiveDbfs_ = new QLabel(QStringLiteral("Entrada atual: — dBFS"), calGroup);
    lblLiveDbfs_->setObjectName(QStringLiteral("readoutLabel"));
    calForm->addRow(QStringLiteral("Leitura Digital Ao Vivo:"), lblLiveDbfs_);

    auto* btnCapture = new QPushButton(QStringLiteral("Capturar Tom do Calibrador (1 kHz)"), calGroup);
    btnCapture->setObjectName(QStringLiteral("btnStart"));
    calForm->addRow(btnCapture);
    root->addWidget(calGroup);

    // 1B. Quick Match with External Handheld Decibel Meter
    auto* extGroup = new QGroupBox(QStringLiteral("2. Igualar com Decibelímetro Externo (Referência Rápida de Campo)"), this);
    auto* extForm = new QFormLayout(extGroup);

    auto* extHint = new QLabel(
        QStringLiteral("Com som constante tocando no ambiente (ex.: Pink Noise), veja quantos dB o seu decibelímetro de mão "
                       "está marcando ao lado do microfone e clique em \"Igualar Leitura Agora\"."),
        extGroup);
    extHint->setWordWrap(true);
    extHint->setStyleSheet(QStringLiteral("color: #A8B7CC; font-size: 8.4pt;"));
    extForm->addRow(extHint);

    auto* extRow = new QHBoxLayout();
    cbExtWeighting_ = new QComboBox(extGroup);
    cbExtWeighting_->addItem(QStringLiteral("Meu decibelímetro está em dBA"), 0);
    cbExtWeighting_->addItem(QStringLiteral("Meu decibelímetro está em dBC"), 1);

    spExtReadingDb_ = new QDoubleSpinBox(extGroup);
    spExtReadingDb_->setRange(35.0, 130.0);
    spExtReadingDb_->setDecimals(1);
    spExtReadingDb_->setSingleStep(0.5);
    spExtReadingDb_->setValue(85.0);
    spExtReadingDb_->setSuffix(QStringLiteral(" dB"));

    auto* btnMatchExt = new QPushButton(QStringLiteral("Igualar Leitura Agora"), extGroup);
    extRow->addWidget(cbExtWeighting_);
    extRow->addWidget(spExtReadingDb_);
    extRow->addWidget(btnMatchExt);
    extForm->addRow(extRow);

    auto* offRow = new QHBoxLayout();
    spOffsetDb_ = new QDoubleSpinBox(extGroup);
    spOffsetDb_->setRange(40.0, 180.0);
    spOffsetDb_->setDecimals(1);
    spOffsetDb_->setSuffix(QStringLiteral(" dB (0 dBFS = X dB SPL)"));
    spOffsetDb_->setValue(cfg_.splOffsetDb);

    auto* btnRemove = new QPushButton(QStringLiteral("Desativar Calibração (usar dBFS)"), extGroup);
    btnRemove->setObjectName(QStringLiteral("btnStop"));
    offRow->addWidget(spOffsetDb_, 1);
    offRow->addWidget(btnRemove);
    extForm->addRow(QStringLiteral("Offset Ativo:"), offRow);

    lblStatus_ = new QLabel(extGroup);
    lblStatus_->setStyleSheet(QStringLiteral("font-weight: 700;"));
    extForm->addRow(lblStatus_);
    root->addWidget(extGroup);

    // 3. Alarm & Leq Limits
    auto* leqGroup = new QGroupBox(QStringLiteral("3. Janela Leq e Limites do Alarme Visual"), this);
    auto* leqForm = new QFormLayout(leqGroup);

    cbLeqWindow_ = new QComboBox(leqGroup);
    cbLeqWindow_->addItem(QStringLiteral("10 segundos (Teste rápido)"), 10);
    cbLeqWindow_->addItem(QStringLiteral("1 minuto (LAeq 1m)"), 60);
    cbLeqWindow_->addItem(QStringLiteral("5 minutos (LAeq 5m)"), 300);
    cbLeqWindow_->addItem(QStringLiteral("15 minutos (LAeq 15m - Show)"), 900);
    if (const int idx = cbLeqWindow_->findData(cfg_.leqWindowSeconds); idx >= 0) {
        cbLeqWindow_->setCurrentIndex(idx);
    }
    leqForm->addRow(QStringLiteral("Janela de Integração Leq:"), cbLeqWindow_);

    spWarnDb_ = new QDoubleSpinBox(leqGroup);
    spWarnDb_->setRange(40.0, 135.0);
    spWarnDb_->setDecimals(1);
    spWarnDb_->setSuffix(QStringLiteral(" dB SPL"));
    spWarnDb_->setValue(cfg_.splWarnThresholdDb);
    leqForm->addRow(QStringLiteral("Atenção Amarelo (modo SPL):"), spWarnDb_);

    spLimitDb_ = new QDoubleSpinBox(leqGroup);
    spLimitDb_->setRange(45.0, 140.0);
    spLimitDb_->setDecimals(1);
    spLimitDb_->setSuffix(QStringLiteral(" dB SPL"));
    spLimitDb_->setValue(cfg_.splLimitThresholdDb);
    leqForm->addRow(QStringLiteral("LIMITE ALARME Vermelho (modo SPL):"), spLimitDb_);

    spWarnDbfs_ = new QDoubleSpinBox(leqGroup);
    spWarnDbfs_->setRange(-100.0, -1.0);
    spWarnDbfs_->setDecimals(1);
    spWarnDbfs_->setSuffix(QStringLiteral(" dBFS"));
    spWarnDbfs_->setValue(cfg_.splWarnDbfs);
    leqForm->addRow(QStringLiteral("Atenção Amarelo (modo dBFS):"), spWarnDbfs_);

    spLimitDbfs_ = new QDoubleSpinBox(leqGroup);
    spLimitDbfs_->setRange(-95.0, 0.0);
    spLimitDbfs_->setDecimals(1);
    spLimitDbfs_->setSuffix(QStringLiteral(" dBFS"));
    spLimitDbfs_->setValue(cfg_.splLimitDbfs);
    leqForm->addRow(QStringLiteral("LIMITE ALARME Vermelho (modo dBFS):"), spLimitDbfs_);

    root->addWidget(leqGroup);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Salvar"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    root->addWidget(buttons);

    connect(btnCapture, &QPushButton::clicked, this, &SplCalibrationDialog::onCaptureCalibratorTone);
    connect(btnMatchExt, &QPushButton::clicked, this, &SplCalibrationDialog::onMatchExternalMeter);
    connect(btnRemove, &QPushButton::clicked, this, &SplCalibrationDialog::onRemoveCalibration);
    connect(spOffsetDb_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double val) {
        cfg_.splOffsetDb = static_cast<float>(val);
        cfg_.splCalibrated = true;
        if (cfg_.splCalibrationMode == audio::SplCalibrationMode::UncalibratedDbfs) {
            cfg_.splCalibrationMode = audio::SplCalibrationMode::ExternalReference;
        }
        refreshStatusText();
    });
    connect(buttons, &QDialogButtonBox::accepted, this, &SplCalibrationDialog::onAccept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    refreshStatusText();

    liveTimer_ = new QTimer(this);
    connect(liveTimer_, &QTimer::timeout, this, &SplCalibrationDialog::onLiveTick);
    liveTimer_->start(100);
    onLiveTick();
}

void SplCalibrationDialog::refreshStatusText() {
    if (!cfg_.splCalibrated) {
        lblStatus_->setText(QStringLiteral("Estado: NÃO CALIBRADO (operando honestamente em dBFS)"));
        lblStatus_->setStyleSheet(QStringLiteral("color: #FFD54F; font-weight: 700;"));
    } else if (cfg_.splCalibrationMode == audio::SplCalibrationMode::ExternalReference) {
        lblStatus_->setText(QStringLiteral("Estado: SPL ESTIMADO POR REF. EXTERNA (0 dBFS = %1 dB SPL)")
                                .arg(cfg_.splOffsetDb, 0, 'f', 1));
        lblStatus_->setStyleSheet(QStringLiteral("color: #4DD0E1; font-weight: 700;"));
    } else {
        lblStatus_->setText(QStringLiteral("Estado: SPL CALIBRADO OFICIAL IEC (0 dBFS = %1 dB SPL)")
                                .arg(cfg_.splOffsetDb, 0, 'f', 1));
        lblStatus_->setStyleSheet(QStringLiteral("color: #00E676; font-weight: 700;"));
    }
}

void SplCalibrationDialog::onLiveTick() {
    const float dbZ = readLiveSlowZDbfs_ ? readLiveSlowZDbfs_() : -140.0f;
    const float dbA = readLiveSlowADbfs_ ? readLiveSlowADbfs_() : -140.0f;
    if (dbZ <= -120.0f) {
        lblLiveDbfs_->setText(QStringLiteral("Silêncio / Captura parada (inicie a captura para calibrar)"));
    } else {
        lblLiveDbfs_->setText(QStringLiteral("Slow Z: %1 dBFS   |   Slow A: %2 dBFS")
                                  .arg(dbZ, 0, 'f', 2)
                                  .arg(dbA, 0, 'f', 2));
    }
}

void SplCalibrationDialog::onCaptureCalibratorTone() {
    if (!readLiveSlowZDbfs_) return;
    const float measuredDbfs = readLiveSlowZDbfs_();
    if (measuredDbfs <= -85.0f) {
        lblStatus_->setText(QStringLiteral("⚠ Sinal muito baixo (%1 dBFS). Inicie a captura com o calibrador ligado!")
                                .arg(measuredDbfs, 0, 'f', 1));
        lblStatus_->setStyleSheet(QStringLiteral("color: #FF8A80; font-weight: 700;"));
        return;
    }
    const float refSpl = static_cast<float>(cbRefTone_->currentData().toDouble());
    const float computedOffset = std::clamp(refSpl - measuredDbfs, 40.0f, 180.0f);
    spOffsetDb_->blockSignals(true);
    spOffsetDb_->setValue(computedOffset);
    spOffsetDb_->blockSignals(false);
    cfg_.splOffsetDb = computedOffset;
    cfg_.splCalibrated = true;
    cfg_.splCalibrationMode = audio::SplCalibrationMode::AcousticCalibrator;
    refreshStatusText();
}

void SplCalibrationDialog::onMatchExternalMeter() {
    const bool useC = (cbExtWeighting_->currentData().toInt() == 1);
    const float measuredDbfs = useC
        ? (readLiveSlowCDbfs_ ? readLiveSlowCDbfs_() : -140.0f)
        : (readLiveSlowADbfs_ ? readLiveSlowADbfs_() : -140.0f);

    if (measuredDbfs <= -95.0f) {
        lblStatus_->setText(QStringLiteral("⚠ Sinal muito baixo (%1 dBFS). Inicie a captura com som ambiente constante!")
                                .arg(measuredDbfs, 0, 'f', 1));
        lblStatus_->setStyleSheet(QStringLiteral("color: #FF8A80; font-weight: 700;"));
        return;
    }
    const float extSpl = static_cast<float>(spExtReadingDb_->value());
    const float computedOffset = std::clamp(extSpl - measuredDbfs, 40.0f, 180.0f);
    spOffsetDb_->blockSignals(true);
    spOffsetDb_->setValue(computedOffset);
    spOffsetDb_->blockSignals(false);
    cfg_.splOffsetDb = computedOffset;
    cfg_.splCalibrated = true;
    cfg_.splCalibrationMode = audio::SplCalibrationMode::ExternalReference;
    refreshStatusText();
}

void SplCalibrationDialog::onRemoveCalibration() {
    cfg_.splCalibrated = false;
    cfg_.splCalibrationMode = audio::SplCalibrationMode::UncalibratedDbfs;
    refreshStatusText();
}

void SplCalibrationDialog::onAccept() {
    cfg_.leqWindowSeconds = cbLeqWindow_->currentData().toInt();
    cfg_.splWarnThresholdDb = static_cast<float>(spWarnDb_->value());
    cfg_.splLimitThresholdDb = std::max(cfg_.splWarnThresholdDb + 0.5f, static_cast<float>(spLimitDb_->value()));
    cfg_.splWarnDbfs = static_cast<float>(spWarnDbfs_->value());
    cfg_.splLimitDbfs = std::max(cfg_.splWarnDbfs + 0.5f, static_cast<float>(spLimitDbfs_->value()));
    accept();
}

} // namespace pa::ui
