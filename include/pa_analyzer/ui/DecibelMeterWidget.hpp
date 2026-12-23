#pragma once

#include "pa_analyzer/core/Configuration.hpp"
#include "pa_analyzer/dsp/SplMeter.hpp"

#include <QDateTime>
#include <QWidget>
#include <deque>
#include <string>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QPushButton;

namespace pa::ui {

struct SplHistoryPoint {
    qint64 epochMs{0};
    double elapsedSec{0.0};
    float primaryDb{-140.0f};
    float fastADb{-140.0f};
    float slowADb{-140.0f};
    float leqADb{-140.0f};
    float fastCDb{-140.0f};
    float slowCDb{-140.0f};
    float leqCDb{-140.0f};
    float peakCDb{-140.0f};
    float limitDb{102.0f};
    bool exceeded{false};
};

class DecibelMeterCanvas;

/// Dedicated FOH Sound Level Meter (Decibelímetro / Sonômetro Profissional):
///   - Giant high-contrast numeric readout + 230° radial speedometer arc gauge
///   - User-configurable Warning & Alarm Limit spinboxes right on the control bar
///   - High-visibility pulsing red strobe visual alarm + exceedance counter & timer
///   - Session MIN / LEQ / MAX / PEAK + Sub-vs-Vocal balance (dBC - dBA)
///   - Live scrolling SPL time-history logger (1 min / 5 min / 15 min) + CSV export
class DecibelMeterWidget final : public QWidget {
    Q_OBJECT
public:
    explicit DecibelMeterWidget(bool showDetachButton, QWidget* parent = nullptr);

    void applyConfiguration(const core::AppConfiguration& cfg);
    void pushSnapshot(const dsp::SplSnapshot& snap, float dtSec);
    void resetSessionStats();

    [[nodiscard]] const dsp::SplAlarmSessionTracker& sessionTracker() const noexcept { return tracker_; }
    [[nodiscard]] bool exportHistoryCsv(const std::string& filePath) const;

signals:
    void configurationEdited(const core::AppConfiguration& updated);
    void calibrateRequested();
    void resetSessionRequested();
    void detachWindowRequested();

private slots:
    void onMetricChanged(int index);
    void onWarnSpinChanged(double val);
    void onLimitSpinChanged(double val);
    void onAlarmToggled(bool checked);
    void onHistorySpanChanged(int index);
    void onExportCsvClicked();

private:
    void syncThresholdSpinBoxes();
    [[nodiscard]] float activeWarnThreshold() const noexcept;
    [[nodiscard]] float activeLimitThreshold() const noexcept;

    core::AppConfiguration cfg_{};
    bool updatingControls_{false};

    dsp::SplSnapshot lastSnap_{};
    dsp::SplAlarmSessionTracker tracker_;
    std::deque<SplHistoryPoint> history_;
    double elapsedSec_{0.0};
    float historySampleAccumSec_{0.0f};
    float alarmAnimPhase_{0.0f};

    QComboBox* cbMetric_{nullptr};
    QDoubleSpinBox* spWarnLimit_{nullptr};
    QDoubleSpinBox* spAlarmLimit_{nullptr};
    QCheckBox* chkVisualAlarm_{nullptr};
    QComboBox* cbHistorySpan_{nullptr};
    QPushButton* btnCalibrate_{nullptr};
    QPushButton* btnResetStats_{nullptr};
    QPushButton* btnExportCsv_{nullptr};
    QPushButton* btnDetach_{nullptr};

    DecibelMeterCanvas* canvas_{nullptr};

    friend class DecibelMeterCanvas;
};

} // namespace pa::ui
