#pragma once

#include "pa_analyzer/core/Configuration.hpp"
#include "pa_analyzer/dsp/SplMeter.hpp"

#include <QDialog>
#include <QWidget>
#include <functional>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QTimer;

namespace pa::ui {

/// Traffic-Light SPL / Level Show Monitoring HUD Bar (Smaart LE style).
/// Displays LAeq, LAF/LAS, LCF/LCS, and LZpk with Green/Amber/Red traffic-light coloring.
/// Strictly distinguishes calibrated dB SPL from uncalibrated dBFS.
class SplHudWidget final : public QWidget {
    Q_OBJECT
public:
    explicit SplHudWidget(QWidget* parent = nullptr);

    void setThresholds(float warnDb, float limitDb, float warnDbfs = -14.0f, float limitDbfs = -6.0f) noexcept;
    void setCalibrationMode(audio::SplCalibrationMode mode) noexcept;
    void setVisualAlarmEnabled(bool enabled) noexcept { visualAlarmEnabled_ = enabled; update(); }
    void updateSnapshot(const dsp::SplSnapshot& snap);

signals:
    void openDecibelMeterClicked();
    void calibrateClicked();
    void resetLeqClicked();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    dsp::SplSnapshot snap_{};
    audio::SplCalibrationMode calMode_{audio::SplCalibrationMode::UncalibratedDbfs};
    bool visualAlarmEnabled_{true};
    float alarmPhase_{0.0f};
    float warnDb_{95.0f};
    float limitDb_{102.0f};
    float warnDbfs_{-14.0f};
    float limitDbfs_{-6.0f};
    QPushButton* btnOpenMeter_{nullptr};
    QPushButton* btnCalibrate_{nullptr};
    QPushButton* btnResetLeq_{nullptr};
};

/// Guided 94 / 114 dB SPL @ 1 kHz Acoustic Microphone Calibration Wizard,
/// Quick Match with External Handheld Decibel Meter, and Show Alarm Limit Configuration.
class SplCalibrationDialog final : public QDialog {
    Q_OBJECT
public:
    explicit SplCalibrationDialog(const core::AppConfiguration& current,
                                  std::function<float()> readLiveSlowZDbfs,
                                  std::function<float()> readLiveSlowADbfs,
                                  std::function<float()> readLiveSlowCDbfs,
                                  QWidget* parent = nullptr);

    [[nodiscard]] core::AppConfiguration updatedConfiguration() const { return cfg_; }

private slots:
    void onCaptureCalibratorTone();
    void onMatchExternalMeter();
    void onRemoveCalibration();
    void onLiveTick();
    void onAccept();

private:
    void refreshStatusText();

    core::AppConfiguration cfg_;
    std::function<float()> readLiveSlowZDbfs_;
    std::function<float()> readLiveSlowADbfs_;
    std::function<float()> readLiveSlowCDbfs_;

    QComboBox* cbRefTone_{nullptr};
    QLabel* lblLiveDbfs_{nullptr};
    QComboBox* cbExtWeighting_{nullptr};
    QDoubleSpinBox* spExtReadingDb_{nullptr};
    QDoubleSpinBox* spOffsetDb_{nullptr};
    QLabel* lblStatus_{nullptr};

    QComboBox* cbLeqWindow_{nullptr};
    QDoubleSpinBox* spWarnDb_{nullptr};
    QDoubleSpinBox* spLimitDb_{nullptr};
    QDoubleSpinBox* spWarnDbfs_{nullptr};
    QDoubleSpinBox* spLimitDbfs_{nullptr};
    QTimer* liveTimer_{nullptr};
};

} // namespace pa::ui
