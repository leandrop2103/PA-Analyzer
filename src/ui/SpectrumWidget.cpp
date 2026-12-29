#include "pa_analyzer/ui/SpectrumWidget.hpp"

#include "pa_analyzer/ui/Theme.hpp"
#include "pa_analyzer/ui/UiTr.hpp"

#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>

namespace pa::ui {

namespace {
constexpr int kMarginLeft = 56;
constexpr int kMarginRight = 18;
constexpr int kMarginRightTf = 44; // Extra right margin in TF mode for 0..100% Coherence axis
constexpr int kMarginTop = 26;
constexpr int kMarginBottom = 32;

QString formatFreqLabel(double hz) {
    if (hz >= 1000.0) {
        const double khz = hz / 1000.0;
        if (std::abs(khz - std::round(khz)) < 0.05) {
            return QStringLiteral("%1k").arg(static_cast<int>(std::round(khz)));
        }
        return QStringLiteral("%1k").arg(khz, 0, 'f', 1);
    }
    return QString::number(static_cast<int>(std::round(hz)));
}

QString formatFreqDetailed(double hz) {
    if (hz >= 1000.0) {
        return QStringLiteral("%1 kHz").arg(hz / 1000.0, 0, 'f', 2);
    }
    return QStringLiteral("%1 Hz").arg(hz, 0, 'f', 1);
}
} // namespace

SpectrumWidget::SpectrumWidget(QWidget* parent)
    : QWidget(parent)
    , octaveBands1_(dsp::buildIsoOctaveBands(1))
    , octaveBands3_(dsp::buildIsoOctaveBands(3)) {
    setMouseTracking(true);
    setMinimumSize(640, 280);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setFocusPolicy(Qt::ClickFocus);
}

void SpectrumWidget::clearRulerGuides() {
    rulerGuides_.clearAll();
    guideHover_ = {};
    update();
}

std::vector<PaneScaleSpec> SpectrumWidget::buildGuidePanes() const {
    std::vector<PaneScaleSpec> panes;
    if (viewMode_ == audio::AnalyzerViewMode::TransferFunction) {
        QRect magPlot, phasePlot;
        splitTransferRects(magPlot, phasePlot);
        panes.push_back(PaneScaleSpec{magPlot, GuideDomain::TransferMagDb, tfMinDb_, tfMaxDb_, 0.0, QStringLiteral("dB")});
        panes.push_back(PaneScaleSpec{phasePlot, GuideDomain::TransferPhaseDeg, -180.0, 180.0, 0.0, QStringLiteral("°")});
    } else {
        panes.push_back(PaneScaleSpec{fullPlotRect(), GuideDomain::RtaDb, viewMinDb_, viewMaxDb_,
                                      splCalibrated_ ? static_cast<double>(splOffsetDb_) : 0.0,
                                      splCalibrated_ ? QStringLiteral("dB SPL") : QStringLiteral("dBFS")});
    }
    return panes;
}

void SpectrumWidget::applyBoxZoom() {
    BoxZoomResult r;
    switch (boxTarget_) {
    case BoxTarget::Rta:
        r = boxZoom_.finish(viewMinFreq_, viewMaxFreq_, viewMinDb_, viewMaxDb_,
                            defaultMinFreq_, defaultMaxFreq_, -140.0, 24.0, 0.12, 6.0);
        if (r.valid && r.zoomVertical) {
            viewMinDb_ = r.minVal;
            viewMaxDb_ = r.maxVal;
        }
        break;
    case BoxTarget::TfMag:
        r = boxZoom_.finish(viewMinFreq_, viewMaxFreq_, tfMinDb_, tfMaxDb_,
                            defaultMinFreq_, defaultMaxFreq_, -72.0, 72.0, 0.12, 3.0);
        if (r.valid && r.zoomVertical) {
            tfMinDb_ = r.minVal;
            tfMaxDb_ = r.maxVal;
        }
        break;
    case BoxTarget::TfPhase:
        r = boxZoom_.finish(viewMinFreq_, viewMaxFreq_, -180.0, 180.0,
                            defaultMinFreq_, defaultMaxFreq_, -180.0, 180.0, 0.12, 3.0);
        break;
    }
    if (r.valid) {
        viewMinFreq_ = r.minFreqHz;
        viewMaxFreq_ = r.maxFreqHz;
        invalidateGridCache();
        notifyViewChanged();
    }
    update();
}

void SpectrumWidget::applyHoverCursor() {
    switch (guideHover_.zone) {
    case RulerHoverZone::LeftScaleRuler:
    case RulerHoverZone::VerticalGuide:
        setCursor(Qt::SplitHCursor);
        break;
    case RulerHoverZone::BottomScaleRuler:
    case RulerHoverZone::HorizontalGuide:
        setCursor(Qt::SplitVCursor);
        break;
    default:
        setCursor(cursorInside_ ? Qt::CrossCursor : Qt::ArrowCursor);
        break;
    }
}

void SpectrumWidget::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && fullPlotRect().contains(event->pos())
        && guideHover_.zone != RulerHoverZone::VerticalGuide
        && guideHover_.zone != RulerHoverZone::HorizontalGuide) {
        boxZoom_.cancel();
        resetView();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void SpectrumWidget::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape && (boxZoom_.isActive() || rulerGuides_.isDragging())) {
        boxZoom_.cancel();
        rulerGuides_.cancelDrag();
        applyHoverCursor();
        update();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void SpectrumWidget::setViewMode(audio::AnalyzerViewMode mode) {
    if (viewMode_ != mode) {
        viewMode_ = mode;
        boxZoom_.cancel();
        rulerGuides_.cancelDrag();
        dragging_ = false;
        invalidateGridCache();
        update();
    }
}

void SpectrumWidget::setRtaMode(dsp::RtaMode mode) {
    if (rtaMode_ != mode) {
        rtaMode_ = mode;
        if (hasFrame_) {
            if (rtaMode_ == dsp::RtaMode::Octave1_1) {
                dsp::computeOctaveBandsFromDb(frame_.currentDb.data(), frame_.peakHoldDb.data(),
                                              frame_.numBins, frame_.binWidthHz, frame_.enbwBins, octaveBands1_);
            } else if (rtaMode_ == dsp::RtaMode::Octave1_3) {
                dsp::computeOctaveBandsFromDb(frame_.currentDb.data(), frame_.peakHoldDb.data(),
                                              frame_.numBins, frame_.binWidthHz, frame_.enbwBins, octaveBands3_);
            }
        }
        update();
    }
}

void SpectrumWidget::setSplDisplayCalibration(bool calibrated, float offsetDb) {
    if (splCalibrated_ != calibrated || std::abs(splOffsetDb_ - offsetDb) > 0.01f) {
        splCalibrated_ = calibrated;
        splOffsetDb_ = offsetDb;
        invalidateGridCache();
        update();
    }
}

void SpectrumWidget::setSpectrumFrame(const dsp::SpectrumFrame& frame) {
    frame_ = frame;
    hasFrame_ = (frame.numBins > 2 && frame.binWidthHz > 0.0);
    if (hasFrame_) {
        if (rtaMode_ == dsp::RtaMode::Octave1_1) {
            dsp::computeOctaveBandsFromDb(frame_.currentDb.data(), frame_.peakHoldDb.data(),
                                          frame_.numBins, frame_.binWidthHz, frame_.enbwBins, octaveBands1_);
        } else if (rtaMode_ == dsp::RtaMode::Octave1_3) {
            dsp::computeOctaveBandsFromDb(frame_.currentDb.data(), frame_.peakHoldDb.data(),
                                          frame_.numBins, frame_.binWidthHz, frame_.enbwBins, octaveBands3_);
        }
    }
    if (viewMode_ == audio::AnalyzerViewMode::RtaSpectrum) {
        update();
    }
}

void SpectrumWidget::setTransferFrame(const dsp::TransferFunctionFrame& tfFrame) {
    tfFrame_ = tfFrame;
    hasTfFrame_ = (tfFrame.active && tfFrame.numBins > 2 && tfFrame.binWidthHz > 0.0);
    if (viewMode_ == audio::AnalyzerViewMode::TransferFunction) {
        update();
    }
}

void SpectrumWidget::notifyViewChanged() {
    emit viewRangeChanged(viewMinFreq_, viewMaxFreq_, viewMinDb_, viewMaxDb_);
}

void SpectrumWidget::setDefaultRange(float minFreqHz, float maxFreqHz, float minDb, float maxDb) {
    defaultMinFreq_ = std::clamp(static_cast<double>(minFreqHz), 10.0, 1000.0);
    defaultMaxFreq_ = std::clamp(static_cast<double>(maxFreqHz), 2000.0, 48000.0);
    defaultMinDb_ = std::clamp(static_cast<double>(minDb), -140.0, -20.0);
    defaultMaxDb_ = std::clamp(static_cast<double>(maxDb), defaultMinDb_ + 20.0, 24.0);
    viewMinFreq_ = defaultMinFreq_;
    viewMaxFreq_ = defaultMaxFreq_;
    viewMinDb_ = defaultMinDb_;
    viewMaxDb_ = defaultMaxDb_;
    invalidateGridCache();
    notifyViewChanged();
    update();
}

void SpectrumWidget::setShowPeakHold(bool show) {
    showPeakHold_ = show;
    update();
}

void SpectrumWidget::setPausedOverlay(bool paused) {
    pausedOverlay_ = paused;
    update();
}

void SpectrumWidget::setFeedbackPeaksOverlay(bool enabled, const std::vector<dsp::FeedbackPeak>& peaks) {
    feedbackOverlayEnabled_ = enabled;
    feedbackPeaks_ = peaks;
    update();
}

void SpectrumWidget::zoomIn() {
    const double logMin = std::log10(viewMinFreq_);
    const double logMax = std::log10(viewMaxFreq_);
    const double center = 0.5 * (logMin + logMax);
    const double halfSpan = std::max(0.15, 0.5 * (logMax - logMin) * 0.72);
    viewMinFreq_ = std::max(defaultMinFreq_, std::pow(10.0, center - halfSpan));
    viewMaxFreq_ = std::min(defaultMaxFreq_, std::pow(10.0, center + halfSpan));
    invalidateGridCache();
    notifyViewChanged();
    update();
}

void SpectrumWidget::zoomOut() {
    const double logMin = std::log10(viewMinFreq_);
    const double logMax = std::log10(viewMaxFreq_);
    const double center = 0.5 * (logMin + logMax);
    const double halfSpan = std::min(2.0, 0.5 * (logMax - logMin) * 1.38);
    viewMinFreq_ = std::max(defaultMinFreq_, std::pow(10.0, center - halfSpan));
    viewMaxFreq_ = std::min(defaultMaxFreq_, std::pow(10.0, center + halfSpan));
    invalidateGridCache();
    notifyViewChanged();
    update();
}

void SpectrumWidget::resetView() {
    viewMinFreq_ = defaultMinFreq_;
    viewMaxFreq_ = defaultMaxFreq_;
    viewMinDb_ = defaultMinDb_;
    viewMaxDb_ = defaultMaxDb_;
    tfMinDb_ = -30.0;
    tfMaxDb_ = 30.0;
    invalidateGridCache();
    notifyViewChanged();
    update();
}

void SpectrumWidget::fitToSignal() {
    if (viewMode_ == audio::AnalyzerViewMode::TransferFunction) {
        tfMinDb_ = -24.0;
        tfMaxDb_ = 24.0;
        invalidateGridCache();
        update();
        return;
    }
    if (!hasFrame_) {
        resetView();
        return;
    }
    float peak = -140.0f;
    for (std::size_t k = 1; k < frame_.numBins; ++k) {
        const double f = static_cast<double>(k) * frame_.binWidthHz;
        if (f >= 20.0 && f <= 20000.0) {
            peak = std::max(peak, frame_.peakHoldDb[k]);
            peak = std::max(peak, frame_.currentDb[k]);
        }
    }
    const double top = std::clamp(std::ceil((peak + 8.0) / 10.0) * 10.0, -40.0, 12.0);
    viewMaxDb_ = top;
    viewMinDb_ = std::max(-130.0, top - 90.0);
    invalidateGridCache();
    notifyViewChanged();
    update();
}

QRect SpectrumWidget::fullPlotRect() const noexcept {
    const int mr = (viewMode_ == audio::AnalyzerViewMode::TransferFunction) ? kMarginRightTf : kMarginRight;
    return QRect(kMarginLeft, kMarginTop,
                 std::max(10, width() - kMarginLeft - mr),
                 std::max(10, height() - kMarginTop - kMarginBottom));
}

void SpectrumWidget::splitTransferRects(QRect& outMagRect, QRect& outPhaseRect) const noexcept {
    const QRect full = fullPlotRect();
    constexpr int kGap = 14;
    const int magH = std::max(60, static_cast<int>((full.height() - kGap) * 0.62));
    const int phH  = std::max(40, full.height() - kGap - magH);
    outMagRect   = QRect(full.left(), full.top(), full.width(), magH);
    outPhaseRect = QRect(full.left(), full.top() + magH + kGap, full.width(), phH);
}

void SpectrumWidget::invalidateGridCache() {
    gridDirty_ = true;
}

double SpectrumWidget::freqToX(double freqHz, const QRect& plot) const noexcept {
    const double f = std::clamp(freqHz, 1.0, 100000.0);
    const double logMin = std::log10(viewMinFreq_);
    const double logMax = std::log10(viewMaxFreq_);
    const double norm = (std::log10(f) - logMin) / std::max(1e-6, logMax - logMin);
    return static_cast<double>(plot.left()) + norm * static_cast<double>(plot.width());
}

double SpectrumWidget::xToFreq(double x, const QRect& plot) const noexcept {
    const double norm = std::clamp((x - plot.left()) / std::max(1, plot.width()), 0.0, 1.0);
    const double logMin = std::log10(viewMinFreq_);
    const double logMax = std::log10(viewMaxFreq_);
    return std::pow(10.0, logMin + norm * (logMax - logMin));
}

double SpectrumWidget::valToY(double val, double minVal, double maxVal, const QRect& plot) const noexcept {
    const double norm = (maxVal - val) / std::max(1e-6, maxVal - minVal);
    return static_cast<double>(plot.top()) + norm * static_cast<double>(plot.height());
}

double SpectrumWidget::yToVal(double y, double minVal, double maxVal, const QRect& plot) const noexcept {
    const double norm = std::clamp((y - plot.top()) / std::max(1, plot.height()), 0.0, 1.0);
    return maxVal - norm * (maxVal - minVal);
}

float SpectrumWidget::sampleArrayAtFreq(const float* bins,
                                        std::size_t numBins,
                                        double binWidthHz,
                                        double freqLowHz,
                                        double freqHighHz,
                                        bool useMaxPool) const noexcept {
    if (!bins || binWidthHz <= 0.0 || numBins < 2) {
        return static_cast<float>(viewMinDb_);
    }

    const double maxIdx = static_cast<double>(numBins - 1);
    const double fLo = freqLowHz / binWidthHz;
    const double fHi = freqHighHz / binWidthHz;

    const auto iLo = static_cast<std::size_t>(std::clamp(std::floor(fLo), 0.0, maxIdx));
    const auto iHi = static_cast<std::size_t>(std::clamp(std::ceil(fHi), 0.0, maxIdx));

    if (useMaxPool && iHi > iLo + 1) {
        float maxVal = bins[iLo];
        for (std::size_t i = iLo + 1; i <= iHi; ++i) {
            if (bins[i] > maxVal) maxVal = bins[i];
        }
        return maxVal;
    }

    const double fCenter = 0.5 * (fLo + fHi);
    const auto idx0 = static_cast<std::size_t>(std::clamp(std::floor(fCenter), 0.0, maxIdx - 1));
    const double frac = std::clamp(fCenter - static_cast<double>(idx0), 0.0, 1.0);
    return static_cast<float>(bins[idx0] * (1.0 - frac) + bins[idx0 + 1] * frac);
}

void SpectrumWidget::rebuildGridCache() {
    const qreal dpr = devicePixelRatioF();
    gridCache_ = QPixmap(QSize(static_cast<int>(width() * dpr), static_cast<int>(height() * dpr)));
    gridCache_.setDevicePixelRatio(dpr);
    gridCache_.fill(theme::kBgWindow);

    QPainter p(&gridCache_);
    p.setRenderHint(QPainter::Antialiasing, false);

    QFont labelFont = font();
    labelFont.setPointSizeF(8.0);
    p.setFont(labelFont);

    constexpr std::array<double, 27> kMinorFreqs{
        30, 40, 60, 70, 80, 90,
        150, 300, 400, 600, 700, 800, 900,
        1500, 3000, 4000, 6000, 7000, 8000, 9000,
        12000, 14000, 16000, 18000, 20000, 25000, 30000
    };
    constexpr std::array<double, 13> kMajorFreqs{
        20, 31.5, 50, 63, 100, 125, 200, 250, 500, 1000, 2000, 5000, 10000
    };

    auto drawFreqGrid = [&](const QRect& box, bool drawBottomLabels) {
        p.fillRect(box, QColor("#090C11"));

        p.setPen(theme::kGridMinor);
        for (double f : kMinorFreqs) {
            if (f <= viewMinFreq_ || f >= viewMaxFreq_) continue;
            const int x = static_cast<int>(std::round(freqToX(f, box)));
            p.drawLine(x, box.top(), x, box.bottom());
        }

        int lastLabelX = -100;
        for (double f : kMajorFreqs) {
            if (f < viewMinFreq_ - 0.1 || f > viewMaxFreq_ + 0.1) continue;
            const int x = static_cast<int>(std::round(freqToX(f, box)));
            p.setPen(theme::kGridMajor);
            p.drawLine(x, box.top(), x, box.bottom());

            if (drawBottomLabels && x - lastLabelX >= 36) {
                p.setPen(theme::kTextSecondary);
                p.drawText(x - 24, box.bottom() + 5, 48, 18, Qt::AlignCenter, formatFreqLabel(f));
                lastLabelX = x;
            }
        }
        if (drawBottomLabels && 20000.0 <= viewMaxFreq_ + 1.0 && 20000.0 >= viewMinFreq_) {
            const int x = static_cast<int>(std::round(freqToX(20000.0, box)));
            if (x - lastLabelX >= 30) {
                p.setPen(theme::kTextSecondary);
                p.drawText(x - 24, box.bottom() + 5, 48, 18, Qt::AlignCenter, QStringLiteral("20k"));
            }
        }
    };

    if (viewMode_ == audio::AnalyzerViewMode::RtaSpectrum) {
        const QRect plot = fullPlotRect();
        drawFreqGrid(plot, true);

        const double dispOffset = splCalibrated_ ? static_cast<double>(splOffsetDb_) : 0.0;
        const double dispMin = viewMinDb_ + dispOffset;
        const double dispMax = viewMaxDb_ + dispOffset;
        const double spanDb = dispMax - dispMin;
        const double dbStep = (spanDb > 110.0) ? 20.0 : ((spanDb < 45.0) ? 5.0 : 10.0);
        const double firstDb = std::ceil(dispMin / dbStep) * dbStep;

        for (double db = firstDb; db <= dispMax + 0.01; db += dbStep) {
            const int y = static_cast<int>(std::round(valToY(db, dispMin, dispMax, plot)));
            if (y < plot.top() || y > plot.bottom()) continue;

            const double rawDb = db - dispOffset;
            if (std::abs(rawDb) < 0.01 || std::abs(rawDb + 6.0) < 0.01 || std::abs(db - 94.0) < 0.01) {
                p.setPen(QPen(theme::kRefLine, 1, Qt::DashLine));
            } else {
                p.setPen(theme::kGridMajor);
            }
            p.drawLine(plot.left(), y, plot.right(), y);

            p.setPen(theme::kTextSecondary);
            p.drawText(4, y - 9, kMarginLeft - 10, 18, Qt::AlignRight | Qt::AlignVCenter,
                       QStringLiteral("%1").arg(static_cast<int>(std::round(db))));
        }

        p.setPen(splCalibrated_ ? theme::kAccentGreen : theme::kTextSecondary);
        p.drawText(2, 4, kMarginLeft - 4, 18, Qt::AlignRight | Qt::AlignVCenter,
                   splCalibrated_ ? QStringLiteral("dB SPL") : QStringLiteral("dBFS"));
        p.setPen(theme::kBorder);
        p.drawRect(plot);
    } else {
        // Dual-Channel Transfer Function Split Grid: Upper = Mag + Coherence, Lower = Phase
        QRect magPlot, phasePlot;
        splitTransferRects(magPlot, phasePlot);
        drawFreqGrid(magPlot, false);
        drawFreqGrid(phasePlot, true);

        // Magnitude grid (-30 .. +30 dB) + Coherence right axis (0% .. 100%)
        const double spanDb = tfMaxDb_ - tfMinDb_;
        const double stepDb = (spanDb > 48.0) ? 12.0 : 6.0;
        const double firstDb = std::ceil(tfMinDb_ / stepDb) * stepDb;
        for (double db = firstDb; db <= tfMaxDb_ + 0.01; db += stepDb) {
            const int y = static_cast<int>(std::round(valToY(db, tfMinDb_, tfMaxDb_, magPlot)));
            if (y < magPlot.top() || y > magPlot.bottom()) continue;
            p.setPen(std::abs(db) < 0.01 ? QPen(theme::kRefLine, 1.2, Qt::DashLine) : QPen(theme::kGridMajor));
            p.drawLine(magPlot.left(), y, magPlot.right(), y);
            p.setPen(theme::kTextSecondary);
            const QString prefix = (db > 0.01) ? QStringLiteral("+") : QStringLiteral("");
            p.drawText(4, y - 9, kMarginLeft - 10, 18, Qt::AlignRight | Qt::AlignVCenter,
                       QStringLiteral("%1%2").arg(prefix).arg(static_cast<int>(std::round(db))));
        }

        // Right-side Coherence labels (0%, 50%, 100%)
        p.setPen(QColor("#F48FB1"));
        p.drawText(magPlot.right() + 4, 4, kMarginRightTf - 4, 18, Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Coh"));
        for (int pct : {0, 50, 100}) {
            const int y = static_cast<int>(std::round(valToY(pct, 0.0, 100.0, magPlot)));
            p.drawText(magPlot.right() + 4, y - 8, kMarginRightTf - 6, 16, Qt::AlignLeft | Qt::AlignVCenter,
                       QStringLiteral("%1%").arg(pct));
        }

        p.setPen(theme::kTextSecondary);
        p.drawText(2, 4, kMarginLeft - 6, 18, Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("Mag dB"));

        // Phase grid (-180 .. +180 deg)
        for (int deg : {-180, -90, 0, 90, 180}) {
            const int y = static_cast<int>(std::round(valToY(deg, -180.0, 180.0, phasePlot)));
            if (y < phasePlot.top() || y > phasePlot.bottom()) continue;
            p.setPen(deg == 0 ? QPen(theme::kRefLine, 1.2, Qt::DashLine) : QPen(theme::kGridMajor));
            p.drawLine(phasePlot.left(), y, phasePlot.right(), y);
            p.setPen(theme::kTextSecondary);
            p.drawText(2, y - 9, kMarginLeft - 8, 18, Qt::AlignRight | Qt::AlignVCenter,
                       QStringLiteral("%1°").arg(deg));
        }

        p.setPen(theme::kBorder);
        p.drawRect(magPlot);
        p.drawRect(phasePlot);
    }

    gridDirty_ = false;
}

void SpectrumWidget::resizeEvent(QResizeEvent*) {
    invalidateGridCache();
}

void SpectrumWidget::wheelEvent(QWheelEvent* event) {
    const QRect plot = fullPlotRect();
    const QPointF pos = event->position();
    if (!plot.contains(pos.toPoint())) return;

    const double factor = (event->angleDelta().y() > 0) ? 0.80 : 1.25;

    if (event->modifiers() & Qt::ShiftModifier) {
        if (viewMode_ == audio::AnalyzerViewMode::TransferFunction) {
            const double half = std::clamp((tfMaxDb_ - tfMinDb_) * 0.5 * factor, 6.0, 60.0);
            const double center = 0.5 * (tfMaxDb_ + tfMinDb_);
            tfMinDb_ = center - half;
            tfMaxDb_ = center + half;
        } else {
            const double anchorDb = yToVal(pos.y(), viewMinDb_, viewMaxDb_, plot);
            const double total = std::clamp((viewMaxDb_ - viewMinDb_) * factor, 20.0, 140.0);
            const double ratio = (viewMaxDb_ - anchorDb) / std::max(1e-6, viewMaxDb_ - viewMinDb_);
            viewMaxDb_ = std::clamp(anchorDb + total * ratio, -20.0, 24.0);
            viewMinDb_ = std::clamp(viewMaxDb_ - total, -140.0, viewMaxDb_ - 20.0);
            notifyViewChanged();
        }
    } else {
        const double anchorFreq = xToFreq(pos.x(), plot);
        const double logAnchor = std::log10(anchorFreq);
        const double logMin = std::log10(viewMinFreq_);
        const double logMax = std::log10(viewMaxFreq_);
        const double newMinLog = logAnchor - (logAnchor - logMin) * factor;
        const double newMaxLog = logAnchor + (logMax - logAnchor) * factor;
        const double newSpan = std::clamp(newMaxLog - newMinLog, 0.3, std::log10(defaultMaxFreq_ / defaultMinFreq_));
        const double ratio = (logAnchor - logMin) / std::max(1e-6, logMax - logMin);

        viewMinFreq_ = std::max(defaultMinFreq_, std::pow(10.0, logAnchor - newSpan * ratio));
        viewMaxFreq_ = std::min(defaultMaxFreq_, std::pow(10.0, viewMinFreq_ > defaultMinFreq_
                                    ? (logAnchor + newSpan * (1.0 - ratio))
                                    : (std::log10(viewMinFreq_) + newSpan)));
        notifyViewChanged();
    }

    invalidateGridCache();
    update();
    event->accept();
}

void SpectrumWidget::mousePressEvent(QMouseEvent* event) {
    const QPoint pos = event->pos();
    const QRect full = fullPlotRect();
    const auto panes = buildGuidePanes();
    const bool panModifier = (event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier)) != 0;

    if (dragging_ || rulerGuides_.isDragging()) {
        return; // one gesture at a time
    }

    // 1. Photoshop-style ruler guides: pull from dB/Hz scales or grab an existing guide
    if (event->button() == Qt::LeftButton && !panModifier && !boxZoom_.isActive()) {
        if (rulerGuides_.beginDrag(pos, full, viewMinFreq_, viewMaxFreq_, panes)) {
            guideDragCursor_ = rulerGuides_.isDraggingVertical() ? Qt::SplitHCursor : Qt::SplitVCursor;
            setCursor(guideDragCursor_);
            update();
            event->accept();
            return;
        }
    }

    // 2. Right-click: cancel box selection or delete a guide under the cursor
    if (event->button() == Qt::RightButton) {
        if (boxZoom_.isActive()) {
            boxZoom_.cancel();
            update();
            return;
        }
        if (rulerGuides_.removeGuideAt(pos, full, viewMinFreq_, viewMaxFreq_, panes)) {
            guideHover_ = {};
            applyHoverCursor();
            update();
            return;
        }
    }

    if (!full.contains(pos) || boxZoom_.isActive()) return;

    // 3. Pan: right / middle button or Ctrl/Shift + left drag
    // (a simple right-click without dragging resets the view on release)
    if (event->button() == Qt::RightButton || event->button() == Qt::MiddleButton
        || (event->button() == Qt::LeftButton && panModifier)) {
        dragging_ = true;
        panButton_ = event->button();
        panMoved_ = (event->button() != Qt::RightButton);
        dragStartPos_ = pos;
        dragStartMinFreq_ = viewMinFreq_;
        dragStartMaxFreq_ = viewMaxFreq_;
        dragStartMinDb_ = (viewMode_ == audio::AnalyzerViewMode::TransferFunction) ? tfMinDb_ : viewMinDb_;
        dragStartMaxDb_ = (viewMode_ == audio::AnalyzerViewMode::TransferFunction) ? tfMaxDb_ : viewMaxDb_;
        if (panMoved_) {
            setCursor(Qt::ClosedHandCursor);
        }
        return;
    }

    // 4. Plain left press & hold: rubber-band box zoom
    if (event->button() == Qt::LeftButton) {
        QRect target = full;
        bool allowVertical = true;
        boxTarget_ = BoxTarget::Rta;
        if (viewMode_ == audio::AnalyzerViewMode::TransferFunction) {
            QRect magPlot, phasePlot;
            splitTransferRects(magPlot, phasePlot);
            if (phasePlot.contains(pos)) {
                target = phasePlot;
                allowVertical = false;
                boxTarget_ = BoxTarget::TfPhase;
            } else if (magPlot.contains(pos)) {
                target = magPlot;
                boxTarget_ = BoxTarget::TfMag;
            } else {
                return; // gap between panes
            }
        }
        boxZoom_.begin(pos, target, allowVertical);
        update();
    }
}

void SpectrumWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && rulerGuides_.isDragging()) {
        rulerGuides_.endDrag();
        guideHover_ = rulerGuides_.hitTest(event->pos(), fullPlotRect(), viewMinFreq_, viewMaxFreq_, buildGuidePanes());
        applyHoverCursor();
        update();
        return;
    }
    if (event->button() == Qt::LeftButton && boxZoom_.isActive()) {
        applyBoxZoom();
        return;
    }
    if (dragging_ && event->button() == panButton_) {
        const bool wasRightClick = (panButton_ == Qt::RightButton && !panMoved_);
        dragging_ = false;
        panButton_ = Qt::NoButton;
        panMoved_ = false;
        if (wasRightClick) {
            resetView();
        }
        applyHoverCursor();
    }
}

void SpectrumWidget::mouseMoveEvent(QMouseEvent* event) {
    const QRect full = fullPlotRect();
    cursorPos_ = event->pos();
    cursorInside_ = full.contains(cursorPos_);

    if (rulerGuides_.isDragging()) {
        rulerGuides_.updateDrag(cursorPos_, full, viewMinFreq_, viewMaxFreq_, buildGuidePanes());
        setCursor(guideDragCursor_);
    } else if (boxZoom_.isActive()) {
        boxZoom_.update(cursorPos_);
        setCursor(Qt::CrossCursor);
    } else if (dragging_) {
        if (!panMoved_ && (cursorPos_ - dragStartPos_).manhattanLength() < 5) {
            return;
        }
        if (!panMoved_) {
            panMoved_ = true;
            setCursor(Qt::ClosedHandCursor);
        }
        const double dx = static_cast<double>(event->pos().x() - dragStartPos_.x());
        const double dy = static_cast<double>(event->pos().y() - dragStartPos_.y());

        const double logSpan = std::log10(dragStartMaxFreq_) - std::log10(dragStartMinFreq_);
        const double dLog = -dx / std::max(1, full.width()) * logSpan;
        double newMinLog = std::log10(dragStartMinFreq_) + dLog;
        double newMaxLog = std::log10(dragStartMaxFreq_) + dLog;
        const double hardMinLog = std::log10(defaultMinFreq_);
        const double hardMaxLog = std::log10(defaultMaxFreq_);
        if (newMinLog < hardMinLog) { newMaxLog += (hardMinLog - newMinLog); newMinLog = hardMinLog; }
        if (newMaxLog > hardMaxLog) { newMinLog -= (newMaxLog - hardMaxLog); newMaxLog = hardMaxLog; }
        viewMinFreq_ = std::pow(10.0, newMinLog);
        viewMaxFreq_ = std::pow(10.0, newMaxLog);

        const double dbSpan = dragStartMaxDb_ - dragStartMinDb_;
        const double dDb = dy / std::max(1, full.height()) * dbSpan;
        if (viewMode_ == audio::AnalyzerViewMode::TransferFunction) {
            tfMinDb_ = std::clamp(dragStartMinDb_ + dDb, -72.0, 72.0 - dbSpan);
            tfMaxDb_ = tfMinDb_ + dbSpan;
        } else {
            viewMinDb_ = std::clamp(dragStartMinDb_ + dDb, -140.0, std::max(-140.0, 24.0 - dbSpan));
            viewMaxDb_ = viewMinDb_ + dbSpan;
        }

        invalidateGridCache();
        notifyViewChanged();
    } else {
        guideHover_ = rulerGuides_.hitTest(cursorPos_, full, viewMinFreq_, viewMaxFreq_, buildGuidePanes());
        applyHoverCursor();
    }

    if (cursorInside_) {
        const double f = xToFreq(cursorPos_.x(), full);
        if (viewMode_ == audio::AnalyzerViewMode::TransferFunction && hasTfFrame_) {
            const float mag = sampleArrayAtFreq(tfFrame_.magnitudeDb.data(), tfFrame_.numBins, tfFrame_.binWidthHz, f * 0.995, f * 1.005, false);
            const float ph  = sampleArrayAtFreq(tfFrame_.phaseDeg.data(), tfFrame_.numBins, tfFrame_.binWidthHz, f * 0.995, f * 1.005, false);
            const float coh = sampleArrayAtFreq(tfFrame_.coherence.data(), tfFrame_.numBins, tfFrame_.binWidthHz, f * 0.995, f * 1.005, false);
            emit cursorMoved(trUi("Cursor: %1  |  Mag %2 dB  |  Fase %3°  |  Coh %4%")
                                 .arg(formatFreqDetailed(f))
                                 .arg(mag, 0, 'f', 1)
                                 .arg(ph, 0, 'f', 0)
                                 .arg(coh * 100.0f, 0, 'f', 0),
                             true);
        } else {
            const float offset = splCalibrated_ ? splOffsetDb_ : 0.0f;
            const QString unit = splCalibrated_ ? QStringLiteral("dB SPL") : QStringLiteral("dBFS");
            const float db = hasFrame_
                ? (sampleArrayAtFreq(frame_.currentDb.data(), frame_.numBins, frame_.binWidthHz, f * 0.995, f * 1.005, true) + offset)
                : static_cast<float>(yToVal(cursorPos_.y(), viewMinDb_ + offset, viewMaxDb_ + offset, full));
            emit cursorMoved(trUi("Cursor: %1  |  %2 %3")
                                 .arg(formatFreqDetailed(f))
                                 .arg(db, 0, 'f', 1)
                                 .arg(unit),
                             true);
        }
    } else {
        emit cursorMoved(trUi("Cursor: — Hz  |  —"), false);
    }

    update();
}

void SpectrumWidget::leaveEvent(QEvent*) {
    cursorInside_ = false;
    guideHover_ = {};
    emit cursorMoved(trUi("Cursor: — Hz  |  —"), false);
    update();
}

void SpectrumWidget::paintRtaMode(QPainter& p, const QRect& plot) {
    const float dispOffset = splCalibrated_ ? splOffsetDb_ : 0.0f;
    const double dispMin = viewMinDb_ + dispOffset;
    const double dispMax = viewMaxDb_ + dispOffset;
    const QString unit = splCalibrated_ ? QStringLiteral("dB SPL") : QStringLiteral("dBFS");

    // Top HUD
    QFont hudFont = font();
    hudFont.setPointSizeF(8.5);
    hudFont.setBold(true);
    p.setFont(hudFont);

    int legendX = plot.left() + 8;
    p.setPen(theme::kSpectrumLine);
    p.drawText(legendX, 4, 155, 18, Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("● %1").arg(trUi(dsp::rtaModeName(rtaMode_))));
    legendX += 165;
    if (showPeakHold_) {
        p.setPen(theme::kPeakHoldLine);
        p.drawText(legendX, 4, 100, 18, Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("● Peak Hold"));
        legendX += 96;
    }
    if (traceManager_) {
        for (const auto& tr : traceManager_->traces()) {
            if (!tr.visible || tr.isTransferFunction) continue;
            if (legendX > plot.right() - 340) break;
            p.setPen(tr.color);
            const QString tName = QStringLiteral("● %1").arg(QString::fromStdString(tr.name));
            p.drawText(legendX, 4, 110, 18, Qt::AlignLeft | Qt::AlignVCenter, tName);
            legendX += std::min(110, p.fontMetrics().horizontalAdvance(tName) + 14);
        }
    }

    if (hasFrame_ && frame_.dominantLevelDb > -120.0f) {
        p.setPen(theme::kTextPrimary);
        const QString domText = trUi("Pico: %1 @ %2 %3   |   FFT %4   |   %5 kHz")
            .arg(formatFreqDetailed(frame_.dominantFreqHz))
            .arg(frame_.dominantLevelDb + dispOffset, 0, 'f', 1)
            .arg(unit)
            .arg(frame_.fftSize)
            .arg(frame_.sampleRate / 1000.0, 0, 'f', 1);
        p.drawText(plot.left(), 4, plot.width() - 6, 18, Qt::AlignRight | Qt::AlignVCenter, domText);
    }

    p.save();
    p.setClipRect(plot);
    p.setRenderHint(QPainter::Antialiasing, true);

    // 1. Target Curve overlay (if enabled)
    if (traceManager_ && traceManager_->targetPreset() != core::TargetCurvePreset::Off) {
        QPolygonF targetPoly;
        const int plotW = plot.width();
        targetPoly.reserve(plotW / 2 + 2);
        for (int px = 0; px <= plotW; px += 2) {
            const double x = static_cast<double>(plot.left() + px);
            const double f = xToFreq(x, plot);
            const double yDb = traceManager_->evaluateTargetDb(f) + dispOffset;
            const double y = std::clamp(valToY(yDb, dispMin, dispMax, plot),
                                        static_cast<double>(plot.top()), static_cast<double>(plot.bottom()));
            targetPoly.append(QPointF(x, y));
        }
        p.setPen(QPen(QColor(255, 215, 64, 195), 1.6, Qt::DashLine));
        p.drawPolyline(targetPoly);
    }

    // 2. Saved RTA Traces overlay
    if (traceManager_) {
        const int plotW = plot.width();
        for (const auto& tr : traceManager_->traces()) {
            if (!tr.visible || tr.isTransferFunction || tr.numBins < 2) continue;
            QPolygonF trLine;
            trLine.reserve(plotW + 2);
            for (int px = 0; px <= plotW; ++px) {
                const double x = static_cast<double>(plot.left() + px);
                const float db = sampleArrayAtFreq(tr.magnitudeDb.data(), tr.numBins, tr.binWidthHz,
                                                   xToFreq(x - 0.5, plot), xToFreq(x + 0.5, plot), true) + dispOffset;
                const double y = std::clamp(valToY(db, dispMin, dispMax, plot),
                                            static_cast<double>(plot.top()), static_cast<double>(plot.bottom()));
                trLine.append(QPointF(x, y));
            }
            QColor c = tr.color;
            c.setAlpha(215);
            p.setPen(QPen(c, 1.5));
            p.drawPolyline(trLine);
        }
    }

    // 3. Live RTA Bars (1/1 or 1/3 Octave) OR Continuous Curve
    if (hasFrame_) {
        if (dsp::isBarRtaMode(rtaMode_)) {
            const auto& bands = (rtaMode_ == dsp::RtaMode::Octave1_1) ? octaveBands1_ : octaveBands3_;
            for (const auto& b : bands) {
                if (b.highEdgeHz < viewMinFreq_ || b.lowEdgeHz > viewMaxFreq_) continue;
                const double x0 = std::max(static_cast<double>(plot.left()), freqToX(b.lowEdgeHz, plot) + 1.5);
                const double x1 = std::min(static_cast<double>(plot.right()), freqToX(b.highEdgeHz, plot) - 1.5);
                if (x1 <= x0 + 1.0) continue;

                const double yVal = std::clamp(valToY(b.levelDb + dispOffset, dispMin, dispMax, plot),
                                               static_cast<double>(plot.top()), static_cast<double>(plot.bottom()));
                const QRectF barRect(x0, yVal, x1 - x0, plot.bottom() - yVal);

                QLinearGradient grad(0, plot.top(), 0, plot.bottom());
                grad.setColorAt(0.0, QColor(41, 198, 255, 225));
                grad.setColorAt(1.0, QColor(14, 88, 158, 190));
                p.setBrush(grad);
                p.setPen(QPen(theme::kSpectrumLine, 1.0));
                p.drawRoundedRect(barRect, 2.0, 2.0);

                if (showPeakHold_ && b.peakDb > viewMinDb_) {
                    const double py = std::clamp(valToY(b.peakDb + dispOffset, dispMin, dispMax, plot),
                                                 static_cast<double>(plot.top() + 1), static_cast<double>(plot.bottom() - 1));
                    p.setPen(QPen(theme::kPeakHoldLine, 2.4));
                    p.drawLine(QPointF(x0, py), QPointF(x1, py));
                }
            }
        } else {
            const int plotW = plot.width();
            QPolygonF liveLine;
            liveLine.reserve(plotW + 2);
            QPolygonF peakLine;
            if (showPeakHold_) peakLine.reserve(plotW + 2);

            for (int px = 0; px <= plotW; ++px) {
                const double x = static_cast<double>(plot.left() + px);
                const double fLo = xToFreq(x - 0.5, plot);
                const double fHi = xToFreq(x + 0.5, plot);

                const float liveDb = sampleArrayAtFreq(frame_.currentDb.data(), frame_.numBins, frame_.binWidthHz, fLo, fHi, true) + dispOffset;
                const double liveY = std::clamp(valToY(liveDb, dispMin, dispMax, plot),
                                                static_cast<double>(plot.top()), static_cast<double>(plot.bottom()));
                liveLine.append(QPointF(x, liveY));

                if (showPeakHold_) {
                    const float peakDb = sampleArrayAtFreq(frame_.peakHoldDb.data(), frame_.numBins, frame_.binWidthHz, fLo, fHi, true) + dispOffset;
                    const double peakY = std::clamp(valToY(peakDb, dispMin, dispMax, plot),
                                                    static_cast<double>(plot.top()), static_cast<double>(plot.bottom()));
                    peakLine.append(QPointF(x, peakY));
                }
            }

            if (liveLine.size() > 1) {
                QPainterPath fillPath;
                fillPath.moveTo(plot.left(), plot.bottom());
                for (const auto& pt : liveLine) fillPath.lineTo(pt);
                fillPath.lineTo(plot.right(), plot.bottom());
                fillPath.closeSubpath();

                QLinearGradient grad(0, plot.top(), 0, plot.bottom());
                grad.setColorAt(0.0, theme::kSpectrumFillTop);
                grad.setColorAt(1.0, theme::kSpectrumFillBottom);
                p.fillPath(fillPath, grad);
            }

            if (showPeakHold_ && peakLine.size() > 1) {
                p.setPen(QPen(theme::kPeakHoldLine, 1.4));
                p.drawPolyline(peakLine);
            }
            if (liveLine.size() > 1) {
                p.setPen(QPen(theme::kSpectrumLine, 1.8));
                p.drawPolyline(liveLine);
            }

            if (frame_.dominantFreqHz >= viewMinFreq_ && frame_.dominantFreqHz <= viewMaxFreq_
                && frame_.dominantLevelDb > viewMinDb_ + 2.0f) {
                const double dx = freqToX(frame_.dominantFreqHz, plot);
                const double dy = std::clamp(valToY(frame_.dominantLevelDb + dispOffset, dispMin, dispMax, plot),
                                             static_cast<double>(plot.top() + 8), static_cast<double>(plot.bottom() - 2));
                p.setPen(QPen(theme::kAccentAmber, 1.2));
                p.setBrush(theme::kAccentAmber);
                QPolygonF tri;
                tri << QPointF(dx, dy - 2) << QPointF(dx - 5, dy - 9) << QPointF(dx + 5, dy - 9);
                p.drawPolygon(tri);
            }
        }

        // 4. Pre-Event Feedback Finder Overlay (F1..F5 + ISO 1/3-Octave GEQ fader badges)
        if (feedbackOverlayEnabled_ && !feedbackPeaks_.empty()) {
            QFont badgeFont = font();
            badgeFont.setPointSizeF(7.8);
            badgeFont.setBold(true);
            p.setFont(badgeFont);

            auto formatGeqHz = [](float hz) -> QString {
                if (hz >= 1000.0f) {
                    const float khz = hz / 1000.0f;
                    if (std::abs(khz - std::round(khz)) < 0.04f) {
                        return QStringLiteral("%1k").arg(static_cast<int>(std::round(khz)));
                    }
                    return QStringLiteral("%1k").arg(khz, 0, 'f', 2);
                }
                if (std::abs(hz - std::round(hz)) < 0.08f) {
                    return QString::number(static_cast<int>(std::round(hz)));
                }
                return QString::number(hz, 'f', 1);
            };

            for (std::size_t idx = 0; idx < feedbackPeaks_.size(); ++idx) {
                const auto& pk = feedbackPeaks_[idx];
                if (pk.exactFreqHz < viewMinFreq_ || pk.exactFreqHz > viewMaxFreq_) continue;

                const double fx = freqToX(pk.exactFreqHz, plot);
                const double fy = std::clamp(valToY(pk.levelDb + dispOffset, dispMin, dispMax, plot),
                                             static_cast<double>(plot.top() + 24),
                                             static_cast<double>(plot.bottom() - 4));

                p.setPen(QPen(QColor(255, 64, 129, 170), 1.1, Qt::DotLine));
                p.drawLine(QPointF(fx, plot.top() + 2), QPointF(fx, fy));

                p.setPen(QPen(QColor("#FF4081"), 1.5));
                p.setBrush(QColor("#FF1744"));
                p.drawEllipse(QPointF(fx, fy), 4.0, 4.0);

                const QString tag = QStringLiteral("F%1 %2Hz (GEQ %3)")
                    .arg(idx + 1)
                    .arg(pk.exactFreqHz >= 1000.0f ? QString::number(pk.exactFreqHz, 'f', 0)
                                                   : QString::number(pk.exactFreqHz, 'f', 1))
                    .arg(formatGeqHz(pk.nearestIsoThirdOctaveHz));
                const int tw = p.fontMetrics().horizontalAdvance(tag) + 12;
                const int th = 17;
                int bx = static_cast<int>(std::round(fx)) - tw / 2;
                bx = std::clamp(bx, plot.left() + 3, std::max(plot.left() + 3, plot.right() - tw - 3));
                int by = static_cast<int>(std::round(fy)) - th - 9 - static_cast<int>((idx % 2) * 18);
                if (by < plot.top() + 3) by = plot.top() + 3 + static_cast<int>((idx % 3) * 18);

                const QRect badgeRect(bx, by, tw, th);
                p.setBrush(QColor(42, 10, 24, 232));
                p.setPen(QPen(QColor("#FF4081"), 1.1));
                p.drawRoundedRect(badgeRect, 4.0, 4.0);
                p.setPen(QColor("#FFD0E0"));
                p.drawText(badgeRect, Qt::AlignCenter, tag);
            }
        }

        // Crosshair & tooltip
        if (cursorInside_) {
            const int cx = cursorPos_.x();
            const int cy = cursorPos_.y();
            p.setRenderHint(QPainter::Antialiasing, false);
            p.setPen(QPen(QColor(230, 236, 245, 95), 1, Qt::DashLine));
            p.drawLine(cx, plot.top(), cx, plot.bottom());
            p.drawLine(plot.left(), cy, plot.right(), cy);

            const double f = xToFreq(cx, plot);
            const float liveDb = sampleArrayAtFreq(frame_.currentDb.data(), frame_.numBins, frame_.binWidthHz, f * 0.995, f * 1.005, true) + dispOffset;
            const float peakDb = sampleArrayAtFreq(frame_.peakHoldDb.data(), frame_.numBins, frame_.binWidthHz, f * 0.995, f * 1.005, true) + dispOffset;

            const QString tip = showPeakHold_
                ? trUi("%1\nAtual: %2 %3\nPeak: %4 %3")
                      .arg(formatFreqDetailed(f)).arg(liveDb, 0, 'f', 1).arg(unit).arg(peakDb, 0, 'f', 1)
                : trUi("%1\nAtual: %2 %3")
                      .arg(formatFreqDetailed(f)).arg(liveDb, 0, 'f', 1).arg(unit);

            QFont tipFont = font();
            tipFont.setPointSizeF(8.5);
            p.setFont(tipFont);
            const QRect textBounds = p.fontMetrics().boundingRect(QRect(0, 0, 210, 80), Qt::AlignLeft, tip);
            QRect box(cx + 14, cy - textBounds.height() - 16, textBounds.width() + 18, textBounds.height() + 12);
            if (box.right() > plot.right() - 4) box.moveRight(cx - 14);
            if (box.top() < plot.top() + 4) box.moveTop(cy + 14);

            p.setRenderHint(QPainter::Antialiasing, true);
            p.setBrush(QColor(15, 20, 29, 232));
            p.setPen(QPen(theme::kSpectrumLine, 1.0));
            p.drawRoundedRect(box, 5, 5);
            p.setPen(theme::kTextPrimary);
            p.drawText(box.adjusted(9, 6, -9, -6), Qt::AlignLeft | Qt::AlignVCenter, tip);
        }
    } else {
        p.setPen(theme::kTextSecondary);
        p.drawText(plot, Qt::AlignCenter,
                   trUi("Clique em \"Iniciar Captura\" (Tecla Espaço captura Trace / memória de medição)"));
    }

    p.restore();
}

void SpectrumWidget::paintTransferMode(QPainter& p, const QRect& magPlot, const QRect& phasePlot) {
    QFont hudFont = font();
    hudFont.setPointSizeF(8.5);
    hudFont.setBold(true);
    p.setFont(hudFont);

    p.setPen(theme::kSpectrumLine);
    p.drawText(magPlot.left() + 8, 4, 155, 18, Qt::AlignLeft | Qt::AlignVCenter, trUi("● Magnitude H1 (dB)"));
    p.setPen(QColor("#F06292"));
    p.drawText(magPlot.left() + 150, 4, 130, 18, Qt::AlignLeft | Qt::AlignVCenter, trUi("● Coerência (%)"));
    p.setPen(QColor("#00E676"));
    p.drawText(magPlot.left() + 275, 4, 110, 18, Qt::AlignLeft | Qt::AlignVCenter, trUi("● Fase (°)"));

    if (hasTfFrame_) {
        const auto& de = tfFrame_.delayEstimate;
        const QString delayHud = de.valid
            ? trUi("Delay Total: %1 ms (%2 m)  |  Residual: %3 ms  |  Comp: %4 ms  |  Pol: %5")
                  .arg(de.totalDelayMs, 0, 'f', 2)
                  .arg(de.distanceMeters, 0, 'f', 2)
                  .arg(de.residualDelayMs, 0, 'f', 2)
                  .arg(tfFrame_.compensatedDelayMs, 0, 'f', 2)
                  .arg(de.polarityInverted ? trUi("INVERTIDA (-180°)") : trUi("Normal (+0°)"))
            : trUi("Compensação Ref: %1 ms  |  Aguardando sinal correlacionado nos 2 canais...")
                  .arg(tfFrame_.compensatedDelayMs, 0, 'f', 2);

        p.setPen(de.valid ? theme::kAccentGreen : theme::kTextSecondary);
        p.drawText(magPlot.left(), 4, magPlot.width() - 4, 18, Qt::AlignRight | Qt::AlignVCenter, delayHud);
    }

    if (!hasTfFrame_) {
        p.setPen(theme::kTextSecondary);
        p.drawText(magPlot, Qt::AlignCenter,
                   trUi("Modo Função de Transferência H1(f): conecte Medição (Mic) + Referência (Mesa ou Loopback Gerador) e inicie a captura"));
        p.drawText(phasePlot, Qt::AlignCenter, trUi("Fase (-180° a +180°) com Coherence Blanking"));
        return;
    }

    const int plotW = magPlot.width();

    // ------------------------------------------------------------------
    // Upper Pane: Saved TF Traces + Coherence + Coherence-Blanked Magnitude + Live IR inset
    // ------------------------------------------------------------------
    p.save();
    p.setClipRect(magPlot);
    p.setRenderHint(QPainter::Antialiasing, true);

    if (traceManager_) {
        for (const auto& tr : traceManager_->traces()) {
            if (!tr.visible || !tr.isTransferFunction || tr.numBins < 2) continue;
            QPolygonF trPoly;
            trPoly.reserve(plotW + 2);
            for (int px = 0; px <= plotW; ++px) {
                const double x = static_cast<double>(magPlot.left() + px);
                const float m = sampleArrayAtFreq(tr.magnitudeDb.data(), tr.numBins, tr.binWidthHz,
                                                  xToFreq(x - 0.5, magPlot), xToFreq(x + 0.5, magPlot), false);
                const double y = std::clamp(valToY(m, tfMinDb_, tfMaxDb_, magPlot),
                                            static_cast<double>(magPlot.top()), static_cast<double>(magPlot.bottom()));
                trPoly.append(QPointF(x, y));
            }
            QColor c = tr.color;
            c.setAlpha(190);
            p.setPen(QPen(c, 1.4));
            p.drawPolyline(trPoly);
        }
    }

    // Coherence curve (0% .. 100%)
    QPolygonF cohPoly;
    cohPoly.reserve(plotW + 2);
    for (int px = 0; px <= plotW; ++px) {
        const double x = static_cast<double>(magPlot.left() + px);
        const float coh = sampleArrayAtFreq(tfFrame_.coherence.data(), tfFrame_.numBins, tfFrame_.binWidthHz,
                                            xToFreq(x - 0.5, magPlot), xToFreq(x + 0.5, magPlot), false);
        const double cy = std::clamp(valToY(coh * 100.0, 0.0, 100.0, magPlot),
                                     static_cast<double>(magPlot.top()), static_cast<double>(magPlot.bottom()));
        cohPoly.append(QPointF(x, cy));
    }
    p.setPen(QPen(QColor(240, 98, 146, 150), 1.2));
    p.drawPolyline(cohPoly);

    // Magnitude H1 curve with Coherence Blanking (high alpha where coh >= threshold, dim where low)
    QPointF prevMagPt;
    for (int px = 0; px <= plotW; ++px) {
        const double x = static_cast<double>(magPlot.left() + px);
        const double fLo = xToFreq(x - 0.5, magPlot);
        const double fHi = xToFreq(x + 0.5, magPlot);
        const float mag = sampleArrayAtFreq(tfFrame_.magnitudeDb.data(), tfFrame_.numBins, tfFrame_.binWidthHz, fLo, fHi, false);
        const float coh = sampleArrayAtFreq(tfFrame_.coherence.data(), tfFrame_.numBins, tfFrame_.binWidthHz, fLo, fHi, false);
        const double my = std::clamp(valToY(mag, tfMinDb_, tfMaxDb_, magPlot),
                                     static_cast<double>(magPlot.top()), static_cast<double>(magPlot.bottom()));
        const QPointF pt(x, my);
        if (px > 0) {
            const int alpha = (coh >= coherenceThreshold_) ? 245 : 38;
            p.setPen(QPen(QColor(41, 182, 246, alpha), (coh >= coherenceThreshold_) ? 2.0 : 1.0));
            p.drawLine(prevMagPt, pt);
        }
        prevMagPt = pt;
    }

    // Mini Live Impulse Response (Live IR) inset in top-right corner of Magnitude pane
    if (magPlot.width() > 420 && magPlot.height() > 130 && tfFrame_.delayEstimate.valid) {
        const QRect irBox(magPlot.right() - 176, magPlot.top() + 8, 166, 62);
        p.setBrush(QColor(11, 15, 22, 218));
        p.setPen(QPen(theme::kBorder, 1.0));
        p.drawRoundedRect(irBox, 4, 4);

        const int midY = irBox.center().y() + 4;
        const int centerX = irBox.center().x();
        p.setPen(QColor(255, 255, 255, 35));
        p.drawLine(irBox.left() + 4, midY, irBox.right() - 4, midY);
        p.drawLine(centerX, irBox.top() + 14, centerX, irBox.bottom() - 3);

        QPolygonF irPoly;
        const int irW = irBox.width() - 10;
        irPoly.reserve(irW);
        for (int i = 0; i < irW; ++i) {
            const std::size_t idx = (static_cast<std::size_t>(i) * dsp::kLiveIrPreviewSize) / static_cast<std::size_t>(irW);
            const float v = std::clamp(tfFrame_.liveIr[idx], -1.0f, 1.0f);
            const double y = midY - v * 20.0;
            irPoly.append(QPointF(irBox.left() + 5 + i, y));
        }
        p.setPen(QPen(theme::kAccentAmber, 1.2));
        p.drawPolyline(irPoly);

        QFont irFont = font();
        irFont.setPointSizeF(7.2);
        irFont.setBold(true);
        p.setFont(irFont);
        p.setPen(theme::kTextSecondary);
        p.drawText(irBox.adjusted(6, 2, -6, 0), Qt::AlignTop | Qt::AlignLeft,
                   QStringLiteral("LIVE IR (Δ %1 ms)").arg(tfFrame_.delayEstimate.residualDelayMs, 0, 'f', 2));
    }

    p.restore();

    // ------------------------------------------------------------------
    // Lower Pane: Wrapped Phase (-180 .. +180 deg) with wrap suppression & Coherence Blanking
    // ------------------------------------------------------------------
    p.save();
    p.setClipRect(phasePlot);
    p.setRenderHint(QPainter::Antialiasing, true);

    if (traceManager_) {
        for (const auto& tr : traceManager_->traces()) {
            if (!tr.visible || !tr.isTransferFunction || tr.phaseDeg.size() < 2) continue;
            QPointF prevPt;
            float prevDeg = 0.0f;
            for (int px = 0; px <= plotW; ++px) {
                const double x = static_cast<double>(phasePlot.left() + px);
                const float deg = sampleArrayAtFreq(tr.phaseDeg.data(), tr.numBins, tr.binWidthHz,
                                                    xToFreq(x - 0.5, phasePlot), xToFreq(x + 0.5, phasePlot), false);
                const QPointF pt(x, valToY(deg, -180.0, 180.0, phasePlot));
                if (px > 0 && std::abs(deg - prevDeg) < 150.0f) {
                    QColor c = tr.color;
                    c.setAlpha(155);
                    p.setPen(QPen(c, 1.2));
                    p.drawLine(prevPt, pt);
                }
                prevPt = pt;
                prevDeg = deg;
            }
        }
    }

    QPointF prevPhPt;
    float prevPhDeg = 0.0f;
    for (int px = 0; px <= plotW; ++px) {
        const double x = static_cast<double>(phasePlot.left() + px);
        const double fLo = xToFreq(x - 0.5, phasePlot);
        const double fHi = xToFreq(x + 0.5, phasePlot);
        const float deg = sampleArrayAtFreq(tfFrame_.phaseDeg.data(), tfFrame_.numBins, tfFrame_.binWidthHz, fLo, fHi, false);
        const float coh = sampleArrayAtFreq(tfFrame_.coherence.data(), tfFrame_.numBins, tfFrame_.binWidthHz, fLo, fHi, false);
        const double py = std::clamp(valToY(deg, -180.0, 180.0, phasePlot),
                                     static_cast<double>(phasePlot.top()), static_cast<double>(phasePlot.bottom()));
        const QPointF pt(x, py);

        // Skip vertical wrap-around jump when phase crosses +-180 deg boundary
        if (px > 0 && std::abs(deg - prevPhDeg) < 155.0f) {
            const int alpha = (coh >= coherenceThreshold_) ? 240 : 32;
            p.setPen(QPen(QColor(0, 230, 118, alpha), (coh >= coherenceThreshold_) ? 1.8 : 1.0));
            p.drawLine(prevPhPt, pt);
        }
        prevPhPt = pt;
        prevPhDeg = deg;
    }

    p.restore();

    // Shared crosshair across both panes
    if (cursorInside_) {
        const int cx = cursorPos_.x();
        p.setPen(QPen(QColor(230, 236, 245, 90), 1, Qt::DashLine));
        p.drawLine(cx, magPlot.top(), cx, phasePlot.bottom());

        const double f = xToFreq(cx, magPlot);
        const float mag = sampleArrayAtFreq(tfFrame_.magnitudeDb.data(), tfFrame_.numBins, tfFrame_.binWidthHz, f * 0.995, f * 1.005, false);
        const float ph  = sampleArrayAtFreq(tfFrame_.phaseDeg.data(), tfFrame_.numBins, tfFrame_.binWidthHz, f * 0.995, f * 1.005, false);
        const float coh = sampleArrayAtFreq(tfFrame_.coherence.data(), tfFrame_.numBins, tfFrame_.binWidthHz, f * 0.995, f * 1.005, false);

        const QString tip = trUi("%1\nMag: %2%3 dB\nFase: %4°\nCoerência: %5%")
            .arg(formatFreqDetailed(f))
            .arg(mag >= 0.0f ? "+" : "")
            .arg(mag, 0, 'f', 1)
            .arg(ph, 0, 'f', 1)
            .arg(coh * 100.0f, 0, 'f', 0);

        QFont tipFont = font();
        tipFont.setPointSizeF(8.5);
        p.setFont(tipFont);
        const QRect tb = p.fontMetrics().boundingRect(QRect(0, 0, 200, 100), Qt::AlignLeft, tip);
        QRect box(cx + 14, std::max(magPlot.top() + 8, cursorPos_.y() - tb.height() - 12), tb.width() + 18, tb.height() + 12);
        if (box.right() > magPlot.right() - 4) box.moveRight(cx - 14);

        p.setRenderHint(QPainter::Antialiasing, true);
        p.setBrush(QColor(15, 20, 29, 235));
        p.setPen(QPen(theme::kSpectrumLine, 1.0));
        p.drawRoundedRect(box, 5, 5);
        p.setPen(theme::kTextPrimary);
        p.drawText(box.adjusted(9, 6, -9, -6), Qt::AlignLeft | Qt::AlignVCenter, tip);
    }
}

void SpectrumWidget::paintEvent(QPaintEvent*) {
    if (gridDirty_ || gridCache_.isNull()) {
        rebuildGridCache();
    }

    QPainter p(this);
    p.drawPixmap(0, 0, gridCache_);

    if (viewMode_ == audio::AnalyzerViewMode::RtaSpectrum) {
        paintRtaMode(p, fullPlotRect());
    } else {
        QRect magPlot, phasePlot;
        splitTransferRects(magPlot, phasePlot);
        paintTransferMode(p, magPlot, phasePlot);
    }

    // Photoshop-style ruler accents + guide lines
    {
        const QRect full = fullPlotRect();
        const auto panes = buildGuidePanes();
        rulerGuides_.paintRulerAccents(p, full, guideHover_.zone);
        rulerGuides_.paintGuides(p, full, viewMinFreq_, viewMaxFreq_, panes, guideHover_);
    }

    // Rubber-band box zoom overlay
    if (boxZoom_.isActive()) {
        switch (boxTarget_) {
        case BoxTarget::Rta: {
            const double off = splCalibrated_ ? static_cast<double>(splOffsetDb_) : 0.0;
            boxZoom_.paint(p, viewMinFreq_, viewMaxFreq_, viewMinDb_ + off, viewMaxDb_ + off,
                           splCalibrated_ ? QStringLiteral("dB SPL") : QStringLiteral("dBFS"));
            break;
        }
        case BoxTarget::TfMag:
            boxZoom_.paint(p, viewMinFreq_, viewMaxFreq_, tfMinDb_, tfMaxDb_, QStringLiteral("dB"));
            break;
        case BoxTarget::TfPhase:
            boxZoom_.paint(p, viewMinFreq_, viewMaxFreq_, -180.0, 180.0, QStringLiteral("°"));
            break;
        }
    }

    if (pausedOverlay_) {
        const QRect plot = fullPlotRect();
        p.setRenderHint(QPainter::Antialiasing, true);
        QRect badge(plot.center().x() - 78, plot.top() + 16, 156, 30);
        p.setBrush(QColor(94, 67, 0, 225));
        p.setPen(QPen(theme::kAccentAmber, 1.5));
        p.drawRoundedRect(badge, 6, 6);
        QFont f = font();
        f.setBold(true);
        f.setPointSizeF(9.5);
        p.setFont(f);
        p.setPen(QColor("#FFF3CC"));
        p.drawText(badge, Qt::AlignCenter, trUi("ANÁLISE PAUSADA"));
    }
}

} // namespace pa::ui
