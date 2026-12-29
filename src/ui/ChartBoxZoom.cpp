#include "pa_analyzer/ui/ChartBoxZoom.hpp"

#include <QColor>
#include <QFont>
#include <QFontMetrics>
#include <QLineF>
#include <QPen>
#include <QPointF>
#include <QRectF>

#include <algorithm>
#include <cmath>

namespace pa::ui {

namespace {

[[nodiscard]] QPoint clampToRect(const QPoint& pos, const QRect& r) noexcept
{
    const int x = std::clamp(pos.x(), r.left(), std::max(r.left(), r.right()));
    const int y = std::clamp(pos.y(), r.top(), std::max(r.top(), r.bottom()));
    return {x, y};
}

/// Enforces a minimum span (expanding symmetrically about the centre) and then fits the
/// range inside [hardLo, hardHi], preserving the span whenever it fits.
void fitRange(double& lo, double& hi, double minSpan, double hardLo, double hardHi) noexcept
{
    if (hi < lo) {
        std::swap(lo, hi);
    }
    if (hardHi < hardLo) {
        std::swap(hardLo, hardHi);
    }
    minSpan = std::max(0.0, minSpan);

    if ((hi - lo) < minSpan) {
        const double c = 0.5 * (lo + hi);
        lo = c - 0.5 * minSpan;
        hi = c + 0.5 * minSpan;
    }

    const double span = hi - lo;
    const double hardSpan = hardHi - hardLo;
    if (span >= hardSpan) {
        lo = hardLo;
        hi = hardHi;
        return;
    }
    if (lo < hardLo) {
        lo = hardLo;
        hi = hardLo + span;
    } else if (hi > hardHi) {
        hi = hardHi;
        lo = hardHi - span;
    }
}

[[nodiscard]] QString formatFreq(double hz)
{
    if (hz >= 1000.0) {
        return QString::asprintf("%.2f kHz", hz / 1000.0);
    }
    return QString::asprintf("%.1f Hz", hz);
}

[[nodiscard]] double safeLog10(double v) noexcept
{
    return std::log10(std::max(v, 1e-9));
}

} // namespace

void ChartBoxZoom::begin(const QPoint& pos, const QRect& activePlot, bool allowVerticalZoom) noexcept
{
    active_ = true;
    activePlot_ = activePlot;
    allowVerticalZoom_ = allowVerticalZoom;
    startPos_ = clampToRect(pos, activePlot_);
    currentPos_ = startPos_;
}

void ChartBoxZoom::update(const QPoint& pos) noexcept
{
    if (!active_) {
        return;
    }
    currentPos_ = clampToRect(pos, activePlot_);
}

void ChartBoxZoom::cancel() noexcept
{
    active_ = false;
}

QRect ChartBoxZoom::selectionRect() const noexcept
{
    return QRect(QPoint(std::min(startPos_.x(), currentPos_.x()), std::min(startPos_.y(), currentPos_.y())),
                 QPoint(std::max(startPos_.x(), currentPos_.x()), std::max(startPos_.y(), currentPos_.y())));
}

bool ChartBoxZoom::hasMinimumSize(int minPx) const noexcept
{
    if (!active_) {
        return false;
    }
    const QRect sel = selectionRect();
    if (sel.width() < minPx) {
        return false;
    }
    return allowVerticalZoom_ ? (sel.height() >= minPx) : true;
}

BoxZoomResult ChartBoxZoom::finish(double curMinFreq,
                                   double curMaxFreq,
                                   double curMinVal,
                                   double curMaxVal,
                                   double hardMinFreq,
                                   double hardMaxFreq,
                                   double hardMinVal,
                                   double hardMaxVal,
                                   double minOctavesSpan,
                                   double minValSpan) noexcept
{
    const bool valid = hasMinimumSize(8) && activePlot_.width() > 1 && activePlot_.height() > 1;
    active_ = false;
    if (!valid) {
        return BoxZoomResult{};
    }

    const QRect sel = selectionRect();
    const QRect& plot = activePlot_;

    BoxZoomResult r;
    r.valid = true;

    // --- Frequency (logarithmic) ---------------------------------------------------------
    const double pw = static_cast<double>(plot.width());
    const double normL = std::clamp((sel.left() - plot.left()) / pw, 0.0, 1.0);
    const double normR = std::clamp((sel.right() - plot.left()) / pw, 0.0, 1.0);

    const double logMin = safeLog10(curMinFreq);
    const double logMax = safeLog10(curMaxFreq);
    double logL = logMin + normL * (logMax - logMin);
    double logR = logMin + normR * (logMax - logMin);

    fitRange(logL, logR, minOctavesSpan * std::log10(2.0), safeLog10(hardMinFreq), safeLog10(hardMaxFreq));
    r.minFreqHz = std::pow(10.0, logL);
    r.maxFreqHz = std::pow(10.0, logR);

    // --- Vertical (linear) ---------------------------------------------------------------
    if (allowVerticalZoom_) {
        const double ph = static_cast<double>(plot.height());
        const double range = curMaxVal - curMinVal;
        const double normT = std::clamp((sel.top() - plot.top()) / ph, 0.0, 1.0);
        const double normB = std::clamp((sel.bottom() - plot.top()) / ph, 0.0, 1.0);
        double maxVal = curMaxVal - normT * range;
        double minVal = curMaxVal - normB * range;
        fitRange(minVal, maxVal, minValSpan, hardMinVal, hardMaxVal);
        r.zoomVertical = true;
        r.minVal = minVal;
        r.maxVal = maxVal;
    } else {
        r.zoomVertical = false;
        r.minVal = curMinVal;
        r.maxVal = curMaxVal;
    }
    return r;
}

void ChartBoxZoom::paint(QPainter& p,
                         double curMinFreq,
                         double curMaxFreq,
                         double dispMinVal,
                         double dispMaxVal,
                         const QString& unitLabel) const
{
    if (!active_) {
        return;
    }

    static const QColor kAccent(0x29, 0xB6, 0xF6);
    static const QColor kFill(41, 182, 246, 38);
    static const QColor kPillBg(11, 15, 22, 232);
    static const QColor kPillText(0xE6, 0xF7, 0xFF);

    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);

    QRect sel = selectionRect();
    if (!allowVerticalZoom_) {
        sel.setTop(activePlot_.top());
        sel.setBottom(activePlot_.bottom());
    }
    const QRectF box(QPointF(sel.left(), sel.top()), QPointF(sel.right(), sel.bottom()));

    // Fill + dashed border.
    p.setPen(Qt::NoPen);
    p.setBrush(kFill);
    p.drawRect(box);

    QPen dash(kAccent, 1.2, Qt::DashLine);
    p.setPen(dash);
    p.setBrush(Qt::NoBrush);
    p.drawRect(box);

    // Solid corner accents.
    const double cl = std::min({6.0, box.width(), box.height()});
    QPen corner(kAccent, 2.0, Qt::SolidLine, Qt::SquareCap);
    p.setPen(corner);
    const QLineF corners[8] = {
        {box.topLeft(), box.topLeft() + QPointF(cl, 0.0)},
        {box.topLeft(), box.topLeft() + QPointF(0.0, cl)},
        {box.topRight(), box.topRight() + QPointF(-cl, 0.0)},
        {box.topRight(), box.topRight() + QPointF(0.0, cl)},
        {box.bottomLeft(), box.bottomLeft() + QPointF(cl, 0.0)},
        {box.bottomLeft(), box.bottomLeft() + QPointF(0.0, -cl)},
        {box.bottomRight(), box.bottomRight() + QPointF(-cl, 0.0)},
        {box.bottomRight(), box.bottomRight() + QPointF(0.0, -cl)},
    };
    p.drawLines(corners, 8);

    // Live range readout pill.
    if (hasMinimumSize(8) && activePlot_.width() > 1 && activePlot_.height() > 1) {
        const QRect sr = selectionRect();
        const QRect& plot = activePlot_;
        const double pw = static_cast<double>(plot.width());
        const double normL = std::clamp((sr.left() - plot.left()) / pw, 0.0, 1.0);
        const double normR = std::clamp((sr.right() - plot.left()) / pw, 0.0, 1.0);
        const double logMin = safeLog10(curMinFreq);
        const double logMax = safeLog10(curMaxFreq);
        const double f1 = std::pow(10.0, logMin + normL * (logMax - logMin));
        const double f2 = std::pow(10.0, logMin + normR * (logMax - logMin));

        QString text = formatFreq(f1) + QString::fromUtf8(" \u2013 ") + formatFreq(f2);
        if (allowVerticalZoom_) {
            const double ph = static_cast<double>(plot.height());
            const double range = dispMaxVal - dispMinVal;
            const double normT = std::clamp((sr.top() - plot.top()) / ph, 0.0, 1.0);
            const double normB = std::clamp((sr.bottom() - plot.top()) / ph, 0.0, 1.0);
            const double vTop = dispMaxVal - normT * range;
            const double vBot = dispMaxVal - normB * range;
            text += QString::asprintf("  |  %.1f .. %.1f ", vBot, vTop);
            text += unitLabel;
        }

        QFont font = p.font();
        font.setPointSizeF(8.0);
        font.setBold(true);
        p.setFont(font);
        const QFontMetrics fm(font);
        const int padX = 8;
        const int padY = 3;
        const double pillW = static_cast<double>(fm.horizontalAdvance(text) + 2 * padX);
        const double pillH = static_cast<double>(fm.height() + 2 * padY);
        const double gap = 6.0;

        double px = box.center().x() - 0.5 * pillW;
        double py = box.top() - gap - pillH;
        if (py < plot.top()) {
            py = box.bottom() + gap;
        }
        const double minX = plot.left();
        const double maxX = std::max(minX, static_cast<double>(plot.right()) - pillW);
        const double minY = plot.top();
        const double maxY = std::max(minY, static_cast<double>(plot.bottom()) - pillH);
        px = std::clamp(px, minX, maxX);
        py = std::clamp(py, minY, maxY);

        const QRectF pill(px, py, pillW, pillH);
        p.setPen(QPen(kAccent, 1.0));
        p.setBrush(kPillBg);
        p.drawRoundedRect(pill, pillH * 0.5, pillH * 0.5);
        p.setPen(kPillText);
        p.drawText(pill, Qt::AlignCenter, text);
    }

    p.restore();
}

} // namespace pa::ui
