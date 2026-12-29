#include "pa_analyzer/ui/ChartRulerGuides.hpp"

#include <QBrush>
#include <QColor>
#include <QFont>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPointF>
#include <QPolygonF>
#include <QRectF>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace pa::ui {

namespace {

const QColor kGuideColor(0x00, 0xE5, 0xFF);
const QColor kActiveColor(0xFF, 0xD7, 0x40);
const QColor kActiveGlow(255, 215, 64, 55);
const QColor kRemoveColor(255, 82, 82, 170);
const QColor kTickColor(120, 140, 165, 110);
const QColor kHoverBand(0, 229, 255, 28);
const QColor kBadgeBg(11, 15, 22, 235);

[[nodiscard]] bool validFreqRange(double minHz, double maxHz) noexcept {
    return minHz > 0.0 && maxHz > minHz && std::isfinite(minHz) && std::isfinite(maxHz);
}

[[nodiscard]] double freqToX(double f, const QRect& plot, double minHz, double maxHz) noexcept {
    if (!validFreqRange(minHz, maxHz) || f <= 0.0) {
        return static_cast<double>(plot.left());
    }
    const double lmin = std::log10(minHz);
    const double lmax = std::log10(maxHz);
    return static_cast<double>(plot.left()) +
           (std::log10(f) - lmin) / (lmax - lmin) * static_cast<double>(plot.width());
}

[[nodiscard]] double xToFreq(int x, const QRect& plot, double minHz, double maxHz) noexcept {
    if (!validFreqRange(minHz, maxHz) || plot.width() <= 0) {
        return minHz;
    }
    double norm = static_cast<double>(x - plot.left()) / static_cast<double>(plot.width());
    norm = std::clamp(norm, 0.0, 1.0);
    const double lmin = std::log10(minHz);
    const double lmax = std::log10(maxHz);
    return std::pow(10.0, lmin + norm * (lmax - lmin));
}

[[nodiscard]] double valueToY(double v, const PaneScaleSpec& pane) noexcept {
    const double span = pane.maxVal - pane.minVal;
    if (span == 0.0) {
        return static_cast<double>(pane.rect.top());
    }
    return static_cast<double>(pane.rect.top()) +
           (pane.maxVal - v) / span * static_cast<double>(pane.rect.height());
}

[[nodiscard]] double yToValue(int y, const PaneScaleSpec& pane) noexcept {
    if (pane.rect.height() <= 0) {
        return pane.maxVal;
    }
    double norm = static_cast<double>(y - pane.rect.top()) / static_cast<double>(pane.rect.height());
    norm = std::clamp(norm, 0.0, 1.0);
    return pane.maxVal - norm * (pane.maxVal - pane.minVal);
}

[[nodiscard]] bool valueInPane(double v, const PaneScaleSpec& pane) noexcept {
    const double lo = std::min(pane.minVal, pane.maxVal);
    const double hi = std::max(pane.minVal, pane.maxVal);
    return v >= lo && v <= hi;
}

[[nodiscard]] const PaneScaleSpec* paneForDomain(GuideDomain d, const std::vector<PaneScaleSpec>& panes) noexcept {
    for (const auto& pane : panes) {
        if (pane.domain == d) {
            return &pane;
        }
    }
    return nullptr;
}

[[nodiscard]] QString formatFreq(double hz) {
    if (hz >= 1000.0) {
        return QStringLiteral("%1 kHz").arg(hz / 1000.0, 0, 'f', 2);
    }
    return QStringLiteral("%1 Hz").arg(hz, 0, 'f', 1);
}

void drawBadge(QPainter& p, const QString& text, QPointF anchor, bool anchorIsTopCenter, const QRect& clampRect,
               const QColor& border) {
    QFont f = p.font();
    f.setPointSizeF(7.5);
    f.setBold(true);
    p.setFont(f);
    const QFontMetrics fm(f);
    const double w = static_cast<double>(fm.horizontalAdvance(text)) + 10.0;
    const double h = static_cast<double>(fm.height()) + 4.0;

    QRectF r;
    if (anchorIsTopCenter) {
        r = QRectF(anchor.x() - w / 2.0, anchor.y(), w, h);
    } else {
        r = QRectF(anchor.x(), anchor.y() - h / 2.0, w, h);
    }
    const QRectF bounds(clampRect);
    if (r.right() > bounds.right() - 2.0) {
        r.moveRight(bounds.right() - 2.0);
    }
    if (r.left() < bounds.left() + 2.0) {
        r.moveLeft(bounds.left() + 2.0);
    }
    if (r.bottom() > bounds.bottom() - 2.0) {
        r.moveBottom(bounds.bottom() - 2.0);
    }
    if (r.top() < bounds.top() + 2.0) {
        r.moveTop(bounds.top() + 2.0);
    }

    QColor b = border;
    b.setAlpha(255);
    p.setPen(QPen(b, 1.0));
    p.setBrush(kBadgeBg);
    p.drawRoundedRect(r, 3.0, 3.0);
    p.setPen(Qt::white);
    p.drawText(r, Qt::AlignCenter, text);
}

void drawGuideLine(QPainter& p, QPointF a, QPointF b, bool active, bool removing) {
    p.setBrush(Qt::NoBrush);
    if (removing) {
        p.setPen(QPen(kRemoveColor, 1.2, Qt::DashLine));
        p.drawLine(a, b);
        return;
    }
    if (active) {
        p.setPen(QPen(kActiveGlow, 3.5));
        p.drawLine(a, b);
        p.setPen(QPen(kActiveColor, 1.5));
        p.drawLine(a, b);
        return;
    }
    p.setPen(QPen(kGuideColor, 1.3));
    p.drawLine(a, b);
}

void drawMarker(QPainter& p, const QPolygonF& tri, const QColor& c) {
    QColor fill = c;
    fill.setAlpha(255);
    p.setPen(Qt::NoPen);
    p.setBrush(fill);
    p.drawPolygon(tri);
}

} // namespace

GuideHitResult ChartRulerGuides::hitTest(const QPoint& pos, const QRect& fullPlot, double minFreqHz, double maxFreqHz,
                                         const std::vector<PaneScaleSpec>& panes, int tolerancePx) const noexcept {
    GuideHitResult res;
    const bool inPlotY = pos.y() >= fullPlot.top() && pos.y() <= fullPlot.bottom();
    const bool inPlotX = pos.x() >= fullPlot.left() && pos.x() <= fullPlot.right();
    const double tol = static_cast<double>(tolerancePx);

    // 1) Vertical guides.
    if (inPlotY && validFreqRange(minFreqHz, maxFreqHz)) {
        int best = -1;
        double bestDist = tol + 1.0;
        for (std::size_t i = 0; i < verticalHz_.size(); ++i) {
            const double f = verticalHz_[i];
            if (f < minFreqHz || f > maxFreqHz) {
                continue;
            }
            const double d = std::abs(static_cast<double>(pos.x()) - freqToX(f, fullPlot, minFreqHz, maxFreqHz));
            if (d <= tol && d < bestDist) {
                bestDist = d;
                best = static_cast<int>(i);
            }
        }
        if (best >= 0) {
            res.zone = RulerHoverZone::VerticalGuide;
            res.index = best;
            return res;
        }
    }

    // 2) Horizontal guides.
    {
        int best = -1;
        double bestDist = tol + 1.0;
        for (std::size_t i = 0; i < horizontal_.size(); ++i) {
            const auto& g = horizontal_[i];
            for (const auto& pane : panes) {
                if (pane.domain != g.domain || !valueInPane(g.rawValue, pane)) {
                    continue;
                }
                if (pos.x() < pane.rect.left() || pos.x() > pane.rect.right()) {
                    continue;
                }
                const double d = std::abs(static_cast<double>(pos.y()) - valueToY(g.rawValue, pane));
                if (d <= tol && d < bestDist) {
                    bestDist = d;
                    best = static_cast<int>(i);
                }
            }
        }
        if (best >= 0) {
            res.zone = RulerHoverZone::HorizontalGuide;
            res.index = best;
            return res;
        }
    }

    // 3) Left scale ruler.
    if (pos.x() >= 0 && pos.x() < fullPlot.left() && inPlotY) {
        res.zone = RulerHoverZone::LeftScaleRuler;
        return res;
    }

    // 4) Bottom scale ruler (or top margin).
    if ((pos.y() > fullPlot.bottom() || pos.y() < fullPlot.top()) && inPlotX) {
        res.zone = RulerHoverZone::BottomScaleRuler;
        return res;
    }
    return res;
}

bool ChartRulerGuides::beginDrag(const QPoint& pos, const QRect& fullPlot, double minFreqHz, double maxFreqHz,
                                 const std::vector<PaneScaleSpec>& panes, int tolerancePx) {
    if (dragging_) {
        cancelDrag();
    }
    const GuideHitResult hit = hitTest(pos, fullPlot, minFreqHz, maxFreqHz, panes, tolerancePx);
    switch (hit.zone) {
    case RulerHoverZone::LeftScaleRuler:
        if (!validFreqRange(minFreqHz, maxFreqHz)) {
            return false;
        }
        verticalHz_.push_back(minFreqHz);
        dragging_ = true;
        dragVertical_ = true;
        dragIndex_ = static_cast<int>(verticalHz_.size()) - 1;
        insidePlot_ = false;
        isNew_ = true;
        return true;
    case RulerHoverZone::BottomScaleRuler: {
        if (panes.empty()) {
            return false;
        }
        HorizontalGuide g;
        g.domain = panes.front().domain;
        g.rawValue = panes.front().minVal;
        horizontal_.push_back(g);
        dragging_ = true;
        dragVertical_ = false;
        dragIndex_ = static_cast<int>(horizontal_.size()) - 1;
        insidePlot_ = false;
        isNew_ = true;
        return true;
    }
    case RulerHoverZone::VerticalGuide:
        dragging_ = true;
        dragVertical_ = true;
        dragIndex_ = hit.index;
        origFreqHz_ = verticalHz_[static_cast<std::size_t>(hit.index)];
        insidePlot_ = true;
        isNew_ = false;
        return true;
    case RulerHoverZone::HorizontalGuide:
        dragging_ = true;
        dragVertical_ = false;
        dragIndex_ = hit.index;
        origHorizontal_ = horizontal_[static_cast<std::size_t>(hit.index)];
        insidePlot_ = true;
        isNew_ = false;
        return true;
    case RulerHoverZone::None:
    default:
        return false;
    }
}

void ChartRulerGuides::updateDrag(const QPoint& pos, const QRect& fullPlot, double minFreqHz, double maxFreqHz,
                                  const std::vector<PaneScaleSpec>& panes) noexcept {
    if (!dragging_ || dragIndex_ < 0) {
        return;
    }
    const auto idx = static_cast<std::size_t>(dragIndex_);
    if (dragVertical_) {
        if (idx >= verticalHz_.size()) {
            return;
        }
        if (pos.x() >= fullPlot.left() && pos.x() <= fullPlot.right()) {
            insidePlot_ = true;
            verticalHz_[idx] = xToFreq(pos.x(), fullPlot, minFreqHz, maxFreqHz);
        } else {
            insidePlot_ = false;
        }
        return;
    }

    if (idx >= horizontal_.size()) {
        return;
    }
    for (const auto& pane : panes) {
        if (pos.y() >= pane.rect.top() && pos.y() <= pane.rect.bottom()) {
            insidePlot_ = true;
            horizontal_[idx].domain = pane.domain;
            horizontal_[idx].rawValue = yToValue(pos.y(), pane);
            return;
        }
    }
    // Outside the plot vertically, or in the gap between panes.
    insidePlot_ = false;
}

void ChartRulerGuides::endDrag() noexcept {
    if (dragging_ && !insidePlot_ && dragIndex_ >= 0) {
        const auto idx = static_cast<std::size_t>(dragIndex_);
        if (dragVertical_ && idx < verticalHz_.size()) {
            verticalHz_.erase(verticalHz_.begin() + dragIndex_);
        } else if (!dragVertical_ && idx < horizontal_.size()) {
            horizontal_.erase(horizontal_.begin() + dragIndex_);
        }
    }
    resetDragState();
}

void ChartRulerGuides::cancelDrag() noexcept {
    if (dragging_ && dragIndex_ >= 0) {
        const auto idx = static_cast<std::size_t>(dragIndex_);
        if (dragVertical_ && idx < verticalHz_.size()) {
            if (isNew_) {
                verticalHz_.erase(verticalHz_.begin() + dragIndex_);
            } else {
                verticalHz_[idx] = origFreqHz_;
            }
        } else if (!dragVertical_ && idx < horizontal_.size()) {
            if (isNew_) {
                horizontal_.erase(horizontal_.begin() + dragIndex_);
            } else {
                horizontal_[idx] = origHorizontal_;
            }
        }
    }
    resetDragState();
}

bool ChartRulerGuides::removeGuideAt(const QPoint& pos, const QRect& fullPlot, double minFreqHz, double maxFreqHz,
                                     const std::vector<PaneScaleSpec>& panes, int tolerancePx) {
    if (dragging_) {
        return false;
    }
    const GuideHitResult hit = hitTest(pos, fullPlot, minFreqHz, maxFreqHz, panes, tolerancePx);
    if (hit.zone == RulerHoverZone::VerticalGuide && hit.index >= 0 &&
        static_cast<std::size_t>(hit.index) < verticalHz_.size()) {
        verticalHz_.erase(verticalHz_.begin() + hit.index);
        return true;
    }
    if (hit.zone == RulerHoverZone::HorizontalGuide && hit.index >= 0 &&
        static_cast<std::size_t>(hit.index) < horizontal_.size()) {
        horizontal_.erase(horizontal_.begin() + hit.index);
        return true;
    }
    return false;
}

void ChartRulerGuides::clearAll() noexcept {
    verticalHz_.clear();
    horizontal_.clear();
    resetDragState();
}

bool ChartRulerGuides::isDragging() const noexcept { return dragging_; }
bool ChartRulerGuides::isDraggingVertical() const noexcept { return dragging_ && dragVertical_; }
bool ChartRulerGuides::hasGuides() const noexcept { return !verticalHz_.empty() || !horizontal_.empty(); }
std::size_t ChartRulerGuides::verticalGuideCount() const noexcept { return verticalHz_.size(); }
std::size_t ChartRulerGuides::horizontalGuideCount() const noexcept { return horizontal_.size(); }
const std::vector<double>& ChartRulerGuides::verticalGuidesHz() const noexcept { return verticalHz_; }
const std::vector<HorizontalGuide>& ChartRulerGuides::horizontalGuides() const noexcept { return horizontal_; }

void ChartRulerGuides::addVerticalGuide(double freqHz) {
    if (freqHz > 0.0 && std::isfinite(freqHz)) {
        verticalHz_.push_back(freqHz);
    }
}

void ChartRulerGuides::addHorizontalGuide(double rawValue, GuideDomain domain) {
    if (std::isfinite(rawValue)) {
        horizontal_.push_back(HorizontalGuide{domain, rawValue});
    }
}

void ChartRulerGuides::resetDragState() noexcept {
    dragging_ = false;
    dragVertical_ = false;
    dragIndex_ = -1;
    insidePlot_ = false;
    isNew_ = false;
    origFreqHz_ = 0.0;
    origHorizontal_ = HorizontalGuide{};
}

void ChartRulerGuides::paintRulerAccents(QPainter& p, const QRect& fullPlot, RulerHoverZone hoverZone) const {
    if (!fullPlot.isValid()) {
        return;
    }
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);

    if (hoverZone == RulerHoverZone::LeftScaleRuler) {
        p.fillRect(QRect(0, fullPlot.top(), fullPlot.left(), fullPlot.height()), kHoverBand);
    } else if (hoverZone == RulerHoverZone::BottomScaleRuler) {
        p.fillRect(QRect(fullPlot.left(), fullPlot.bottom() + 1, fullPlot.width(), 22), kHoverBand);
    }

    p.setPen(QPen(kTickColor, 1.0));
    const int left = fullPlot.left();
    const int bottom = fullPlot.bottom();
    // Left ruler ticks (inner edge of the dB scale).
    for (int y = fullPlot.top(), i = 0; y <= bottom; y += 10, ++i) {
        const bool major = (i % 5) == 0;
        p.drawLine(QPoint(major ? left - 5 : left - 3, y), QPoint(left - 1, y));
    }
    // Bottom ruler ticks (inner edge of the Hz scale).
    for (int x = left, i = 0; x <= fullPlot.right(); x += 10, ++i) {
        const bool major = (i % 5) == 0;
        p.drawLine(QPoint(x, bottom + 1), QPoint(x, major ? bottom + 5 : bottom + 3));
    }
    p.restore();
}

void ChartRulerGuides::paintGuides(QPainter& p, const QRect& fullPlot, double minFreqHz, double maxFreqHz,
                                   const std::vector<PaneScaleSpec>& panes, const GuideHitResult& hoverHit) const {
    if (!fullPlot.isValid() || (verticalHz_.empty() && horizontal_.empty())) {
        return;
    }
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);

    const double top = static_cast<double>(fullPlot.top());
    const double bot = static_cast<double>(fullPlot.bottom());

    // Vertical guides (frequency).
    if (validFreqRange(minFreqHz, maxFreqHz)) {
        for (std::size_t i = 0; i < verticalHz_.size(); ++i) {
            const double f = verticalHz_[i];
            const int ii = static_cast<int>(i);
            const bool isDragged = dragging_ && dragVertical_ && dragIndex_ == ii;
            const bool hovered = hoverHit.zone == RulerHoverZone::VerticalGuide && hoverHit.index == ii;
            const bool removing = isDragged && !insidePlot_;
            if (!isDragged && (f < minFreqHz || f > maxFreqHz)) {
                continue;
            }
            const double fc = std::clamp(f, minFreqHz, maxFreqHz);
            const double x = std::round(freqToX(fc, fullPlot, minFreqHz, maxFreqHz)) + 0.5;
            const bool active = isDragged || hovered;
            drawGuideLine(p, QPointF(x, top), QPointF(x, bot), active, removing);

            const QColor c = removing ? kRemoveColor : (active ? kActiveColor : kGuideColor);
            QPolygonF tri;
            tri << QPointF(x, bot + 1.0) << QPointF(x - 4.0, bot + 6.0) << QPointF(x + 4.0, bot + 6.0);
            drawMarker(p, tri, c);
            if (!removing || isNew_ == false) {
                drawBadge(p, formatFreq(fc), QPointF(x, top + 3.0), true, fullPlot, c);
            }
        }
    }

    // Horizontal guides (level), each confined to its matching pane.
    for (std::size_t i = 0; i < horizontal_.size(); ++i) {
        const auto& g = horizontal_[i];
        const PaneScaleSpec* pane = paneForDomain(g.domain, panes);
        if (pane == nullptr) {
            continue;
        }
        const int ii = static_cast<int>(i);
        const bool isDragged = dragging_ && !dragVertical_ && dragIndex_ == ii;
        const bool hovered = hoverHit.zone == RulerHoverZone::HorizontalGuide && hoverHit.index == ii;
        const bool removing = isDragged && !insidePlot_;
        if (!isDragged && !valueInPane(g.rawValue, *pane)) {
            continue;
        }
        const double lo = std::min(pane->minVal, pane->maxVal);
        const double hi = std::max(pane->minVal, pane->maxVal);
        const double v = std::clamp(g.rawValue, lo, hi);
        const double y = std::round(valueToY(v, *pane)) + 0.5;
        const double l = static_cast<double>(pane->rect.left());
        const double r = static_cast<double>(pane->rect.right());
        const bool active = isDragged || hovered;
        drawGuideLine(p, QPointF(l, y), QPointF(r, y), active, removing);

        const QColor c = removing ? kRemoveColor : (active ? kActiveColor : kGuideColor);
        QPolygonF tri;
        tri << QPointF(l - 1.0, y) << QPointF(l - 6.0, y - 4.0) << QPointF(l - 6.0, y + 4.0);
        drawMarker(p, tri, c);
        if (!removing || isNew_ == false) {
            const QString text =
                QStringLiteral("%1 %2").arg(v + pane->displayOffset, 0, 'f', 1).arg(pane->unitLabel).trimmed();
            drawBadge(p, text, QPointF(l + 4.0, y), false, pane->rect, c);
        }
    }

    p.restore();
}

} // namespace pa::ui
