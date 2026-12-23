#pragma once

#include "pa_analyzer/core/RemoteWebServer.hpp"
#include "pa_analyzer/core/TraceManager.hpp"
#include "pa_analyzer/dsp/OsmAnalysisTools.hpp"
#include "pa_analyzer/dsp/TransferFunctionAnalyzer.hpp"

#include <QDialog>
#include <array>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTabWidget;

namespace pa::ui {

class OsmPreviewPlot;

/// 4-Tab Advanced Acoustic Lab matching Open Sound Meter's power-user features:
///   1. Offline Vector Math (A + B / A - B with virtual Delay, Gain & Polarity per trace)
///   2. Virtual EQ / Crossover Filter Modeling (3 cascaded biquad stages over any saved trace)
///   3. Full-Screen Impulse Response (Linear / ETC dB) + Group Delay (ms) + WAV IR Export
///   4. Remote Wi-Fi API Web Server (iPad / Android / phone browser live monitor)
class OsmLabDialog final : public QDialog {
    Q_OBJECT
public:
    explicit OsmLabDialog(core::TraceManager* traceManager,
                          core::RemoteWebServer* webServer,
                          QWidget* parent = nullptr);

    void refreshTraceLists();
    void updateLiveTransferFrame(const dsp::TransferFunctionFrame& tfFrame);
    void updateServerStatus();

signals:
    void tracesUpdated();

private slots:
    void recomputeMathPreview();
    void onSaveMathTrace();

    void recomputeEqPreview();
    void onSaveEqTrace();

    void onExportIrWav();
    void onToggleWebServer();

private:
    void buildMathTab(QWidget* tab);
    void buildEqTab(QWidget* tab);
    void buildTimePhaseTab(QWidget* tab);
    void buildRemoteTab(QWidget* tab);

    [[nodiscard]] dsp::TraceSpectrumData extractTraceData(int comboIndex) const;

    core::TraceManager* traceManager_{nullptr};
    core::RemoteWebServer* webServer_{nullptr};

    dsp::TransferFunctionFrame lastTfFrame_{};
    bool hasTfFrame_{false};

    QTabWidget* tabs_{nullptr};

    // Tab 1: Vector Math (A ± B)
    QComboBox* cbTraceA_{nullptr};
    QComboBox* cbTraceB_{nullptr};
    QComboBox* cbMathOp_{nullptr};
    QDoubleSpinBox* spDelayA_{nullptr};
    QDoubleSpinBox* spGainA_{nullptr};
    QCheckBox* chkInvA_{nullptr};
    QDoubleSpinBox* spDelayB_{nullptr};
    QDoubleSpinBox* spGainB_{nullptr};
    QCheckBox* chkInvB_{nullptr};
    OsmPreviewPlot* mathPlot_{nullptr};
    dsp::TraceSpectrumData lastMathResult_{};

    // Tab 2: Virtual EQ / Crossover Modeling
    QComboBox* cbEqTrace_{nullptr};
    struct EqStageUi {
        QComboBox* type{nullptr};
        QDoubleSpinBox* freq{nullptr};
        QDoubleSpinBox* gain{nullptr};
        QDoubleSpinBox* q{nullptr};
    };
    std::array<EqStageUi, 3> eqStages_{};
    OsmPreviewPlot* eqPlot_{nullptr};
    dsp::TraceSpectrumData lastEqResult_{};

    // Tab 3: Full-Screen IR (Linear / ETC dB) & Group Delay (ms)
    QComboBox* cbTimeViewMode_{nullptr};
    OsmPreviewPlot* timePlot_{nullptr};

    // Tab 4: Remote Wi-Fi Web API Server
    QSpinBox* spServerPort_{nullptr};
    QPushButton* btnToggleServer_{nullptr};
    QLabel* lblServerStatus_{nullptr};
    QLabel* lblServerUrls_{nullptr};
    QLabel* lblServerRequests_{nullptr};
};

} // namespace pa::ui
