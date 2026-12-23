#include "pa_analyzer/ui/OsmLabDialog.hpp"

#include "pa_analyzer/ui/Theme.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace pa::ui {

class OsmPreviewPlot final : public QWidget {
public:
    enum class Mode { FreqCurve, IrLinear, EtcDb, GroupDelayMs };

    explicit OsmPreviewPlot(QWidget* parent = nullptr)
        : QWidget(parent) {
        setMinimumHeight(240);
    }

    void setFreqCurves(const QString& title,
                       const std::vector<float>& refDb,
                       const std::vector<float>& primaryDb,
                       const std::vector<float>& auxDb,
                       double binWidthHz,
                       float minDb = -60.0f,
                       float maxDb = 20.0f,
                       const QString& labelPrimary = QStringLiteral("Resultado"),
                       const QString& labelRef = QStringLiteral("Base")) {
        mode_ = Mode::FreqCurve;
        title_ = title;
        ref_ = refDb;
        primary_ = primaryDb;
        aux_ = auxDb;
        binWidthHz_ = binWidthHz;
        minY_ = minDb;
        maxY_ = maxDb;
        labelPrimary_ = labelPrimary;
        labelRef_ = labelRef;
        update();
    }

    void setTimeSeries(Mode mode,
                       const QString& title,
                       const std::vector<float>& values,
                       double xSpanMs,
                       float minY,
                       float maxY) {
        mode_ = mode;
        title_ = title;
        primary_ = values;
        ref_.clear();
        aux_.clear();
        xSpanMs_ = xSpanMs;
        minY_ = minY;
        maxY_ = maxY;
        update();
    }

    void setGroupDelayCurve(const QString& title,
                            const std::vector<float>& gdMs,
                            double binWidthHz,
                            float minMs = -10.0f,
                            float maxMs = 40.0f) {
        mode_ = Mode::GroupDelayMs;
        title_ = title;
        primary_ = gdMs;
        ref_.clear();
        aux_.clear();
        binWidthHz_ = binWidthHz;
        minY_ = minMs;
        maxY_ = maxMs;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        p.fillRect(rect(), QColor("#090D14"));
        const QRect plot = rect().adjusted(50, 26, -16, -24);
        p.fillRect(plot, QColor("#070A0F"));

        QFont hf = font();
        hf.setPointSizeF(8.3);
        hf.setBold(true);
        p.setFont(hf);
        p.setPen(QColor("#A9BCD6"));
        p.drawText(QRect(plot.left(), 4, plot.width(), 18), Qt::AlignLeft | Qt::AlignVCenter, title_);

        auto valToY = [&](float v) -> double {
            const double norm = (maxY_ - std::clamp(v, minY_, maxY_)) / std::max(0.01f, maxY_ - minY_);
            return plot.top() + norm * plot.height();
        };

        QFont af = font();
        af.setPointSizeF(7.4);
        p.setFont(af);

        // Horizontal grid
        for (int i = 0; i <= 4; ++i) {
            const float v = maxY_ - (maxY_ - minY_) * (static_cast<float>(i) / 4.0f);
            const int y = static_cast<int>(std::round(valToY(v)));
            p.setPen(QColor("#172334"));
            p.drawLine(plot.left(), y, plot.right(), y);
            p.setPen(QColor("#7589A6"));
            p.drawText(QRect(4, y - 8, 42, 16), Qt::AlignRight | Qt::AlignVCenter,
                       QString::number(v, 'f', mode_ == Mode::IrLinear ? 2 : 1));
        }

        if (mode_ == Mode::FreqCurve || mode_ == Mode::GroupDelayMs) {
            const double logMin = std::log10(20.0);
            const double logMax = std::log10(20000.0);
            auto fToX = [&](double f) -> double {
                const double norm = (std::log10(std::clamp(f, 20.0, 20000.0)) - logMin) / (logMax - logMin);
                return plot.left() + norm * plot.width();
            };
            for (double f : {20.0, 31.5, 63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0}) {
                const int x = static_cast<int>(std::round(fToX(f)));
                p.setPen(QColor("#172334"));
                p.drawLine(x, plot.top(), x, plot.bottom());
                p.setPen(QColor("#7589A6"));
                const QString lbl = f >= 1000.0 ? QStringLiteral("%1k").arg(static_cast<int>(f / 1000.0))
                                                : QString::number(f, 'f', f < 35.0 && f > 30.0 ? 1 : 0);
                p.drawText(QRect(x - 18, plot.bottom() + 3, 36, 15), Qt::AlignCenter, lbl);
            }

            p.save();
            p.setClipRect(plot);
            auto drawLogArr = [&](const std::vector<float>& arr, const QColor& col, double w) {
                if (arr.size() < 2 || binWidthHz_ <= 0.0) return;
                QPolygonF poly;
                for (std::size_t k = 1; k < arr.size(); ++k) {
                    const double f = static_cast<double>(k) * binWidthHz_;
                    if (f < 20.0 || f > 20000.0) continue;
                    poly.append(QPointF(fToX(f), valToY(arr[k])));
                }
                if (poly.size() >= 2) {
                    p.setPen(QPen(col, w));
                    p.drawPolyline(poly);
                }
            };

            drawLogArr(ref_, QColor(140, 168, 200, 165), 1.3);
            drawLogArr(aux_, QColor(255, 213, 79, 165), 1.3);
            drawLogArr(primary_, mode_ == Mode::GroupDelayMs ? QColor("#FF80AB") : QColor("#00E676"), 2.1);
            p.restore();
        } else {
            // Linear time axis (IR Linear or ETC dB)
            const double halfMs = xSpanMs_ * 0.5;
            for (int i = 0; i <= 4; ++i) {
                const double frac = static_cast<double>(i) / 4.0;
                const int x = plot.left() + static_cast<int>(std::round(frac * plot.width()));
                const double tMs = -halfMs + frac * xSpanMs_;
                p.setPen(QColor("#172334"));
                p.drawLine(x, plot.top(), x, plot.bottom());
                p.setPen(QColor("#7589A6"));
                p.drawText(QRect(x - 26, plot.bottom() + 3, 52, 15), Qt::AlignCenter,
                           QStringLiteral("%1 ms").arg(tMs, 0, 'f', 1));
            }

            p.save();
            p.setClipRect(plot);
            if (primary_.size() >= 2) {
                QPolygonF poly;
                for (std::size_t i = 0; i < primary_.size(); ++i) {
                    const double x = plot.left() + (static_cast<double>(i) / static_cast<double>(primary_.size() - 1)) * plot.width();
                    poly.append(QPointF(x, valToY(primary_[i])));
                }
                p.setPen(QPen(mode_ == Mode::EtcDb ? QColor("#FFB300") : QColor("#29B6F6"), 1.6));
                p.drawPolyline(poly);
            }
            p.restore();
        }

        p.setPen(QColor("#223247"));
        p.setBrush(Qt::NoBrush);
        p.drawRect(plot);
    }

private:
    Mode mode_{Mode::FreqCurve};
    QString title_;
    QString labelPrimary_;
    QString labelRef_;
    std::vector<float> ref_;
    std::vector<float> primary_;
    std::vector<float> aux_;
    double binWidthHz_{11.71875};
    double xSpanMs_{10.67};
    float minY_{-60.0f};
    float maxY_{20.0f};
};

// ============================================================================
// OsmLabDialog
// ============================================================================

OsmLabDialog::OsmLabDialog(core::TraceManager* traceManager,
                           core::RemoteWebServer* webServer,
                           QWidget* parent)
    : QDialog(parent)
    , traceManager_(traceManager)
    , webServer_(webServer) {
    setWindowTitle(QStringLiteral("Laboratório Acústico Avançado (Estilo Open Sound Meter) — PA Analyzer Pro"));
    resize(920, 620);
    setMinimumSize(780, 520);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(8);

    tabs_ = new QTabWidget(this);
    auto* t1 = new QWidget(tabs_);
    auto* t2 = new QWidget(tabs_);
    auto* t3 = new QWidget(tabs_);
    auto* t4 = new QWidget(tabs_);

    buildMathTab(t1);
    buildEqTab(t2);
    buildTimePhaseTab(t3);
    buildRemoteTab(t4);

    tabs_->addTab(t1, QStringLiteral("1. Soma Virtual (A ± B)"));
    tabs_->addTab(t2, QStringLiteral("2. Modelador EQ / Crossover"));
    tabs_->addTab(t3, QStringLiteral("3. IR (Linear/ETC) & Group Delay"));
    tabs_->addTab(t4, QStringLiteral("4. API Remota Wi-Fi (Tablet/Celular)"));
    root->addWidget(tabs_, 1);

    auto* bot = new QHBoxLayout();
    auto* btnClose = new QPushButton(QStringLiteral("Fechar"), this);
    connect(btnClose, &QPushButton::clicked, this, &QDialog::hide);
    bot->addStretch(1);
    bot->addWidget(btnClose);
    root->addLayout(bot);

    refreshTraceLists();
    updateServerStatus();
}

void OsmLabDialog::buildMathTab(QWidget* tab) {
    auto* lay = new QVBoxLayout(tab);
    auto* ctrl = new QFrame(tab);
    ctrl->setObjectName(QStringLiteral("panelFrame"));
    auto* g = new QGridLayout(ctrl);

    cbTraceA_ = new QComboBox(ctrl);
    cbTraceB_ = new QComboBox(ctrl);
    cbMathOp_ = new QComboBox(ctrl);
    cbMathOp_->addItem(QStringLiteral("Soma Vetorial (A + B)"), 0);
    cbMathOp_->addItem(QStringLiteral("Subtração Vetorial (A − B)"), 1);

    spDelayA_ = new QDoubleSpinBox(ctrl); spDelayA_->setRange(-250.0, 250.0); spDelayA_->setDecimals(2); spDelayA_->setSuffix(QStringLiteral(" ms"));
    spGainA_  = new QDoubleSpinBox(ctrl); spGainA_->setRange(-36.0, 36.0); spGainA_->setDecimals(1); spGainA_->setSuffix(QStringLiteral(" dB"));
    chkInvA_  = new QCheckBox(QStringLiteral("Inverter 180°"), ctrl);

    spDelayB_ = new QDoubleSpinBox(ctrl); spDelayB_->setRange(-250.0, 250.0); spDelayB_->setDecimals(2); spDelayB_->setSuffix(QStringLiteral(" ms"));
    spGainB_  = new QDoubleSpinBox(ctrl); spGainB_->setRange(-36.0, 36.0); spGainB_->setDecimals(1); spGainB_->setSuffix(QStringLiteral(" dB"));
    chkInvB_  = new QCheckBox(QStringLiteral("Inverter 180°"), ctrl);

    auto* btnSave = new QPushButton(QStringLiteral("Salvar Soma como Trace"), ctrl);
    btnSave->setObjectName(QStringLiteral("btnStart"));

    g->addWidget(new QLabel(QStringLiteral("Trace A:"), ctrl), 0, 0);
    g->addWidget(cbTraceA_, 0, 1);
    g->addWidget(spDelayA_, 0, 2);
    g->addWidget(spGainA_, 0, 3);
    g->addWidget(chkInvA_, 0, 4);

    g->addWidget(new QLabel(QStringLiteral("Trace B:"), ctrl), 1, 0);
    g->addWidget(cbTraceB_, 1, 1);
    g->addWidget(spDelayB_, 1, 2);
    g->addWidget(spGainB_, 1, 3);
    g->addWidget(chkInvB_, 1, 4);

    g->addWidget(cbMathOp_, 2, 0, 1, 2);
    g->addWidget(btnSave, 2, 3, 1, 2);
    lay->addWidget(ctrl);

    mathPlot_ = new OsmPreviewPlot(tab);
    lay->addWidget(mathPlot_, 1);

    auto bind = [&](auto* w, const auto& sig) { connect(w, sig, this, &OsmLabDialog::recomputeMathPreview); };
    bind(cbTraceA_, qOverload<int>(&QComboBox::currentIndexChanged));
    bind(cbTraceB_, qOverload<int>(&QComboBox::currentIndexChanged));
    bind(cbMathOp_, qOverload<int>(&QComboBox::currentIndexChanged));
    bind(spDelayA_, qOverload<double>(&QDoubleSpinBox::valueChanged));
    bind(spGainA_, qOverload<double>(&QDoubleSpinBox::valueChanged));
    bind(spDelayB_, qOverload<double>(&QDoubleSpinBox::valueChanged));
    bind(spGainB_, qOverload<double>(&QDoubleSpinBox::valueChanged));
    connect(chkInvA_, &QCheckBox::toggled, this, &OsmLabDialog::recomputeMathPreview);
    connect(chkInvB_, &QCheckBox::toggled, this, &OsmLabDialog::recomputeMathPreview);
    connect(btnSave, &QPushButton::clicked, this, &OsmLabDialog::onSaveMathTrace);
}

void OsmLabDialog::buildEqTab(QWidget* tab) {
    auto* lay = new QVBoxLayout(tab);
    auto* ctrl = new QFrame(tab);
    ctrl->setObjectName(QStringLiteral("panelFrame"));
    auto* g = new QGridLayout(ctrl);

    cbEqTrace_ = new QComboBox(ctrl);
    auto* btnSaveEq = new QPushButton(QStringLiteral("Aplicar & Salvar Trace EQ"), ctrl);
    btnSaveEq->setObjectName(QStringLiteral("btnStart"));
    g->addWidget(new QLabel(QStringLiteral("Trace Base:"), ctrl), 0, 0);
    g->addWidget(cbEqTrace_, 0, 1, 1, 2);
    g->addWidget(btnSaveEq, 0, 3, 1, 2);

    const std::array<float, 3> defFreq{80.0f, 1000.0f, 12000.0f};
    for (int i = 0; i < 3; ++i) {
        auto& st = eqStages_[static_cast<std::size_t>(i)];
        st.type = new QComboBox(ctrl);
        st.type->addItem(QStringLiteral("Desligado"), static_cast<int>(dsp::VirtualFilterType::Off));
        st.type->addItem(QStringLiteral("Peaking EQ"), static_cast<int>(dsp::VirtualFilterType::Peaking));
        st.type->addItem(QStringLiteral("HPF 12 dB/oct"), static_cast<int>(dsp::VirtualFilterType::HighPass12));
        st.type->addItem(QStringLiteral("HPF 24 dB/oct LR"), static_cast<int>(dsp::VirtualFilterType::HighPass24LR));
        st.type->addItem(QStringLiteral("LPF 12 dB/oct"), static_cast<int>(dsp::VirtualFilterType::LowPass12));
        st.type->addItem(QStringLiteral("LPF 24 dB/oct LR"), static_cast<int>(dsp::VirtualFilterType::LowPass24LR));
        st.type->addItem(QStringLiteral("Low Shelf"), static_cast<int>(dsp::VirtualFilterType::LowShelf));
        st.type->addItem(QStringLiteral("High Shelf"), static_cast<int>(dsp::VirtualFilterType::HighShelf));

        st.freq = new QDoubleSpinBox(ctrl);
        st.freq->setRange(20.0, 20000.0);
        st.freq->setDecimals(0);
        st.freq->setValue(defFreq[static_cast<std::size_t>(i)]);
        st.freq->setSuffix(QStringLiteral(" Hz"));

        st.gain = new QDoubleSpinBox(ctrl);
        st.gain->setRange(-24.0, 24.0);
        st.gain->setDecimals(1);
        st.gain->setSuffix(QStringLiteral(" dB"));

        st.q = new QDoubleSpinBox(ctrl);
        st.q->setRange(0.3, 12.0);
        st.q->setDecimals(2);
        st.q->setSingleStep(0.1);
        st.q->setValue(1.40);
        st.q->setPrefix(QStringLiteral("Q "));

        g->addWidget(new QLabel(QStringLiteral("Filtro %1:").arg(i + 1), ctrl), i + 1, 0);
        g->addWidget(st.type, i + 1, 1);
        g->addWidget(st.freq, i + 1, 2);
        g->addWidget(st.gain, i + 1, 3);
        g->addWidget(st.q, i + 1, 4);

        connect(st.type, qOverload<int>(&QComboBox::currentIndexChanged), this, &OsmLabDialog::recomputeEqPreview);
        connect(st.freq, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &OsmLabDialog::recomputeEqPreview);
        connect(st.gain, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &OsmLabDialog::recomputeEqPreview);
        connect(st.q, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &OsmLabDialog::recomputeEqPreview);
    }

    connect(cbEqTrace_, qOverload<int>(&QComboBox::currentIndexChanged), this, &OsmLabDialog::recomputeEqPreview);
    connect(btnSaveEq, &QPushButton::clicked, this, &OsmLabDialog::onSaveEqTrace);

    lay->addWidget(ctrl);
    eqPlot_ = new OsmPreviewPlot(tab);
    lay->addWidget(eqPlot_, 1);
}

void OsmLabDialog::buildTimePhaseTab(QWidget* tab) {
    auto* lay = new QVBoxLayout(tab);
    auto* row = new QHBoxLayout();
    row->addWidget(new QLabel(QStringLiteral("Visualização Avançada:"), tab));

    cbTimeViewMode_ = new QComboBox(tab);
    cbTimeViewMode_->addItem(QStringLiteral("Energy Time Curve — ETC (dB) [Reflexões / Eco]"), 0);
    cbTimeViewMode_->addItem(QStringLiteral("Impulse Response — Linear (-1 a +1)"), 1);
    cbTimeViewMode_->addItem(QStringLiteral("Group Delay (ms) — Derivada da Fase"), 2);
    row->addWidget(cbTimeViewMode_, 1);

    auto* btnWav = new QPushButton(QStringLiteral("Exportar IR (.WAV)"), tab);
    btnWav->setObjectName(QStringLiteral("btnStart"));
    row->addWidget(btnWav);
    lay->addLayout(row);

    timePlot_ = new OsmPreviewPlot(tab);
    lay->addWidget(timePlot_, 1);

    connect(cbTimeViewMode_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this]() {
        if (hasTfFrame_) updateLiveTransferFrame(lastTfFrame_);
    });
    connect(btnWav, &QPushButton::clicked, this, &OsmLabDialog::onExportIrWav);
}

void OsmLabDialog::buildRemoteTab(QWidget* tab) {
    auto* lay = new QVBoxLayout(tab);
    auto* card = new QFrame(tab);
    card->setObjectName(QStringLiteral("panelFrame"));
    auto* cl = new QVBoxLayout(card);
    cl->setSpacing(10);

    cl->addWidget(new QLabel(
        QStringLiteral("<b>API Remota Wi-Fi — Monitoramento Ao Vivo em Tablet / Celular (iPad, Android, Notebook)</b>"),
        card));
    auto* info = new QLabel(
        QStringLiteral("Inicie o servidor abaixo e abra o endereço mostrado no navegador do seu tablet ou celular "
                       "conectado à mesma rede Wi-Fi para ver o <b>Decibelímetro/Alarme</b> e o <b>RTA</b> em tempo real "
                       "e acionar comandos remotos (<i>Capturar Trace</i>, <i>Zerar Peak</i>, <i>Zerar Leq</i>)."),
        card);
    info->setWordWrap(true);
    info->setStyleSheet(QStringLiteral("color:#A9BCD6;"));
    cl->addWidget(info);

    auto* ctrlRow = new QHBoxLayout();
    ctrlRow->addWidget(new QLabel(QStringLiteral("Porta HTTP:"), card));
    spServerPort_ = new QSpinBox(card);
    spServerPort_->setRange(1024, 65535);
    spServerPort_->setValue(8088);
    btnToggleServer_ = new QPushButton(QStringLiteral("Iniciar Servidor Remoto"), card);
    btnToggleServer_->setObjectName(QStringLiteral("btnStart"));
    ctrlRow->addWidget(spServerPort_);
    ctrlRow->addWidget(btnToggleServer_);
    ctrlRow->addStretch(1);
    cl->addLayout(ctrlRow);

    lblServerStatus_ = new QLabel(card);
    lblServerUrls_ = new QLabel(card);
    lblServerUrls_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lblServerUrls_->setStyleSheet(QStringLiteral("color:#4DD0E1; font-size:11.5pt; font-weight:bold;"));
    lblServerRequests_ = new QLabel(card);
    cl->addWidget(lblServerStatus_);
    cl->addWidget(lblServerUrls_);
    cl->addWidget(lblServerRequests_);

    lay->addWidget(card);
    lay->addStretch(1);

    connect(btnToggleServer_, &QPushButton::clicked, this, &OsmLabDialog::onToggleWebServer);
}

void OsmLabDialog::refreshTraceLists() {
    auto refill = [&](QComboBox* cb, int preferredIdx) {
        if (!cb) return;
        cb->blockSignals(true);
        cb->clear();
        if (traceManager_) {
            for (const auto& t : traceManager_->traces()) {
                const QString tag = t.isTransferFunction ? QStringLiteral("[TF] ") : QStringLiteral("[RTA] ");
                cb->addItem(tag + QString::fromStdString(t.name));
            }
        }
        if (cb->count() > 0) {
            cb->setCurrentIndex(std::clamp(preferredIdx, 0, cb->count() - 1));
        }
        cb->blockSignals(false);
    };
    refill(cbTraceA_, 0);
    refill(cbTraceB_, 1);
    refill(cbEqTrace_, 0);
    recomputeMathPreview();
    recomputeEqPreview();
}

dsp::TraceSpectrumData OsmLabDialog::extractTraceData(int comboIndex) const {
    dsp::TraceSpectrumData out;
    if (!traceManager_ || comboIndex < 0 || static_cast<std::size_t>(comboIndex) >= traceManager_->traces().size()) {
        return out;
    }
    const auto& tr = traceManager_->traces()[static_cast<std::size_t>(comboIndex)];
    out.binWidthHz = tr.binWidthHz;
    out.magnitudeDb = tr.magnitudeDb;
    out.phaseDeg = tr.phaseDeg;
    out.coherence = tr.coherence;
    return out;
}

void OsmLabDialog::recomputeMathPreview() {
    if (!mathPlot_) return;
    const auto a = extractTraceData(cbTraceA_->currentIndex());
    const auto b = extractTraceData(cbTraceB_->currentIndex());
    if (a.magnitudeDb.size() < 2 || b.magnitudeDb.size() < 2) {
        mathPlot_->setFreqCurves(
            QStringLiteral("Capture pelo menos 2 Traces [Espaço] no gráfico principal para somar/subtrair virtualmente"),
            {}, {}, {}, 11.71875);
        return;
    }

    dsp::VirtualTraceTransform txA{static_cast<float>(spDelayA_->value()), static_cast<float>(spGainA_->value()), chkInvA_->isChecked(), {}};
    dsp::VirtualTraceTransform txB{static_cast<float>(spDelayB_->value()), static_cast<float>(spGainB_->value()), chkInvB_->isChecked(), {}};
    const bool sub = (cbMathOp_->currentData().toInt() == 1);
    lastMathResult_ = dsp::computeVectorSumOrDiff(a, txA, b, txB, sub, 48000.0);

    mathPlot_->setFreqCurves(
        sub ? QStringLiteral("Subtração Vetorial Prevista (A − B) — Cinza: A | Amarelo: B | Verde: Resultado")
            : QStringLiteral("Soma Vetorial Prevista (A + B) — Cinza: A | Amarelo: B | Verde: Soma"),
        a.magnitudeDb, lastMathResult_.magnitudeDb, b.magnitudeDb, a.binWidthHz, -50.0f, 20.0f);
}

void OsmLabDialog::onSaveMathTrace() {
    if (!traceManager_ || lastMathResult_.magnitudeDb.size() < 2) return;
    core::MeasurementTrace tr;
    tr.name = (cbMathOp_->currentData().toInt() == 1) ? "Virtual A-B" : "Virtual A+B";
    tr.color = QColor("#00E5FF");
    tr.visible = true;
    tr.isTransferFunction = true;
    tr.binWidthHz = lastMathResult_.binWidthHz;
    tr.numBins = lastMathResult_.magnitudeDb.size();
    tr.magnitudeDb = lastMathResult_.magnitudeDb;
    tr.phaseDeg = lastMathResult_.phaseDeg;
    tr.coherence = lastMathResult_.coherence;
    traceManager_->addCustomTrace(std::move(tr));
    emit tracesUpdated();
    refreshTraceLists();
}

void OsmLabDialog::recomputeEqPreview() {
    if (!eqPlot_) return;
    const auto base = extractTraceData(cbEqTrace_->currentIndex());
    if (base.magnitudeDb.size() < 2) {
        eqPlot_->setFreqCurves(
            QStringLiteral("Capture um Trace [Espaço] para modelar filtros EQ / Crossover virtuais"),
            {}, {}, {}, 11.71875);
        return;
    }

    dsp::VirtualTraceTransform tx;
    for (const auto& st : eqStages_) {
        dsp::VirtualFilterSpec spec;
        spec.type = static_cast<dsp::VirtualFilterType>(st.type->currentData().toInt());
        spec.freqHz = static_cast<float>(st.freq->value());
        spec.gainDb = static_cast<float>(st.gain->value());
        spec.q = static_cast<float>(st.q->value());
        tx.eqChain.push_back(spec);
    }

    lastEqResult_ = dsp::applyVirtualTransform(base, tx, 48000.0);
    eqPlot_->setFreqCurves(
        QStringLiteral("Modelador EQ / Crossover — Cinza: Original | Verde: Com Filtros Virtuais"),
        base.magnitudeDb, lastEqResult_.magnitudeDb, {}, base.binWidthHz, -50.0f, 20.0f);
}

void OsmLabDialog::onSaveEqTrace() {
    if (!traceManager_ || lastEqResult_.magnitudeDb.size() < 2) return;
    core::MeasurementTrace tr;
    tr.name = "EQ Virtual";
    tr.color = QColor("#B388FF");
    tr.visible = true;
    tr.isTransferFunction = true;
    tr.binWidthHz = lastEqResult_.binWidthHz;
    tr.numBins = lastEqResult_.magnitudeDb.size();
    tr.magnitudeDb = lastEqResult_.magnitudeDb;
    tr.phaseDeg = lastEqResult_.phaseDeg;
    tr.coherence = lastEqResult_.coherence;
    traceManager_->addCustomTrace(std::move(tr));
    emit tracesUpdated();
    refreshTraceLists();
}

void OsmLabDialog::updateLiveTransferFrame(const dsp::TransferFunctionFrame& tfFrame) {
    lastTfFrame_ = tfFrame;
    hasTfFrame_ = (tfFrame.numBins >= 4);
    if (!isVisible() || !timePlot_) return;

    const int mode = cbTimeViewMode_->currentData().toInt();
    const double spanMs = (static_cast<double>(dsp::kLiveIrPreviewSize) / std::max(8000.0, tfFrame.sampleRate)) * 1000.0;

    if (mode == 0) {
        const auto etc = dsp::computeEtcDb(tfFrame.liveIr.data(), tfFrame.liveIr.size(), -70.0f);
        timePlot_->setTimeSeries(OsmPreviewPlot::Mode::EtcDb,
                                 QStringLiteral("Energy Time Curve (ETC dB) — Reflexões e Eco da Sala"),
                                 etc, spanMs, -70.0f, 2.0f);
    } else if (mode == 1) {
        std::vector<float> lin(tfFrame.liveIr.begin(), tfFrame.liveIr.end());
        timePlot_->setTimeSeries(OsmPreviewPlot::Mode::IrLinear,
                                 QStringLiteral("Impulse Response Linear (IR) — Polaridade & Chegada Direta"),
                                 lin, spanMs, -1.05f, 1.05f);
    } else {
        const auto gd = dsp::computeGroupDelayMs(tfFrame.phaseDeg.data(), tfFrame.numBins, tfFrame.binWidthHz, 3);
        timePlot_->setGroupDelayCurve(QStringLiteral("Group Delay (ms) — Derivada da Fase"),
                                      gd, tfFrame.binWidthHz, -10.0f, 40.0f);
    }
}

void OsmLabDialog::onExportIrWav() {
    if (!hasTfFrame_) {
        QMessageBox::information(this, QStringLiteral("Exportar IR (.WAV)"),
                                 QStringLiteral("Ative o modo Transfer Function H1 (Dual-CH) com sinal para capturar a Impulse Response primeiro."));
        return;
    }
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Exportar Impulse Response (.wav)"),
                                                      QStringLiteral("impulse_response.wav"),
                                                      QStringLiteral("Áudio WAV (*.wav)"));
    if (path.isEmpty()) return;
    if (!dsp::exportIrWav(path.toStdString(), lastTfFrame_.liveIr.data(),
                          lastTfFrame_.liveIr.size(), static_cast<std::uint32_t>(lastTfFrame_.sampleRate))) {
        QMessageBox::warning(this, QStringLiteral("Erro ao Exportar"), QStringLiteral("Falha ao gravar arquivo .WAV."));
    }
}

void OsmLabDialog::onToggleWebServer() {
    if (!webServer_) return;
    if (webServer_->isRunning()) {
        webServer_->stopServer();
    } else {
        const auto port = static_cast<std::uint16_t>(spServerPort_->value());
        if (!webServer_->startServer(port)) {
            QMessageBox::warning(this, QStringLiteral("Servidor Remoto"),
                                 QStringLiteral("Não foi possível abrir a porta %1. Tente outra porta (ex.: 8090).").arg(port));
        }
    }
    updateServerStatus();
}

void OsmLabDialog::updateServerStatus() {
    if (!webServer_ || !lblServerStatus_) return;
    if (webServer_->isRunning()) {
        btnToggleServer_->setText(QStringLiteral("Parar Servidor Remoto"));
        btnToggleServer_->setObjectName(QStringLiteral("btnStop"));
        lblServerStatus_->setText(QStringLiteral("<span style='color:#00E676; font-weight:bold;'>● SERVIDOR ATIVO</span> — Abra no navegador do seu tablet/celular:"));
        lblServerUrls_->setText(webServer_->localUrls().join(QStringLiteral("   |   ")));
        lblServerRequests_->setText(QStringLiteral("Requisições atendidas: %1").arg(webServer_->servedRequests()));
    } else {
        btnToggleServer_->setText(QStringLiteral("Iniciar Servidor Remoto"));
        btnToggleServer_->setObjectName(QStringLiteral("btnStart"));
        lblServerStatus_->setText(QStringLiteral("<span style='color:#9FB0C7;'>● Servidor parado</span>"));
        lblServerUrls_->setText(QStringLiteral("—"));
        lblServerRequests_->setText(QStringLiteral(""));
    }
}

} // namespace pa::ui
