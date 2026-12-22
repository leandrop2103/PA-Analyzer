#include "pa_analyzer/ui/PaAlignmentAssistantDialog.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace pa::ui {

namespace {

QString formatIsoGeqBand(float hz) {
    if (hz >= 1000.0f) {
        const float khz = hz / 1000.0f;
        if (std::abs(khz - std::round(khz)) < 0.04f) {
            return QStringLiteral("%1 kHz").arg(static_cast<int>(std::round(khz)));
        }
        return QStringLiteral("%1 kHz").arg(khz, 0, 'f', 2);
    }
    if (std::abs(hz - std::round(hz)) < 0.08f) {
        return QStringLiteral("%1 Hz").arg(static_cast<int>(std::round(hz)));
    }
    return QStringLiteral("%1 Hz").arg(hz, 0, 'f', 1);
}

QFrame* makeCard(QWidget* parent) {
    auto* f = new QFrame(parent);
    f->setObjectName(QStringLiteral("panelFrame"));
    return f;
}

} // namespace

PaAlignmentAssistantDialog::PaAlignmentAssistantDialog(core::TraceManager* traceManager, QWidget* parent)
    : QDialog(parent)
    , traceManager_(traceManager) {
    setWindowTitle(QStringLiteral("Assistente de Alinhamento de P.A. — Método Aguinaldo Ramos"));
    resize(860, 610);
    setMinimumSize(760, 520);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 10, 12, 10);
    root->setSpacing(8);

    auto* header = new QLabel(
        QStringLiteral("<b>Guia Prático de Alinhamento de Sistemas de P.A.</b> — "
                       "<span style='color:#9FB0C7;'>Siga a ordem física e acústica correta: "
                       "Posicionamento → Cobertura/Delays → Fase & Crossover → Estrutura de Ganho → Equalização Fina.</span>"),
        this);
    header->setWordWrap(true);
    header->setTextFormat(Qt::RichText);
    root->addWidget(header);

    tabs_ = new QTabWidget(this);

    auto* tab1 = new QWidget(tabs_);
    auto* tab2 = new QWidget(tabs_);
    auto* tab3 = new QWidget(tabs_);
    auto* tab4 = new QWidget(tabs_);
    auto* tab5 = new QWidget(tabs_);

    buildChecklistTab(tab1);
    buildCalculatorsTab(tab2);
    buildSubCrossoverTab(tab3);
    buildCoverageTab(tab4);
    buildFeedbackTab(tab5);

    tabs_->addTab(tab1, QStringLiteral("1. Checklist (5 Etapas)"));
    tabs_->addTab(tab2, QStringLiteral("2. Calculadoras (Delay & Cardioide)"));
    tabs_->addTab(tab3, QStringLiteral("3. Sub + Top & Parede"));
    tabs_->addTab(tab4, QStringLiteral("4. Cobertura (Frente/Centro/Fundo)"));
    tabs_->addTab(tab5, QStringLiteral("5. Caça-Microfonia (GEQ)"));

    connect(tabs_, &QTabWidget::currentChanged, this, &PaAlignmentAssistantDialog::onTabChanged);
    root->addWidget(tabs_, 1);

    auto* footerRow = new QHBoxLayout();
    auto* lblPhilosophy = new QLabel(
        QStringLiteral("Regra de ouro: nunca tente corrigir cancelamento de fase ou mau posicionamento físico usando o equalizador."),
        this);
    lblPhilosophy->setStyleSheet(QStringLiteral("color: #8EA2BF; font-size: 8.5pt; font-style: italic;"));
    auto* btnClose = new QPushButton(QStringLiteral("Fechar Painel"), this);
    connect(btnClose, &QPushButton::clicked, this, &QDialog::hide);
    footerRow->addWidget(lblPhilosophy, 1);
    footerRow->addWidget(btnClose);
    root->addLayout(footerRow);

    refreshChecklistBanner();
    recalculateDelayAndCardioid();
    refreshPolarityVerdict();
    refreshCoverageReport();
}

void PaAlignmentAssistantDialog::buildChecklistTab(QWidget* tab) {
    auto* lay = new QVBoxLayout(tab);
    lay->setSpacing(8);

    lblChecklistStatus_ = new QLabel(tab);
    lblChecklistStatus_->setWordWrap(true);
    lblChecklistStatus_->setTextFormat(Qt::RichText);
    lay->addWidget(lblChecklistStatus_);

    lblEqOrderWarning_ = new QLabel(
        QStringLiteral("⚠ <b>ATENÇÃO — ORDEM DO ALINHAMENTO VIOLADA:</b> As etapas 1 a 4 (Posicionamento, Cobertura, "
                       "Fase/Crossover e Estrutura de Ganho com EQ Flat) ainda não foram concluídas! Equalizar antes de "
                       "corrigir posição e fase consome headroom dos amplificadores e não resolve buracos acústicos."),
        tab);
    lblEqOrderWarning_->setWordWrap(true);
    lblEqOrderWarning_->setTextFormat(Qt::RichText);
    lblEqOrderWarning_->setStyleSheet(QStringLiteral(
        "background-color: #33180C; border: 1px solid #C7501E; border-radius: 6px; color: #FFD0B5; padding: 7px 10px;"));
    lblEqOrderWarning_->setVisible(false);
    lay->addWidget(lblEqOrderWarning_);

    const std::array<QString, 5> titles{
        QStringLiteral("Etapa 1 — Acústica & Posicionamento Físico das Caixas"),
        QStringLiteral("Etapa 2 — Uniformidade de Cobertura & Caixas de Delay"),
        QStringLiteral("Etapa 3 — Fase, Polaridade & Crossover (com EQ da mesa 100% FLAT)"),
        QStringLiteral("Etapa 4 — Estrutura de Ganho & Limiter com Pink Noise"),
        QStringLiteral("Etapa 5 — Equalização Fina & Prevenção de Microfonia (Ring-Out)")
    };

    const std::array<QString, 5> hints{
        QStringLiteral("Direcione as caixas para o público (evite teto/paredes lisas), afaste subs/caixas de paredes e cantos "
                       "(+3 dB de reforço por parede acoplada) e ajuste o espaçamento L/R para não abrir um 'buraco central'."),
        QStringLiteral("Meça Frente, Centro e Fundo na Aba 4. Se o fundo perder > 6 dB ou inteligibilidade, adicione caixas "
                       "de reforço (delay towers) atrasadas em ~3,0 ms por metro em vez de forçar volume excessivo na frente."),
        QStringLiteral("Zere (FLAT) todos os EQs do master/processador! Inicie o crossover na MAIOR frequência sugerida pelo "
                       "fabricante, alinhe o delay Sub/PA e teste Polaridade 0° vs 180° na Aba 3 mantendo a que somar mais grave."),
        QStringLiteral("Injete Pink Noise em nível seguro, alinhe a cadeia Mesa → Processador → Amplificador sem clipar e ajuste "
                       "o Limiter (deve piscar brevemente apenas ao atingir o teto seguro, operando depois com folga limpa)."),
        QStringLiteral("Somente agora aplique cortes cirúrgicos suaves no EQ para domar ressonâncias da sala e use o "
                       "Caça-Microfonia (Aba 5) nos microfones de palco antes do evento começar.")
    };

    QSettings s(QStringLiteral("PAAnalyzer"), QStringLiteral("PAAnalyzer"));
    for (int i = 0; i < 5; ++i) {
        auto* card = makeCard(tab);
        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(10, 6, 10, 6);
        cl->setSpacing(3);

        stepChecks_[static_cast<std::size_t>(i)] = new QCheckBox(titles[static_cast<std::size_t>(i)], card);
        stepChecks_[static_cast<std::size_t>(i)]->setStyleSheet(QStringLiteral("font-weight: bold; font-size: 9.5pt;"));
        stepChecks_[static_cast<std::size_t>(i)]->setChecked(
            s.value(QStringLiteral("alignmentChecklist/step%1").arg(i + 1), false).toBool());
        connect(stepChecks_[static_cast<std::size_t>(i)], &QCheckBox::toggled,
                this, &PaAlignmentAssistantDialog::onChecklistStepToggled);

        auto* desc = new QLabel(hints[static_cast<std::size_t>(i)], card);
        desc->setWordWrap(true);
        desc->setStyleSheet(QStringLiteral("color: #A8B7CC; font-size: 8.6pt; padding-left: 22px;"));

        cl->addWidget(stepChecks_[static_cast<std::size_t>(i)]);
        cl->addWidget(desc);
        lay->addWidget(card);
    }

    auto* actRow = new QHBoxLayout();
    auto* btnSafePink = new QPushButton(QStringLiteral("Ativar Pink Noise Seguro (-24 dBFS) para Etapa 4"), tab);
    btnSafePink->setObjectName(QStringLiteral("btnPinkNoise"));
    connect(btnSafePink, &QPushButton::clicked, this, [this]() {
        emit safePinkNoiseRequested(-24.0f);
    });

    auto* btnReset = new QPushButton(QStringLiteral("Reiniciar Checklist (Novo Evento)"), tab);
    connect(btnReset, &QPushButton::clicked, this, &PaAlignmentAssistantDialog::onResetChecklist);

    actRow->addWidget(btnSafePink);
    actRow->addStretch(1);
    actRow->addWidget(btnReset);
    lay->addLayout(actRow);
    lay->addStretch(1);
}

void PaAlignmentAssistantDialog::buildCalculatorsTab(QWidget* tab) {
    auto* lay = new QVBoxLayout(tab);
    lay->setSpacing(10);

    // 1. Acoustic Delay & Sub/PA Target Calculator
    auto* delayCard = makeCard(tab);
    auto* dl = new QVBoxLayout(delayCard);
    auto* title1 = new QLabel(
        QStringLiteral("<b>Calculadora de Delay Acústico (Torres de Delay & Alinhamento Sub / PA Principal)</b>"),
        delayCard);
    dl->addWidget(title1);

    auto* grid = new QGridLayout();
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(6);

    cbSubTopArrangement_ = new QComboBox(delayCard);
    cbSubTopArrangement_->addItem(QStringLiteral("Caixa de Reforço / Torre de Delay (atrasar torre em relação ao PA)"));
    cbSubTopArrangement_->addItem(QStringLiteral("Subwoofer fisicamente À FRENTE do PA Principal (mais perto do público)"));
    cbSubTopArrangement_->addItem(QStringLiteral("Subwoofer fisicamente ATRÁS do PA Principal (mais longe do público)"));

    spDelayDistanceM_ = new QDoubleSpinBox(delayCard);
    spDelayDistanceM_->setRange(0.0, 250.0);
    spDelayDistanceM_->setDecimals(2);
    spDelayDistanceM_->setSingleStep(0.25);
    spDelayDistanceM_->setValue(1.50);
    spDelayDistanceM_->setSuffix(QStringLiteral(" m"));

    spTemperatureC_ = new QDoubleSpinBox(delayCard);
    spTemperatureC_->setRange(-10.0, 50.0);
    spTemperatureC_->setDecimals(1);
    spTemperatureC_->setSingleStep(1.0);
    spTemperatureC_->setValue(24.0);
    spTemperatureC_->setSuffix(QStringLiteral(" °C"));
    spTemperatureC_->setToolTip(QStringLiteral("Com o público lotando o ambiente, a temperatura sobe e o som viaja mais rápido!"));

    spCalcCrossoverHz_ = new QDoubleSpinBox(delayCard);
    spCalcCrossoverHz_->setRange(40.0, 250.0);
    spCalcCrossoverHz_->setDecimals(0);
    spCalcCrossoverHz_->setSingleStep(5.0);
    spCalcCrossoverHz_->setValue(90.0);
    spCalcCrossoverHz_->setSuffix(QStringLiteral(" Hz"));

    grid->addWidget(new QLabel(QStringLiteral("Cenário Físico:"), delayCard), 0, 0);
    grid->addWidget(cbSubTopArrangement_, 0, 1, 1, 3);
    grid->addWidget(new QLabel(QStringLiteral("Distância entre Caixas:"), delayCard), 1, 0);
    grid->addWidget(spDelayDistanceM_, 1, 1);
    grid->addWidget(new QLabel(QStringLiteral("Temperatura Ambiente:"), delayCard), 1, 2);
    grid->addWidget(spTemperatureC_, 1, 3);
    grid->addWidget(new QLabel(QStringLiteral("Freq. Crossover (p/ fase):"), delayCard), 2, 0);
    grid->addWidget(spCalcCrossoverHz_, 2, 1);

    auto* btnApplyTf = new QPushButton(QStringLiteral("Aplicar Delay na Referência TF"), delayCard);
    btnApplyTf->setObjectName(QStringLiteral("btnStart"));
    connect(btnApplyTf, &QPushButton::clicked, this, [this]() {
        emit applyReferenceDelayRequested(lastCalculatedDelayMs_);
    });
    grid->addWidget(btnApplyTf, 2, 2, 1, 2);
    dl->addLayout(grid);

    lblDelayCalcOutput_ = new QLabel(delayCard);
    lblDelayCalcOutput_->setWordWrap(true);
    lblDelayCalcOutput_->setTextFormat(Qt::RichText);
    lblDelayCalcOutput_->setStyleSheet(QStringLiteral(
        "background-color: #0D1520; border: 1px solid #22354D; border-radius: 6px; padding: 8px 10px;"));
    dl->addWidget(lblDelayCalcOutput_);
    lay->addWidget(delayCard);

    // 2. Cardioid Subwoofer Array Calculator
    auto* cardioidCard = makeCard(tab);
    auto* cl = new QVBoxLayout(cardioidCard);
    cl->addWidget(new QLabel(
        QStringLiteral("<b>Calculadora de Arranjo de Subwoofer Cardioide (Redução de Graves no Palco)</b>"),
        cardioidCard));

    auto* cRow = new QHBoxLayout();
    cRow->addWidget(new QLabel(QStringLiteral("Profundidade / Distância Centro-a-Centro entre Sub Frontal e Sub Traseiro:"), cardioidCard));
    spCardioidDepthM_ = new QDoubleSpinBox(cardioidCard);
    spCardioidDepthM_->setRange(0.20, 4.00);
    spCardioidDepthM_->setDecimals(2);
    spCardioidDepthM_->setSingleStep(0.05);
    spCardioidDepthM_->setValue(0.85);
    spCardioidDepthM_->setSuffix(QStringLiteral(" m"));
    cRow->addWidget(spCardioidDepthM_);
    cRow->addStretch(1);
    cl->addLayout(cRow);

    lblCardioidOutput_ = new QLabel(cardioidCard);
    lblCardioidOutput_->setWordWrap(true);
    lblCardioidOutput_->setTextFormat(Qt::RichText);
    lblCardioidOutput_->setStyleSheet(QStringLiteral(
        "background-color: #0D1520; border: 1px solid #22354D; border-radius: 6px; padding: 8px 10px;"));
    cl->addWidget(lblCardioidOutput_);
    lay->addWidget(cardioidCard);
    lay->addStretch(1);

    connect(cbSubTopArrangement_, qOverload<int>(&QComboBox::currentIndexChanged),
            this, &PaAlignmentAssistantDialog::recalculateDelayAndCardioid);
    connect(spDelayDistanceM_, qOverload<double>(&QDoubleSpinBox::valueChanged),
            this, &PaAlignmentAssistantDialog::recalculateDelayAndCardioid);
    connect(spTemperatureC_, qOverload<double>(&QDoubleSpinBox::valueChanged),
            this, &PaAlignmentAssistantDialog::recalculateDelayAndCardioid);
    connect(spCalcCrossoverHz_, qOverload<double>(&QDoubleSpinBox::valueChanged),
            this, &PaAlignmentAssistantDialog::recalculateDelayAndCardioid);
    connect(spCardioidDepthM_, qOverload<double>(&QDoubleSpinBox::valueChanged),
            this, &PaAlignmentAssistantDialog::recalculateDelayAndCardioid);
}

void PaAlignmentAssistantDialog::buildSubCrossoverTab(QWidget* tab) {
    auto* lay = new QVBoxLayout(tab);
    lay->setSpacing(10);

    auto* polCard = makeCard(tab);
    auto* pl = new QVBoxLayout(polCard);
    pl->addWidget(new QLabel(
        QStringLiteral("<b>Teste A/B de Polaridade Sub + Top (0° Normal vs 180° Invertida)</b>"),
        polCard));

    auto* xoRow = new QHBoxLayout();
    xoRow->addWidget(new QLabel(QStringLiteral("Frequência de Crossover Sub/Top:"), polCard));
    spSubCrossoverHz_ = new QDoubleSpinBox(polCard);
    spSubCrossoverHz_->setRange(45.0, 200.0);
    spSubCrossoverHz_->setDecimals(0);
    spSubCrossoverHz_->setSingleStep(5.0);
    spSubCrossoverHz_->setValue(90.0);
    spSubCrossoverHz_->setSuffix(QStringLiteral(" Hz"));
    xoRow->addWidget(spSubCrossoverHz_);
    auto* lblXoTip = new QLabel(
        QStringLiteral("Dica do Guia: comece testando pela MAIOR frequência de corte recomendada pelo fabricante."),
        polCard);
    lblXoTip->setStyleSheet(QStringLiteral("color: #98ACC8; font-size: 8.5pt;"));
    xoRow->addWidget(lblXoTip, 1);
    pl->addLayout(xoRow);

    auto* btnRow = new QHBoxLayout();
    auto* btnCap0 = new QPushButton(QStringLiteral("1. Capturar Sub + Top [Polaridade 0° NORMAL]"), polCard);
    btnCap0->setObjectName(QStringLiteral("btnStart"));
    auto* btnCap180 = new QPushButton(QStringLiteral("2. Capturar Sub + Top [Polaridade 180° INVERTIDA]"), polCard);
    auto* btnClearPol = new QPushButton(QStringLiteral("Limpar Teste A/B"), polCard);

    connect(btnCap0, &QPushButton::clicked, this, [this]() { onCaptureSubPolarity(false); });
    connect(btnCap180, &QPushButton::clicked, this, [this]() { onCaptureSubPolarity(true); });
    connect(btnClearPol, &QPushButton::clicked, this, &PaAlignmentAssistantDialog::onClearSubPolarity);
    connect(spSubCrossoverHz_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this]() {
        refreshPolarityVerdict();
        refreshLiveCrossoverAndBoundary();
    });

    btnRow->addWidget(btnCap0);
    btnRow->addWidget(btnCap180);
    btnRow->addWidget(btnClearPol);
    pl->addLayout(btnRow);

    lblPolarityVerdict_ = new QLabel(polCard);
    lblPolarityVerdict_->setWordWrap(true);
    lblPolarityVerdict_->setTextFormat(Qt::RichText);
    lblPolarityVerdict_->setStyleSheet(QStringLiteral(
        "background-color: #0D1520; border: 1px solid #22354D; border-radius: 6px; padding: 8px 10px;"));
    pl->addWidget(lblPolarityVerdict_);
    lay->addWidget(polCard);

    // Live Crossover Hole & Wall/Corner Boundary Loading Diagnostic Card
    auto* diagCard = makeCard(tab);
    auto* dl = new QVBoxLayout(diagCard);
    dl->addWidget(new QLabel(
        QStringLiteral("<b>Diagnóstico Acústico em Tempo Real: Região de Crossover & Acoplamento de Parede (Boundary Loading)</b>"),
        diagCard));

    lblCrossoverDiag_ = new QLabel(
        QStringLiteral("Aguardando captura de áudio com sinal de banda larga (Pink Noise) para analisar a transição Sub/Top..."),
        diagCard);
    lblCrossoverDiag_->setWordWrap(true);
    lblCrossoverDiag_->setTextFormat(Qt::RichText);
    lblCrossoverDiag_->setStyleSheet(QStringLiteral(
        "background-color: #0D1520; border: 1px solid #22354D; border-radius: 6px; padding: 8px 10px;"));

    lblBoundaryDiag_ = new QLabel(
        QStringLiteral("Aguardando espectro em tempo real para avaliar acoplamento de paredes/cantos (+3 dB por superfície)..."),
        diagCard);
    lblBoundaryDiag_->setWordWrap(true);
    lblBoundaryDiag_->setTextFormat(Qt::RichText);
    lblBoundaryDiag_->setStyleSheet(QStringLiteral(
        "background-color: #0D1520; border: 1px solid #22354D; border-radius: 6px; padding: 8px 10px;"));

    dl->addWidget(lblCrossoverDiag_);
    dl->addWidget(lblBoundaryDiag_);
    lay->addWidget(diagCard);
    lay->addStretch(1);
}

void PaAlignmentAssistantDialog::buildCoverageTab(QWidget* tab) {
    auto* lay = new QVBoxLayout(tab);
    lay->setSpacing(10);

    auto* capCard = makeCard(tab);
    auto* cl = new QVBoxLayout(capCard);
    cl->addWidget(new QLabel(
        QStringLiteral("<b>Mapeamento de Uniformidade Sonora (Frente / Centro / Fundo & Vazio vs Lotado)</b>"),
        capCard));

    auto* desc = new QLabel(
        QStringLiteral("Com Pink Noise constante no PA, posicione o microfone em cada setor do público e capture os pontos abaixo. "
                       "Cada leitura também fica salva nos Traces do gráfico principal para comparação visual."),
        capCard);
    desc->setWordWrap(true);
    desc->setStyleSheet(QStringLiteral("color: #A8B7CC; font-size: 8.6pt;"));
    cl->addWidget(desc);

    auto* btnRow1 = new QHBoxLayout();
    for (const QString& role : {QStringLiteral("FRENTE"), QStringLiteral("CENTRO"), QStringLiteral("FUNDO")}) {
        auto* b = new QPushButton(QStringLiteral("Capturar %1").arg(role), capCard);
        b->setObjectName(QStringLiteral("btnStart"));
        connect(b, &QPushButton::clicked, this, [this, role]() { onCaptureCoverageRole(role); });
        btnRow1->addWidget(b);
    }
    cl->addLayout(btnRow1);

    auto* btnRow2 = new QHBoxLayout();
    for (const QString& role : {QStringLiteral("SALA VAZIA"), QStringLiteral("SALA LOTADA")}) {
        auto* b = new QPushButton(QStringLiteral("Capturar %1").arg(role), capCard);
        connect(b, &QPushButton::clicked, this, [this, role]() { onCaptureCoverageRole(role); });
        btnRow2->addWidget(b);
    }
    auto* btnClear = new QPushButton(QStringLiteral("Limpar Pontos de Cobertura"), capCard);
    connect(btnClear, &QPushButton::clicked, this, &PaAlignmentAssistantDialog::onClearCoverageTraces);
    btnRow2->addWidget(btnClear);
    cl->addLayout(btnRow2);

    lblCoverageCapturedList_ = new QLabel(capCard);
    lblCoverageCapturedList_->setStyleSheet(QStringLiteral("color: #7CE7FF; font-weight: bold;"));
    cl->addWidget(lblCoverageCapturedList_);
    lay->addWidget(capCard);

    auto* repCard = makeCard(tab);
    auto* rl = new QVBoxLayout(repCard);
    rl->addWidget(new QLabel(QStringLiteral("<b>Diagnóstico Automático de Cobertura do Ambiente</b>"), repCard));

    lblCoverageReport_ = new QLabel(repCard);
    lblCoverageReport_->setWordWrap(true);
    lblCoverageReport_->setTextFormat(Qt::RichText);
    lblCoverageReport_->setStyleSheet(QStringLiteral(
        "background-color: #0D1520; border: 1px solid #22354D; border-radius: 6px; padding: 10px;"));
    rl->addWidget(lblCoverageReport_);
    lay->addWidget(repCard);
    lay->addStretch(1);
}

void PaAlignmentAssistantDialog::buildFeedbackTab(QWidget* tab) {
    auto* lay = new QVBoxLayout(tab);
    lay->setSpacing(8);

    auto* topCard = makeCard(tab);
    auto* tl = new QVBoxLayout(topCard);
    tl->addWidget(new QLabel(
        QStringLiteral("<b>Caça-Microfonia Pré-Evento (Ring-Out) — Mapeamento Direto para GEQ 31 Bandas (ISO 1/3 Oitava)</b>"),
        topCard));

    auto* ctrlRow = new QHBoxLayout();
    chkShowFeedbackOverlay_ = new QCheckBox(
        QStringLiteral("Destacar Marcadores F1..F5 + Banda GEQ diretamente sobre o Gráfico RTA"), topCard);
    connect(chkShowFeedbackOverlay_, &QCheckBox::toggled, this, &PaAlignmentAssistantDialog::feedbackOverlayToggled);

    ctrlRow->addWidget(chkShowFeedbackOverlay_, 1);
    ctrlRow->addWidget(new QLabel(QStringLiteral("Proeminência Mínima:"), topCard));
    spFeedbackProminenceDb_ = new QDoubleSpinBox(topCard);
    spFeedbackProminenceDb_->setRange(3.5, 18.0);
    spFeedbackProminenceDb_->setDecimals(1);
    spFeedbackProminenceDb_->setSingleStep(0.5);
    spFeedbackProminenceDb_->setValue(6.5);
    spFeedbackProminenceDb_->setSuffix(QStringLiteral(" dB"));
    connect(spFeedbackProminenceDb_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this]() {
        refreshFeedbackTable();
    });
    ctrlRow->addWidget(spFeedbackProminenceDb_);
    tl->addLayout(ctrlRow);

    auto* tip = new QLabel(
        QStringLiteral("Procedimento pré-evento: abra os microfones do palco gradualmente até surgir o início da ressonância "
                       "e atenue suavemente apenas o fader GEQ 1/3 de oitava indicado (ou filtro paramétrico estreito na frequência exata)."),
        topCard);
    tip->setWordWrap(true);
    tip->setStyleSheet(QStringLiteral("color: #A8B7CC; font-size: 8.5pt;"));
    tl->addWidget(tip);
    lay->addWidget(topCard);

    tblFeedbackPeaks_ = new QTableWidget(5, 5, tab);
    tblFeedbackPeaks_->setHorizontalHeaderLabels({
        QStringLiteral("Ordem"),
        QStringLiteral("Frequência Exata"),
        QStringLiteral("Cortar no GEQ 31 Bandas (1/3 Oit.)"),
        QStringLiteral("Nível do Pico"),
        QStringLiteral("Proeminência Acima da Vizinhança")
    });
    tblFeedbackPeaks_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    tblFeedbackPeaks_->verticalHeader()->setVisible(false);
    tblFeedbackPeaks_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tblFeedbackPeaks_->setSelectionMode(QAbstractItemView::SingleSelection);
    tblFeedbackPeaks_->setSelectionBehavior(QAbstractItemView::SelectRows);
    lay->addWidget(tblFeedbackPeaks_, 1);
}

void PaAlignmentAssistantDialog::onChecklistStepToggled() {
    QSettings s(QStringLiteral("PAAnalyzer"), QStringLiteral("PAAnalyzer"));
    for (int i = 0; i < 5; ++i) {
        s.setValue(QStringLiteral("alignmentChecklist/step%1").arg(i + 1),
                   stepChecks_[static_cast<std::size_t>(i)]->isChecked());
    }
    refreshChecklistBanner();
}

void PaAlignmentAssistantDialog::onResetChecklist() {
    for (auto* chk : stepChecks_) {
        chk->blockSignals(true);
        chk->setChecked(false);
        chk->blockSignals(false);
    }
    onChecklistStepToggled();
}

void PaAlignmentAssistantDialog::onTabChanged(int) {
    refreshChecklistBanner();
}

void PaAlignmentAssistantDialog::refreshChecklistBanner() {
    int doneCount = 0;
    int nextIdx = -1;
    for (int i = 0; i < 5; ++i) {
        if (stepChecks_[static_cast<std::size_t>(i)]->isChecked()) {
            ++doneCount;
        } else if (nextIdx < 0) {
            nextIdx = i;
        }
    }

    const bool preEqComplete = stepChecks_[0]->isChecked()
                            && stepChecks_[1]->isChecked()
                            && stepChecks_[2]->isChecked()
                            && stepChecks_[3]->isChecked();
    const bool eqTouchedEarly = !preEqComplete
                             && (stepChecks_[4]->isChecked() || (tabs_ && tabs_->currentIndex() == 4));
    lblEqOrderWarning_->setVisible(eqTouchedEarly);

    if (doneCount == 5) {
        lblChecklistStatus_->setText(
            QStringLiteral("<span style='color:#00E676; font-weight:bold;'>✔ ALINHAMENTO COMPLETO (5/5 etapas concluídas)!</span> "
                           "Sistema posicionado, alinhado no tempo/fase, com estrutura de ganho segura e equalização fina."));
    } else {
        lblChecklistStatus_->setText(
            QStringLiteral("<b>Progresso do Alinhamento: %1 de 5 etapas</b> — Próximo passo recomendado: "
                           "<span style='color:#4DD0E1;'>%2</span>")
                .arg(doneCount)
                .arg(stepChecks_[static_cast<std::size_t>(std::max(0, nextIdx))]->text()));
    }
}

void PaAlignmentAssistantDialog::recalculateDelayAndCardioid() {
    const float distM = static_cast<float>(spDelayDistanceM_->value());
    const float tempC = static_cast<float>(spTemperatureC_->value());
    const float xoHz  = static_cast<float>(spCalcCrossoverHz_->value());
    const int modeIdx = cbSubTopArrangement_->currentIndex();

    const auto acoustic = dsp::calculateAcousticDelay(distM, tempC);
    lastCalculatedDelayMs_ = acoustic.exactDelayMs;

    QString targetBanner;
    if (modeIdx == 0) {
        targetBanner = QStringLiteral(
            "<span style='color:#00E676; font-weight:bold;'>➡ ONDE APLICAR: Atrasar a CAIXA DE REFORÇO / TORRE DE DELAY</span> "
            "(o PA Principal permanece em <b>0,00 ms</b>).");
    } else {
        const float signedOffset = (modeIdx == 1) ? distM : -distM;
        const auto subAdv = dsp::calculateSubTopAlignment(signedOffset, xoHz, tempC);
        if (subAdv.target == dsp::DelayTargetChannel::Subwoofer) {
            targetBanner = QStringLiteral(
                "<span style='color:#00E676; font-weight:bold;'>➡ ONDE APLICAR: ATRASAR O SUBWOOFER</span> "
                "(como o Sub está à frente do PA, ele chega primeiro ao público; PA Principal fica em <b>0,00 ms</b>). "
                "Sem esse delay há <b>%1°</b> de erro de fase em %2 Hz.")
                .arg(subAdv.phaseErrorAtCrossoverDeg, 0, 'f', 0)
                .arg(xoHz, 0, 'f', 0);
        } else if (subAdv.target == dsp::DelayTargetChannel::MainPaTop) {
            targetBanner = QStringLiteral(
                "<span style='color:#FFB300; font-weight:bold;'>➡ ONDE APLICAR: ATRASAR O PA PRINCIPAL (TOP)</span> "
                "(como o Sub está atrás do PA, o PA chega antes; atrasar o PA sincroniza o impacto com o Sub). "
                "Sem esse delay há <b>%1°</b> de erro de fase em %2 Hz.")
                .arg(subAdv.phaseErrorAtCrossoverDeg, 0, 'f', 0)
                .arg(xoHz, 0, 'f', 0);
        } else {
            targetBanner = QStringLiteral("<span style='color:#9FB0C7;'>Caixas alinhadas no mesmo plano físico (0,00 ms).</span>");
        }
    }

    lblDelayCalcOutput_->setText(
        QStringLiteral("%1<br>"
                       "• <b>Delay Físico Exato (a %2 °C, som = %3 m/s):</b> <span style='color:#4DD0E1; font-size:10.5pt;'><b>%4 ms</b></span><br>"
                       "• <b>Regra Prática de Campo (Guia Aguinaldo Ramos — 3,0 ms/m):</b> <b>%5 ms</b>")
            .arg(targetBanner)
            .arg(tempC, 0, 'f', 1)
            .arg(acoustic.speedOfSoundMps, 0, 'f', 1)
            .arg(acoustic.exactDelayMs, 0, 'f', 2)
            .arg(acoustic.practicalRule3Ms, 0, 'f', 2));

    const float cardDepth = static_cast<float>(spCardioidDepthM_->value());
    const auto card = dsp::calculateCardioidSubArray(cardDepth, tempC);
    lblCardioidOutput_->setText(
        QStringLiteral("• <b>1. Sub Frontal (virado para o Público):</b> Delay <b>0,00 ms</b> | Polaridade <b>NORMAL (0°)</b><br>"
                       "• <b>2. Sub Traseiro (virado para o Palco):</b> Delay Exato <span style='color:#4DD0E1;'><b>%1 ms</b></span> "
                       "(Regra 3 ms/m: <b>%2 ms</b>) + <span style='color:#FF6B81;'><b>INVERTER POLARIDADE (180°)</b></span><br>"
                       "• <b>3. PA Principal (Tops):</b> <span style='color:#00E676;'><b>NUNCA aplicar este delay do cardioide no PA Principal!</b></span> "
                       "(Máximo cancelamento traseiro em ~<b>%3 Hz</b>).")
            .arg(card.rearSubDelayMs, 0, 'f', 2)
            .arg(card.rearSubRule3Ms, 0, 'f', 2)
            .arg(card.optimalFreqHz, 0, 'f', 0));
}

void PaAlignmentAssistantDialog::onCaptureSubPolarity(bool inverted) {
    if (!hasLiveFrame_ || latestFrame_.numBins < 16) {
        lblPolarityVerdict_->setText(
            QStringLiteral("<span style='color:#FFB300;'>⚠ Inicie a captura de áudio com Pink Noise tocando em Sub + Top juntos antes de registrar!</span>"));
        return;
    }

    auto& dst = inverted ? subInvertedMagDb_ : subNormalMagDb_;
    if (!inverted && !subInvertedMagDb_.empty() && subInvertedMagDb_.size() != latestFrame_.numBins) {
        subInvertedMagDb_.clear();
    } else if (inverted && !subNormalMagDb_.empty() && subNormalMagDb_.size() != latestFrame_.numBins) {
        subNormalMagDb_.clear();
    }

    dst.assign(latestFrame_.currentDb.begin(),
               latestFrame_.currentDb.begin() + static_cast<std::ptrdiff_t>(latestFrame_.numBins));
    subCapturedBinWidthHz_ = latestFrame_.binWidthHz;

    if (traceManager_) {
        traceManager_->captureRtaTrace(latestFrame_, inverted ? "Sub+Top 180° (Inv)" : "Sub+Top 0° (Norm)");
        emit tracesUpdated();
    }
    refreshPolarityVerdict();
}

void PaAlignmentAssistantDialog::onClearSubPolarity() {
    subNormalMagDb_.clear();
    subInvertedMagDb_.clear();
    refreshPolarityVerdict();
}

void PaAlignmentAssistantDialog::refreshPolarityVerdict() {
    if (subNormalMagDb_.empty() && subInvertedMagDb_.empty()) {
        lblPolarityVerdict_->setText(
            QStringLiteral("Toque Pink Noise com Sub + PA ligados juntos: capture primeiro em <b>0° (Normal)</b>, "
                           "inverta a fase do Sub no processador para <b>180°</b> e capture o segundo ponto."));
        return;
    }
    if (subNormalMagDb_.empty() || subInvertedMagDb_.empty()) {
        lblPolarityVerdict_->setText(
            subNormalMagDb_.empty()
                ? QStringLiteral("✔ Polaridade <b>180° (Invertida)</b> capturada. Agora volte o Sub para <b>0° (Normal)</b> e capture para comparar.")
                : QStringLiteral("✔ Polaridade <b>0° (Normal)</b> capturada. Agora inverta o Sub para <b>180°</b> no processador e capture para comparar."));
        return;
    }

    const float xoHz = static_cast<float>(spSubCrossoverHz_->value());
    const auto res = dsp::compareSubPolarity(
        subNormalMagDb_.data(),
        subInvertedMagDb_.data(),
        std::min(subNormalMagDb_.size(), subInvertedMagDb_.size()),
        subCapturedBinWidthHz_,
        xoHz);

    if (!res.valid) {
        lblPolarityVerdict_->setText(QStringLiteral("Dados insuficientes na faixa de crossover selecionada."));
        return;
    }

    const float absDiff = std::abs(res.gainDifferenceDb);
    if (absDiff < 0.8f) {
        lblPolarityVerdict_->setText(
            QStringLiteral("⚖ <b>Diferença pequena (%1 dB em torno de %2 Hz):</b> as duas polaridades somam quase igual "
                           "(provável quadratura ~90°). Ajuste o <b>Delay</b> entre Sub e PA para maximizar a soma!")
                .arg(res.gainDifferenceDb, 0, 'f', 1)
                .arg(xoHz, 0, 'f', 0));
    } else if (res.recommendInverted) {
        lblPolarityVerdict_->setText(
            QStringLiteral("<span style='color:#00E676; font-weight:bold;'>✔ RECOMENDAÇÃO: MANTER POLARIDADE INVERTIDA (180°)!</span><br>"
                           "A polaridade 180° somou <b>+%1 dB a mais de energia</b> na região de %2 Hz do que 0° "
                           "(0° estava causando cancelamento de fase).")
                .arg(absDiff, 0, 'f', 1)
                .arg(xoHz, 0, 'f', 0));
    } else {
        lblPolarityVerdict_->setText(
            QStringLiteral("<span style='color:#00E676; font-weight:bold;'>✔ RECOMENDAÇÃO: MANTER POLARIDADE NORMAL (0°)!</span><br>"
                           "A polaridade 0° somou <b>+%1 dB a mais de energia</b> na região de %2 Hz do que 180°.")
                .arg(absDiff, 0, 'f', 1)
                .arg(xoHz, 0, 'f', 0));
    }
}

void PaAlignmentAssistantDialog::refreshLiveCrossoverAndBoundary() {
    if (!hasLiveFrame_ || latestFrame_.numBins < 32) return;

    const float xoHz = static_cast<float>(spSubCrossoverHz_->value());
    const auto diag = dsp::analyzeCrossoverAndBoundary(
        latestFrame_.currentDb.data(),
        latestFrame_.numBins,
        latestFrame_.binWidthHz,
        xoHz);

    if (!diag.valid) return;

    if (diag.crossoverHoleDetected) {
        lblCrossoverDiag_->setText(
            QStringLiteral("<span style='color:#FF6B81; font-weight:bold;'>⚠ BURACO NA REGIÃO DE CROSSOVER DETECTADO (-%1 dB em ~%2 Hz)!</span><br>"
                           "Há um vale acentuado entre o Sub e os Médios-Graves. <b>Não tente empurrar essa frequência no EQ:</b> "
                           "verifique inversão de polaridade (0°/180°), delay entre Sub e Top ou ajuste a frequência do crossover.")
                .arg(diag.crossoverDipDb, 0, 'f', 1)
                .arg(xoHz, 0, 'f', 0));
    } else {
        lblCrossoverDiag_->setText(
            QStringLiteral("<span style='color:#00E676; font-weight:bold;'>✔ Transição de Crossover Sub/Top Saudável (~%1 Hz):</span> "
                           "nenhum buraco severo de cancelamento detectado (variação: %2 dB).")
                .arg(xoHz, 0, 'f', 0)
                .arg(diag.crossoverDipDb, 0, 'f', 1));
    }

    if (diag.boundaryLoadingSuspected) {
        lblBoundaryDiag_->setText(
            QStringLiteral("<span style='color:#FFB300; font-weight:bold;'>⚠ EXCESSO DE GRAVES (+%1 dB vs Médios) — POSSÍVEL ACOPLAMENTO DE PAREDE/CANTO!</span><br>"
                           "Cada parede próxima adiciona ~<b>+3 dB</b> (cantos podem somar +9 a +12 dB e embolar o grave). "
                           "Verifique se é possível afastar as caixas das paredes antes de cortar excessivamente no equalizador.")
                .arg(diag.bassExcessDb, 0, 'f', 1));
    } else {
        lblBoundaryDiag_->setText(
            QStringLiteral("<span style='color:#00E676; font-weight:bold;'>✔ Equilíbrio Grave / Médio Normal (%1%2 dB):</span> "
                           "sem indício de reforço excessivo por parede/canto.")
                .arg(diag.bassExcessDb >= 0.0f ? QStringLiteral("+") : QString())
                .arg(diag.bassExcessDb, 0, 'f', 1));
    }
}

void PaAlignmentAssistantDialog::onCaptureCoverageRole(const QString& role) {
    if (!hasLiveFrame_ || latestFrame_.numBins < 16) {
        lblCoverageReport_->setText(
            QStringLiteral("<span style='color:#FFB300;'>⚠ Inicie a captura de áudio antes de registrar o ponto <b>%1</b>!</span>").arg(role));
        return;
    }

    const std::string key = (role == QStringLiteral("SALA VAZIA")) ? "VAZIO"
                          : (role == QStringLiteral("SALA LOTADA")) ? "LOTADO"
                          : role.toStdString();

    dsp::NamedCoverageTrace item;
    item.role = key;
    item.binWidthHz = latestFrame_.binWidthHz;
    item.magnitudeDb.assign(latestFrame_.currentDb.begin(),
                            latestFrame_.currentDb.begin() + static_cast<std::ptrdiff_t>(latestFrame_.numBins));

    auto it = std::find_if(coverageTraces_.begin(), coverageTraces_.end(),
                           [&](const dsp::NamedCoverageTrace& t) { return t.role == key; });
    if (it != coverageTraces_.end()) {
        *it = std::move(item);
    } else {
        coverageTraces_.push_back(std::move(item));
    }

    if (traceManager_) {
        traceManager_->captureRtaTrace(latestFrame_, "Cob: " + key);
        emit tracesUpdated();
    }
    refreshCoverageReport();
}

void PaAlignmentAssistantDialog::onClearCoverageTraces() {
    coverageTraces_.clear();
    refreshCoverageReport();
}

void PaAlignmentAssistantDialog::refreshCoverageReport() {
    if (coverageTraces_.empty()) {
        lblCoverageCapturedList_->setText(QStringLiteral("Pontos capturados: nenhum"));
        lblCoverageReport_->setText(
            QStringLiteral("Capture pelo menos <b>FRENTE</b> + <b>FUNDO</b> (para avaliar necessidade de caixas de delay), "
                           "<b>FRENTE</b> + <b>CENTRO</b> (para detectar buraco central) ou <b>SALA VAZIA</b> + <b>SALA LOTADA</b>."));
        return;
    }

    QStringList names;
    for (const auto& t : coverageTraces_) {
        names << QString::fromStdString(t.role);
    }
    lblCoverageCapturedList_->setText(QStringLiteral("Pontos capturados (%1): %2")
                                          .arg(coverageTraces_.size())
                                          .arg(names.join(QStringLiteral("  •  "))));

    const auto rep = dsp::analyzeCoverageUniformity(coverageTraces_);
    QStringList lines;

    if (rep.hasFrontBack) {
        if (rep.recommendDelayTowers) {
            lines << QStringLiteral("<span style='color:#FFB300; font-weight:bold;'>⚠ Queda Frente → Fundo de %1 dB (> 6 dB):</span> "
                                    "o fundo está perdendo pressão sonora. Em vez de exagerar no volume da frente, utilize "
                                    "<b>caixas de reforço (delay towers)</b> alinhadas na Aba 2.")
                         .arg(rep.frontToBackDropDb, 0, 'f', 1);
        } else {
            lines << QStringLiteral("<span style='color:#00E676; font-weight:bold;'>✔ Uniformidade Frente → Fundo excelente (variação de %1 dB):</span> "
                                    "cobertura longitudinal equilibrada sem necessidade crítica de torres extras.")
                         .arg(rep.frontToBackDropDb, 0, 'f', 1);
        }
    }

    if (rep.hasCenterCheck) {
        if (rep.centerHoleDetected) {
            lines << QStringLiteral("<span style='color:#FF6B81; font-weight:bold;'>⚠ BURACO CENTRAL DETECTADO (-%1 dB na faixa vocal 500 Hz–4 kHz)!</span> "
                                    "O centro está sem presença/inteligibilidade por excesso de abertura L/R. Feche levemente a angulação "
                                    "interna das caixas principais ou adicione um <i>center-fill / front-fill</i>.")
                         .arg(rep.centerHoleDepthDb, 0, 'f', 1);
        } else {
            lines << QStringLiteral("<span style='color:#00E676; font-weight:bold;'>✔ Cobertura Central Sólida (diferença Frente/Centro: %1 dB):</span> "
                                    "boa inteligibilidade vocal no eixo central.")
                         .arg(rep.centerHoleDepthDb, 0, 'f', 1);
        }
    }

    if (rep.hasOccupancyComparison) {
        if (rep.highMidLossOccupiedDb >= 2.0f) {
            lines << QStringLiteral("<span style='color:#4DD0E1; font-weight:bold;'>ℹ Absorção Sala Vazia → Sala Lotada (-%1 dB entre 1–8 kHz):</span> "
                                    "o público absorveu médio-agudos/agudos e elevou a temperatura do ar. Aplique apenas uma compensação "
                                    "sutil de brilho sem refazer todo o alinhamento.")
                         .arg(rep.highMidLossOccupiedDb, 0, 'f', 1);
        } else {
            lines << QStringLiteral("<span style='color:#00E676;'>✔ Variação Sala Vazia → Lotada controlada (%1 dB em 1–8 kHz).</span>")
                         .arg(rep.highMidLossOccupiedDb, 0, 'f', 1);
        }
    }

    if (lines.isEmpty()) {
        lines << QStringLiteral("Capture um segundo ponto complementar (ex.: FUNDO ou CENTRO) para gerar o diagnóstico comparativo.");
    }
    lblCoverageReport_->setText(lines.join(QStringLiteral("<br><br>")));
}

void PaAlignmentAssistantDialog::refreshFeedbackTable() {
    if (!tblFeedbackPeaks_) return;

    const QString unit = splCalibrated_ ? QStringLiteral("dB SPL") : QStringLiteral("dBFS");
    const float dispOffset = splCalibrated_ ? splOffsetDb_ : 0.0f;

    std::vector<dsp::FeedbackPeak> peaks;
    if (hasLiveFrame_ && latestFrame_.numBins >= 32) {
        peaks = dsp::detectFeedbackPeaks(
            latestFrame_.currentDb.data(),
            latestFrame_.numBins,
            latestFrame_.binWidthHz,
            5,
            feedbackMinProminenceDb(),
            -85.0f);
    }

    for (int row = 0; row < 5; ++row) {
        if (static_cast<std::size_t>(row) < peaks.size()) {
            const auto& pk = peaks[static_cast<std::size_t>(row)];
            auto* c0 = new QTableWidgetItem(QStringLiteral("F%1").arg(row + 1));
            auto* c1 = new QTableWidgetItem(QStringLiteral("%1 Hz").arg(pk.exactFreqHz, 0, 'f', pk.exactFreqHz < 1000.0f ? 1 : 0));
            auto* c2 = new QTableWidgetItem(QStringLiteral("Fader %1").arg(formatIsoGeqBand(pk.nearestIsoThirdOctaveHz)));
            auto* c3 = new QTableWidgetItem(QStringLiteral("%1 %2").arg(pk.levelDb + dispOffset, 0, 'f', 1).arg(unit));
            auto* c4 = new QTableWidgetItem(QStringLiteral("+%1 dB").arg(pk.prominenceDb, 0, 'f', 1));

            c0->setForeground(QColor("#FF80AB"));
            c2->setForeground(QColor("#4DD0E1"));
            c4->setForeground(QColor("#FFD54F"));
            c0->setTextAlignment(Qt::AlignCenter);
            c1->setTextAlignment(Qt::AlignCenter);
            c2->setTextAlignment(Qt::AlignCenter);
            c3->setTextAlignment(Qt::AlignCenter);
            c4->setTextAlignment(Qt::AlignCenter);

            tblFeedbackPeaks_->setItem(row, 0, c0);
            tblFeedbackPeaks_->setItem(row, 1, c1);
            tblFeedbackPeaks_->setItem(row, 2, c2);
            tblFeedbackPeaks_->setItem(row, 3, c3);
            tblFeedbackPeaks_->setItem(row, 4, c4);
        } else {
            for (int col = 0; col < 5; ++col) {
                auto* empty = new QTableWidgetItem(col == 0 ? QStringLiteral("F%1").arg(row + 1) : QStringLiteral("—"));
                empty->setForeground(QColor("#5C6F8A"));
                empty->setTextAlignment(Qt::AlignCenter);
                tblFeedbackPeaks_->setItem(row, col, empty);
            }
        }
    }
}

void PaAlignmentAssistantDialog::updateLiveSpectrum(const dsp::SpectrumFrame& frame, bool splCalibrated, float splOffsetDb) {
    latestFrame_ = frame;
    hasLiveFrame_ = (frame.numBins > 0);
    splCalibrated_ = splCalibrated;
    splOffsetDb_ = splOffsetDb;

    if (!isVisible()) return;
    const int idx = tabs_->currentIndex();
    if (idx == 2) {
        refreshLiveCrossoverAndBoundary();
    } else if (idx == 4) {
        refreshFeedbackTable();
    }
}

void PaAlignmentAssistantDialog::setFeedbackOverlayChecked(bool enabled) {
    if (!chkShowFeedbackOverlay_) return;
    chkShowFeedbackOverlay_->blockSignals(true);
    chkShowFeedbackOverlay_->setChecked(enabled);
    chkShowFeedbackOverlay_->blockSignals(false);
}

float PaAlignmentAssistantDialog::feedbackMinProminenceDb() const noexcept {
    return spFeedbackProminenceDb_ ? static_cast<float>(spFeedbackProminenceDb_->value()) : 6.5f;
}

} // namespace pa::ui
