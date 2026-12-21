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
    layout->addStretch(1);

    btnResetLeq_ = new QPushButton(QStringLiteral("Zerar Leq"), this);
    btnResetLeq_->setMaximumWidth(86);
    btnResetLeq_->setToolTip(QStringLiteral("Reinicia o integrador de média energética Leq e picos SPL"));

    btnCalibrate_ = new QPushButton(QStringLiteral("Calibrar SPL"), this);
    btnCalibrate_->setMaximumWidth(112);
    btnCalibrate_->setToolTip(QStringLiteral("Calibrar microfone com calibrador acústico (94 / 114 dB SPL @ 1 kHz) e configurar semáforo"));

    layout->addWidget(btnResetLeq_);
    layout->addWidget(btnCalibrate_);

    connect(btnCalibrate_, &QPushButton::clicked, this, &SplHudWidget::calibrateClicked);
    connect(btnResetLeq_, &QPushButton::clicked, this, &SplHudWidget::resetLeqClicked);
}

void SplHudWidget::setThresholds(float warnDb, float limitDb) noexcept {
    warnDb_ = warnDb;
    limitDb_ = std::max(warnDb + 1.0f, limitDb);
    update();
}

void SplHudWidget::updateSnapshot(const dsp::SplSnapshot& snap) {
    snap_ = snap;
    update();
}

void SplHudWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRect box = rect().adjusted(0, 1, 0, -1);
    p.setBrush(theme::kBgPanel);
    p.setPen(theme::kBorder);
    p.drawRoundedRect(box, 7, 7);

    // Determine traffic-light color based on primary LAeq (when calibrated) or Fast Z/A (uncalibrated dBFS)
    const float evalVal = snap_.calibrated ? snap_.leqA : snap_.fastA;
    const float effWarn = snap_.calibrated ? warnDb_ : -12.0f;
    const float effLim  = snap_.calibrated ? limitDb_ : -3.0f;

    QColor trafficBg("#0F291E");
    QColor trafficBorder("#00C853");
    QColor trafficText("#69F0AE");
    if (evalVal >= effLim && evalVal > -130.0f) {
        trafficBg = QColor("#3E0D18");
        trafficBorder = QColor("#FF1744");
        trafficText = QColor("#FF8A80");
    } else if (evalVal >= effWarn && evalVal > -130.0f) {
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
    QRect calPill(10, 8, 146, height() - 16);
    p.setBrush(snap_.calibrated ? QColor("#0E291B") : QColor("#29200C"));
    p.setPen(QPen(snap_.calibrated ? QColor("#00E676") : QColor("#FFB300"), 1.0));
    p.drawRoundedRect(calPill, 5, 5);
    QFont fSmall = font();
    fSmall.setPointSizeF(8.0);
    fSmall.setBold(true);
    p.setFont(fSmall);
    p.setPen(snap_.calibrated ? QColor("#69F0AE") : QColor("#FFD54F"));
    p.drawText(calPill, Qt::AlignCenter,
               snap_.calibrated ? QStringLiteral("● SPL CALIBRADO") : QStringLiteral("● MODO dBFS (NÃO CAL)"));

    // 2. Main Traffic-Light LAeq block
    int x = calPill.right() + 10;
    QRect leqRect(x, 6, 188, height() - 12);
    p.setBrush(trafficBg);
    p.setPen(QPen(trafficBorder, 1.5));
    p.drawRoundedRect(leqRect, 6, 6);

    QFont fBig = font();
    fBig.setPointSizeF(12.5);
    fBig.setBold(true);
    p.setFont(fBig);
    p.setPen(trafficText);
    p.drawText(leqRect.adjusted(10, 0, -8, 0), Qt::AlignVCenter | Qt::AlignLeft,
               QStringLiteral("LAeq(%1): %2").arg(leqSpan, fmtVal(snap_.leqA)));

    // 3. Secondary metric cards: LAF / LAS, LCF / LCS, LCeq, Peak Z/C
    x = leqRect.right() + 12;
    const int availRight = width() - 225;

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
        {QStringLiteral("LCeq(%1)").arg(leqSpan),
         QStringLiteral("%1 %2").arg(fmtVal(snap_.leqC), unit),
         QColor("#CE93D8")},
        {QStringLiteral("Peak C / Z"),
         QStringLiteral("%1 / %2 %3").arg(fmtVal(snap_.peakC), fmtVal(snap_.peakZ), unit),
         QColor("#FFAB91")}
    }};

    QFont fTitle = font();
    fTitle.setPointSizeF(7.5);
    fTitle.setBold(true);
    QFont fVal = font();
    fVal.setPointSizeF(9.5);
    fVal.setBold(true);

    for (const auto& m : metrics) {
        if (x + 148 > availRight) break;
        QRect card(x, 6, 152, height() - 12);
        p.setBrush(QColor("#0F141D"));
        p.setPen(theme::kBorder);
        p.drawRoundedRect(card, 5, 5);

        p.setFont(fTitle);
        p.setPen(theme::kTextSecondary);
        p.drawText(card.adjusted(8, 3, -6, 0), Qt::AlignTop | Qt::AlignLeft, m.label);

        p.setFont(fVal);
        p.setPen(m.color);
        p.drawText(card.adjusted(8, 0, -6, -4), Qt::AlignBottom | Qt::AlignLeft, m.value);

        x += 160;
    }
}

// ============================================================================
// SplCalibrationDialog
// ============================================================================

SplCalibrationDialog::SplCalibrationDialog(const core::AppConfiguration& current,
                                           std::function<float()> readLiveSlowZDbfs,
                                           QWidget* parent)
    : QDialog(parent)
    , cfg_(current)
    , readLiveSlowZDbfs_(std::move(readLiveSlowZDbfs)) {
    setWindowTitle(QStringLiteral("Calibração SPL & Monitoramento Leq — PA Analyzer"));
    setMinimumWidth(480);

    auto* root = new QVBoxLayout(this);

    auto* calGroup = new QGroupBox(QStringLiteral("1. Calibração Acústica do Microfone (IEC 61672)"), this);
    auto* calForm = new QFormLayout(calGroup);

    auto* info = new QLabel(
        QStringLiteral("Encaixe um calibrador acústico no microfone de medição (com a captura ativa), "
                       "selecione o nível de referência do calibrador e clique em \"Capturar Tom de Calibração\".\n"
                       "Sem calibrador físico, mantenha a calibração desativada para operar honestamente em dBFS."),
        calGroup);
    info->setWordWrap(true);
    info->setStyleSheet(QStringLiteral("color: #B6C2D9; font-size: 8.5pt;"));
    calForm->addRow(info);

    cbRefTone_ = new QComboBox(calGroup);
    cbRefTone_->addItem(QStringLiteral("94.0 dB SPL @ 1 kHz (1 Pa)"), 94.0);
    cbRefTone_->addItem(QStringLiteral("114.0 dB SPL @ 1 kHz (10 Pa)"), 114.0);
    cbRefTone_->addItem(QStringLiteral("104.0 dB SPL @ 1 kHz"), 104.0);
    calForm->addRow(QStringLiteral("Calibrador de Referência:"), cbRefTone_);

    lblLiveDbfs_ = new QLabel(QStringLiteral("Nível atual (Slow Z): — dBFS"), calGroup);
    lblLiveDbfs_->setObjectName(QStringLiteral("readoutLabel"));
    calForm->addRow(QStringLiteral("Entrada Atual:"), lblLiveDbfs_);

    auto* btnRow = new QHBoxLayout();
    auto* btnCapture = new QPushButton(QStringLiteral("Capturar Tom de Calibração"), calGroup);
    btnCapture->setObjectName(QStringLiteral("btnStart"));
    auto* btnRemove = new QPushButton(QStringLiteral("Remover Calibração (usar dBFS)"), calGroup);
    btnRemove->setObjectName(QStringLiteral("btnStop"));
    btnRow->addWidget(btnCapture);
    btnRow->addWidget(btnRemove);
    calForm->addRow(btnRow);

    spOffsetDb_ = new QDoubleSpinBox(calGroup);
    spOffsetDb_->setRange(40.0, 180.0);
    spOffsetDb_->setDecimals(1);
    spOffsetDb_->setSuffix(QStringLiteral(" dB (0 dBFS = X dB SPL)"));
    spOffsetDb_->setValue(cfg_.splOffsetDb);
    calForm->addRow(QStringLiteral("Offset Calculado / Manual:"), spOffsetDb_);

    lblStatus_ = new QLabel(calGroup);
    lblStatus_->setStyleSheet(QStringLiteral("font-weight: 700;"));
    lblStatus_->setText(cfg_.splCalibrated
        ? QStringLiteral("Estado: CALIBRADO (0 dBFS = %1 dB SPL)").arg(cfg_.splOffsetDb, 0, 'f', 1)
        : QStringLiteral("Estado: NÃO CALIBRADO (exibindo apenas dBFS)"));
    calForm->addRow(lblStatus_);

    root->addWidget(calGroup);

    // 2. Show Monitoring & Traffic Light
    auto* leqGroup = new QGroupBox(QStringLiteral("2. Janela Leq e Semáforo de Show (LAeq)"), this);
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
    spWarnDb_->setRange(60.0, 130.0);
    spWarnDb_->setDecimals(1);
    spWarnDb_->setSuffix(QStringLiteral(" dBA SPL"));
    spWarnDb_->setValue(cfg_.splWarnThresholdDb);
    leqForm->addRow(QStringLiteral("Alerta Amarelo (Atenção):"), spWarnDb_);

    spLimitDb_ = new QDoubleSpinBox(leqGroup);
    spLimitDb_->setRange(65.0, 140.0);
    spLimitDb_->setDecimals(1);
    spLimitDb_->setSuffix(QStringLiteral(" dBA SPL"));
    spLimitDb_->setValue(cfg_.splLimitThresholdDb);
    leqForm->addRow(QStringLiteral("Alerta Vermelho (Limite):"), spLimitDb_);

    root->addWidget(leqGroup);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Salvar"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Cancelar"));
    root->addWidget(buttons);

    connect(btnCapture, &QPushButton::clicked, this, &SplCalibrationDialog::onCaptureCalibratorTone);
    connect(btnRemove, &QPushButton::clicked, this, &SplCalibrationDialog::onRemoveCalibration);
    connect(spOffsetDb_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double val) {
        cfg_.splOffsetDb = static_cast<float>(val);
        cfg_.splCalibrated = true;
        lblStatus_->setText(QStringLiteral("Estado: CALIBRADO (0 dBFS = %1 dB SPL)").arg(cfg_.splOffsetDb, 0, 'f', 1));
    });
    connect(buttons, &QDialogButtonBox::accepted, this, &SplCalibrationDialog::onAccept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    liveTimer_ = new QTimer(this);
    connect(liveTimer_, &QTimer::timeout, this, &SplCalibrationDialog::onLiveTick);
    liveTimer_->start(100);
    onLiveTick();
}

void SplCalibrationDialog::onLiveTick() {
    if (!readLiveSlowZDbfs_) return;
    const float db = readLiveSlowZDbfs_();
    if (db <= -120.0f) {
        lblLiveDbfs_->setText(QStringLiteral("Nível atual (Slow Z): Silêncio / Captura parada"));
    } else {
        lblLiveDbfs_->setText(QStringLiteral("Nível atual (Slow Z): %1 dBFS").arg(db, 0, 'f', 2));
    }
}

void SplCalibrationDialog::onCaptureCalibratorTone() {
    if (!readLiveSlowZDbfs_) return;
    const float measuredDbfs = readLiveSlowZDbfs_();
    if (measuredDbfs <= -85.0f) {
        lblStatus_->setText(QStringLiteral("⚠ Sinal muito baixo (%1 dBFS). Inicie a captura com o calibrador ligado!").arg(measuredDbfs, 0, 'f', 1));
        return;
    }
    const float refSpl = static_cast<float>(cbRefTone_->currentData().toDouble());
    const float computedOffset = std::clamp(refSpl - measuredDbfs, 40.0f, 180.0f);
    spOffsetDb_->setValue(computedOffset);
    cfg_.splOffsetDb = computedOffset;
    cfg_.splCalibrated = true;
    lblStatus_->setText(QStringLiteral("✔ Calibrado com sucesso! (%1 dB SPL @ %2 dBFS -> Offset +%3 dB)")
                            .arg(refSpl, 0, 'f', 1)
                            .arg(measuredDbfs, 0, 'f', 2)
                            .arg(computedOffset, 0, 'f', 1));
}

void SplCalibrationDialog::onRemoveCalibration() {
    cfg_.splCalibrated = false;
    lblStatus_->setText(QStringLiteral("Estado: NÃO CALIBRADO (exibindo apenas dBFS)"));
}

void SplCalibrationDialog::onAccept() {
    cfg_.leqWindowSeconds = cbLeqWindow_->currentData().toInt();
    cfg_.splWarnThresholdDb = static_cast<float>(spWarnDb_->value());
    cfg_.splLimitThresholdDb = std::max(cfg_.splWarnThresholdDb + 1.0f, static_cast<float>(spLimitDb_->value()));
    accept();
}

} // namespace pa::ui
