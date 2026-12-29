#pragma once

#include <QPainter>
#include <QPoint>
#include <QRect>
#include <QString>

namespace pa::ui {

/// Output of a completed rubber-band box-zoom interaction in logarithmic frequency (Hz)
/// and linear amplitude/value (dB / deg) coordinates.
struct BoxZoomResult {
    bool valid{false};
    bool zoomVertical{true};
    double minFreqHz{20.0};
    double maxFreqHz{20000.0};
    double minVal{-100.0};
    double maxVal{0.0};
};

/// Zero-allocation rubber-band box-zoom controller and overlay renderer for acoustic plots.
/// Supports 2D (frequency + dB) or 1D horizontal-only (frequency) selection with live readout.
class ChartBoxZoom final {
public:
    ChartBoxZoom() noexcept = default;

    /// Begins a box-zoom gesture anchored at `pos` (clamped inside `activePlot`).
    void begin(const QPoint& pos, const QRect& activePlot, bool allowVerticalZoom = true) noexcept;

    /// Updates the current drag endpoint (clamped inside `activePlot`) while active.
    void update(const QPoint& pos) noexcept;

    /// Cancels any active selection immediately without applying zoom.
    void cancel() noexcept;

    [[nodiscard]] bool isActive() const noexcept { return active_; }
    [[nodiscard]] QRect activePlot() const noexcept { return activePlot_; }
    [[nodiscard]] bool allowVerticalZoom() const noexcept { return allowVerticalZoom_; }

    /// Normalized rectangle spanning `startPos_` and `currentPos_`.
    [[nodiscard]] QRect selectionRect() const noexcept;

    /// Returns true when active and the selection meets the minimum pixel threshold.
    [[nodiscard]] bool hasMinimumSize(int minPx = 8) const noexcept;

    /// Ends the active gesture and maps the pixel rectangle into logarithmic frequency (Hz)
    /// and linear vertical units, enforcing minimum span and hard boundary limits.
    [[nodiscard]] BoxZoomResult finish(double curMinFreq,
                                       double curMaxFreq,
                                       double curMinVal,
                                       double curMaxVal,
                                       double hardMinFreq,
                                       double hardMaxFreq,
                                       double hardMinVal,
                                       double hardMaxVal,
                                       double minOctavesSpan = 0.12,
                                       double minValSpan = 3.0) noexcept;

    /// Renders the translucent selection box, corner accents, and live range pill overlay.
    void paint(QPainter& p,
               double curMinFreq,
               double curMaxFreq,
               double dispMinVal,
               double dispMaxVal,
               const QString& unitLabel) const;

private:
    bool active_{false};
    bool allowVerticalZoom_{true};
    QRect activePlot_{};
    QPoint startPos_{};
    QPoint currentPos_{};
};

} // namespace pa::ui
