#pragma once

#include "pa_analyzer/dsp/FFTAnalyzer.hpp"

#include <QImage>
#include <QWidget>
#include <array>
#include <cstdint>

namespace pa::ui {

/// Real-time 2D Scrolling Waterfall Spectrograph (Frequency x Time x Color Intensity).
/// Aligns pixel-for-pixel with SpectrumWidget's logarithmic frequency axis and margins.
/// Uses a circular scanline ring buffer in QImage for zero-copy 60 FPS scrolling.
class SpectrogramWidget final : public QWidget {
    Q_OBJECT
public:
    explicit SpectrogramWidget(QWidget* parent = nullptr);

    void setViewRange(double minFreqHz, double maxFreqHz, double minDb, double maxDb);
    void pushSpectrumFrame(const dsp::SpectrumFrame& frame);
    void clearHistory();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void ensureBufferSize();
    void buildColorLut();
    [[nodiscard]] QRgb dbToColor(float db) const noexcept;
    [[nodiscard]] QRect plotRect() const noexcept;

    double minFreqHz_{20.0};
    double maxFreqHz_{20000.0};
    double minDb_{-100.0};
    double maxDb_{0.0};

    QImage waterfall_;
    int headRow_{0}; // Next row to overwrite (newest scanline is drawn at top of waterfall)
    std::array<QRgb, 256> colorLut_{};
};

} // namespace pa::ui
