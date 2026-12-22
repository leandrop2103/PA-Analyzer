#pragma once

#include "pa_analyzer/core/TraceManager.hpp"
#include "pa_analyzer/dsp/FFTAnalyzer.hpp"
#include "pa_analyzer/dsp/PaAlignmentTools.hpp"

#include <QDialog>
#include <array>
#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QTableWidget;
class QTabWidget;

namespace pa::ui {

/// Interactive 5-Tab PA Alignment Assistant implementing the 6 practical sound-engineering
/// workflows from Aguinaldo Ramos's "Guia do Alinhamento Básico de P.A.":
///   1. Guided 5-Step Alignment Checklist (Acoustics -> Coverage -> Phase/Crossover -> Gain/Limiter -> Fine EQ)
///   2. Acoustic Delay (3 ms/m field rule + temperature-compensated exact ms, Sub vs PA target) & Cardioid Sub Calculator
///   3. Sub + Top Polarity Comparator (0° vs 180°), Crossover Hole Detector & Boundary Loading (Wall/Corner) Detector
///   4. Multi-Point Venue Coverage Uniformity Analyzer (FRENTE, CENTRO, FUNDO, SALA VAZIA, SALA LOTADA)
///   5. Pre-Event Feedback Finder / Ring-Out Table (Top 5 narrow peaks + 31-band ISO 1/3-Octave GEQ fader mapping)
class PaAlignmentAssistantDialog final : public QDialog {
    Q_OBJECT
public:
    explicit PaAlignmentAssistantDialog(core::TraceManager* traceManager, QWidget* parent = nullptr);

    void updateLiveSpectrum(const dsp::SpectrumFrame& frame, bool splCalibrated, float splOffsetDb);
    void setFeedbackOverlayChecked(bool enabled);
    [[nodiscard]] float feedbackMinProminenceDb() const noexcept;

signals:
    void safePinkNoiseRequested(float gainDbfs);
    void applyReferenceDelayRequested(float delayMs);
    void feedbackOverlayToggled(bool enabled);
    void tracesUpdated();

private slots:
    void onChecklistStepToggled();
    void onResetChecklist();
    void onTabChanged(int index);

    void recalculateDelayAndCardioid();
    void onCaptureSubPolarity(bool inverted);
    void onClearSubPolarity();

    void onCaptureCoverageRole(const QString& role);
    void onClearCoverageTraces();

private:
    void buildChecklistTab(QWidget* tab);
    void buildCalculatorsTab(QWidget* tab);
    void buildSubCrossoverTab(QWidget* tab);
    void buildCoverageTab(QWidget* tab);
    void buildFeedbackTab(QWidget* tab);

    void refreshChecklistBanner();
    void refreshPolarityVerdict();
    void refreshLiveCrossoverAndBoundary();
    void refreshCoverageReport();
    void refreshFeedbackTable();

    core::TraceManager* traceManager_{nullptr};
    dsp::SpectrumFrame latestFrame_{};
    bool hasLiveFrame_{false};
    bool splCalibrated_{false};
    float splOffsetDb_{0.0f};

    QTabWidget* tabs_{nullptr};

    // Tab 1: Guided 5-Step Checklist
    std::array<QCheckBox*, 5> stepChecks_{};
    QLabel* lblChecklistStatus_{nullptr};
    QLabel* lblEqOrderWarning_{nullptr};

    // Tab 2: Delay & Cardioid Sub Calculators
    QDoubleSpinBox* spDelayDistanceM_{nullptr};
    QDoubleSpinBox* spTemperatureC_{nullptr};
    QComboBox* cbSubTopArrangement_{nullptr};
    QDoubleSpinBox* spCalcCrossoverHz_{nullptr};
    QLabel* lblDelayCalcOutput_{nullptr};
    float lastCalculatedDelayMs_{0.0f};

    QDoubleSpinBox* spCardioidDepthM_{nullptr};
    QLabel* lblCardioidOutput_{nullptr};

    // Tab 3: Sub + Top Polarity, Crossover Hole & Boundary Loading
    QDoubleSpinBox* spSubCrossoverHz_{nullptr};
    std::vector<float> subNormalMagDb_;
    std::vector<float> subInvertedMagDb_;
    double subCapturedBinWidthHz_{11.71875};
    QLabel* lblPolarityVerdict_{nullptr};
    QLabel* lblCrossoverDiag_{nullptr};
    QLabel* lblBoundaryDiag_{nullptr};

    // Tab 4: Venue Coverage Uniformity (Frente / Centro / Fundo / Vazio / Lotado)
    std::vector<dsp::NamedCoverageTrace> coverageTraces_;
    QLabel* lblCoverageCapturedList_{nullptr};
    QLabel* lblCoverageReport_{nullptr};

    // Tab 5: Feedback Finder (Ring-Out)
    QCheckBox* chkShowFeedbackOverlay_{nullptr};
    QDoubleSpinBox* spFeedbackProminenceDb_{nullptr};
    QTableWidget* tblFeedbackPeaks_{nullptr};
};

} // namespace pa::ui
