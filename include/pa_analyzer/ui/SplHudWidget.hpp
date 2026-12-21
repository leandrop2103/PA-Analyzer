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

    void setThresholds(float warnDb, float limitDb) noexcept;
    void updateSnapshot(const dsp::SplSnapshot& snap);

signals:
    void calibrateClicked();
    void resetLeqClicked();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    dsp::SplSnapshot snap_{};
    float warnDb_{98.0f};
    float limitDb_{103.0f};
    QPushButton* btnCalibrate_{nullptr};
    QPushButton* btnResetLeq_{nullptr};
};

/// Guided 94 / 114 dB SPL @ 1 kHz Acoustic Microphone Calibration Wizard + Show Limit Configuration.
class SplCalibrationDialog final : public QDialog {
    Q_OBJECT
public:
    explicit SplCalibrationDialog(const core::AppConfiguration& current,
                                  std::function<float()> readLiveSlowZDbfs,
                                  QWidget* parent = nullptr);

    [[nodiscard]] core::AppConfiguration updatedConfiguration() const { return cfg_; }

private slots:
    void onCaptureCalibratorTone();
    void onRemoveCalibration();
    void onLiveTick();
    void onAccept();

private:
    core::AppConfiguration cfg_;
    std::function<float()> readLiveSlowZDbfs_;

    QComboBox* cbRefTone_{nullptr};
    QLabel* lblLiveDbfs_{nullptr};
    QDoubleSpinBox* spOffsetDb_{nullptr};
    QLabel* lblStatus_{nullptr};

    QComboBox* cbLeqWindow_{nullptr};
    QDoubleSpinBox* spWarnDb_{nullptr};
    QDoubleSpinBox* spLimitDb_{nullptr};
    QTimer* liveTimer_{nullptr};
};

} // namespace pa::ui
