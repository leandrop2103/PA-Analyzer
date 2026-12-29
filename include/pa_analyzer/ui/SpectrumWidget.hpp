#pragma once

#include "pa_analyzer/audio/AudioTypes.hpp"
#include "pa_analyzer/core/TraceManager.hpp"
#include "pa_analyzer/dsp/FFTAnalyzer.hpp"
#include "pa_analyzer/dsp/FractionalOctave.hpp"
#include "pa_analyzer/dsp/PaAlignmentTools.hpp"
#include "pa_analyzer/dsp/TransferFunctionAnalyzer.hpp"
#include "pa_analyzer/ui/ChartBoxZoom.hpp"
#include "pa_analyzer/ui/ChartRulerGuides.hpp"

#include <QPixmap>
#include <QPoint>
#include <QWidget>
#include <vector>

namespace pa::ui {

/// High-performance 60 FPS Acoustic Analyzer Plot Widget (Qt 6):
///   - Mode 1 (RTA / Spectrum): Narrowband/Smoothed FFT or 1/1 & 1/3 Octave RTA Bars,
///     Peak Hold, Saved Traces, Target Curve, and dBFS / calibrated dB SPL scale.
///   - Mode 2 (Dual-Channel Transfer Function): Split Magnitude (-30..+30 dB) + Coherence (0..100%)
///     upper pane and Wrapped Phase (-180..+180 deg) lower pane with Coherence Blanking & Live IR inset.
class SpectrumWidget final : public QWidget {
    Q_OBJECT
public:
    explicit SpectrumWidget(QWidget* parent = nullptr);

    void setViewMode(audio::AnalyzerViewMode mode);
    [[nodiscard]] audio::AnalyzerViewMode viewMode() const noexcept { return viewMode_; }

    void setRtaMode(dsp::RtaMode mode);
    [[nodiscard]] dsp::RtaMode rtaMode() const noexcept { return rtaMode_; }

    void setCoherenceThreshold(float threshold) noexcept { coherenceThreshold_ = threshold; update(); }
    void setSplDisplayCalibration(bool calibrated, float offsetDb);
    void setTraceManager(const core::TraceManager* manager) noexcept { traceManager_ = manager; update(); }

    void setSpectrumFrame(const dsp::SpectrumFrame& frame);
    void setTransferFrame(const dsp::TransferFunctionFrame& tfFrame);

    void setDefaultRange(float minFreqHz, float maxFreqHz, float minDb, float maxDb);
    void setShowPeakHold(bool show);
    void setPausedOverlay(bool paused);
    void setFeedbackPeaksOverlay(bool enabled, const std::vector<dsp::FeedbackPeak>& peaks);

    [[nodiscard]] double currentMinFreq() const noexcept { return viewMinFreq_; }
    [[nodiscard]] double currentMaxFreq() const noexcept { return viewMaxFreq_; }
    [[nodiscard]] double currentMinDb() const noexcept { return viewMinDb_; }
    [[nodiscard]] double currentMaxDb() const noexcept { return viewMaxDb_; }

    void zoomIn();
    void zoomOut();
    void resetView();
    void fitToSignal();
    void clearRulerGuides();
    [[nodiscard]] bool hasRulerGuides() const noexcept { return rulerGuides_.hasGuides(); }

signals:
    void cursorMoved(const QString& formattedReadout, bool insidePlot);
    void viewRangeChanged(double minFreqHz, double maxFreqHz, double minDb, double maxDb);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    QRect fullPlotRect() const noexcept;
    void splitTransferRects(QRect& outMagRect, QRect& outPhaseRect) const noexcept;
    void invalidateGridCache();
    void rebuildGridCache();
    void notifyViewChanged();
    [[nodiscard]] std::vector<PaneScaleSpec> buildGuidePanes() const;
    void applyBoxZoom();
    void applyHoverCursor();

    void paintRtaMode(QPainter& p, const QRect& plot);
    void paintTransferMode(QPainter& p, const QRect& magPlot, const QRect& phasePlot);

    [[nodiscard]] double freqToX(double freqHz, const QRect& plot) const noexcept;
    [[nodiscard]] double xToFreq(double x, const QRect& plot) const noexcept;
    [[nodiscard]] double valToY(double val, double minVal, double maxVal, const QRect& plot) const noexcept;
    [[nodiscard]] double yToVal(double y, double minVal, double maxVal, const QRect& plot) const noexcept;

    [[nodiscard]] float sampleArrayAtFreq(const float* bins,
                                          std::size_t numBins,
                                          double binWidthHz,
                                          double freqLowHz,
                                          double freqHighHz,
                                          bool useMaxPool) const noexcept;

    audio::AnalyzerViewMode viewMode_{audio::AnalyzerViewMode::RtaSpectrum};
    dsp::RtaMode rtaMode_{dsp::RtaMode::RawFft};
    float coherenceThreshold_{0.35f};
    bool splCalibrated_{false};
    float splOffsetDb_{0.0f};
    const core::TraceManager* traceManager_{nullptr};

    dsp::SpectrumFrame frame_{};
    dsp::TransferFunctionFrame tfFrame_{};
    std::vector<dsp::OctaveBand> octaveBands1_;
    std::vector<dsp::OctaveBand> octaveBands3_;

    bool hasFrame_{false};
    bool hasTfFrame_{false};
    bool showPeakHold_{true};
    bool pausedOverlay_{false};
    bool feedbackOverlayEnabled_{false};
    std::vector<dsp::FeedbackPeak> feedbackPeaks_;

    // Default & current view bounds (stored in dBFS; SPL offset applied at display boundary)
    double defaultMinFreq_{20.0};
    double defaultMaxFreq_{20000.0};
    double defaultMinDb_{-100.0};
    double defaultMaxDb_{0.0};

    double viewMinFreq_{20.0};
    double viewMaxFreq_{20000.0};
    double viewMinDb_{-100.0};
    double viewMaxDb_{0.0};

    // Transfer Function vertical span (centered around 0 dB)
    double tfMinDb_{-30.0};
    double tfMaxDb_{30.0};

    QPixmap gridCache_;
    bool gridDirty_{true};

    bool cursorInside_{false};
    QPoint cursorPos_;
    bool dragging_{false};
    QPoint dragStartPos_;
    double dragStartMinFreq_{20.0};
    double dragStartMaxFreq_{20000.0};
    double dragStartMinDb_{-100.0};
    double dragStartMaxDb_{0.0};
    Qt::MouseButton panButton_{Qt::NoButton};
    bool panMoved_{false};

    // Rubber-band Box Zoom (left-drag inside plot)
    enum class BoxTarget { Rta, TfMag, TfPhase };
    ChartBoxZoom boxZoom_;
    BoxTarget boxTarget_{BoxTarget::Rta};

    // Photoshop-style ruler guides (drag out of dB / Hz scales)
    ChartRulerGuides rulerGuides_;
    GuideHitResult guideHover_{};
    Qt::CursorShape guideDragCursor_{Qt::SplitHCursor};
};

} // namespace pa::ui
