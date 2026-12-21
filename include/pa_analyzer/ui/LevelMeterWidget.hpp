#pragma once

#include <QWidget>

namespace pa::ui {

/// Compact real-time input level meter displaying RMS & Peak in dBFS
/// with a clickable clipping latch reset.
class LevelMeterWidget final : public QWidget {
    Q_OBJECT
public:
    explicit LevelMeterWidget(QWidget* parent = nullptr);

    void setLevels(float peakDbfs, float rmsDbfs, bool clipping);

signals:
    void clippingResetRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

private:
    float peakDb_{-140.0f};
    float rmsDb_{-140.0f};
    bool clipping_{false};
};

} // namespace pa::ui
