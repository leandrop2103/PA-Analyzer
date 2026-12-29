#pragma once

// Photoshop-style rulers and draggable guide lines for spectrum/transfer charts.
//  - Drag from the left dB scale into the plot  -> vertical guide (frequency, Hz, log axis).
//  - Drag from the bottom Hz scale (or top margin) -> horizontal guide (level, dB / deg).
//  - Existing guides can be dragged; dropping outside the plot or right-clicking deletes.

#include <QPoint>
#include <QRect>
#include <QString>

#include <cstddef>
#include <vector>

class QPainter;

namespace pa::ui {

enum class GuideDomain { RtaDb, TransferMagDb, TransferPhaseDeg };

enum class RulerHoverZone { None, LeftScaleRuler, BottomScaleRuler, VerticalGuide, HorizontalGuide };

struct PaneScaleSpec {
    QRect rect;
    GuideDomain domain{GuideDomain::RtaDb};
    double minVal{-100.0};
    double maxVal{0.0};
    double displayOffset{0.0};
    QString unitLabel;
};

struct HorizontalGuide {
    GuideDomain domain{GuideDomain::RtaDb};
    double rawValue{0.0};
};

struct GuideHitResult {
    RulerHoverZone zone{RulerHoverZone::None};
    int index{-1};
};

class ChartRulerGuides final {
public:
    [[nodiscard]] GuideHitResult hitTest(const QPoint& pos, const QRect& fullPlot, double minFreqHz, double maxFreqHz,
                                         const std::vector<PaneScaleSpec>& panes, int tolerancePx = 5) const noexcept;

    bool beginDrag(const QPoint& pos, const QRect& fullPlot, double minFreqHz, double maxFreqHz,
                   const std::vector<PaneScaleSpec>& panes, int tolerancePx = 5);
    void updateDrag(const QPoint& pos, const QRect& fullPlot, double minFreqHz, double maxFreqHz,
                    const std::vector<PaneScaleSpec>& panes) noexcept;
    void endDrag() noexcept;
    void cancelDrag() noexcept;

    bool removeGuideAt(const QPoint& pos, const QRect& fullPlot, double minFreqHz, double maxFreqHz,
                       const std::vector<PaneScaleSpec>& panes, int tolerancePx = 6);
    void clearAll() noexcept;

    [[nodiscard]] bool isDragging() const noexcept;
    [[nodiscard]] bool isDraggingVertical() const noexcept;
    [[nodiscard]] bool hasGuides() const noexcept;
    [[nodiscard]] std::size_t verticalGuideCount() const noexcept;
    [[nodiscard]] std::size_t horizontalGuideCount() const noexcept;
    [[nodiscard]] const std::vector<double>& verticalGuidesHz() const noexcept;
    [[nodiscard]] const std::vector<HorizontalGuide>& horizontalGuides() const noexcept;

    void addVerticalGuide(double freqHz);
    void addHorizontalGuide(double rawValue, GuideDomain domain = GuideDomain::RtaDb);

    void paintRulerAccents(QPainter& p, const QRect& fullPlot, RulerHoverZone hoverZone) const;
    void paintGuides(QPainter& p, const QRect& fullPlot, double minFreqHz, double maxFreqHz,
                     const std::vector<PaneScaleSpec>& panes, const GuideHitResult& hoverHit) const;

private:
    void resetDragState() noexcept;

    std::vector<double> verticalHz_;
    std::vector<HorizontalGuide> horizontal_;

    bool dragging_{false};
    bool dragVertical_{false};
    int dragIndex_{-1};
    bool insidePlot_{false};
    bool isNew_{false};
    double origFreqHz_{0.0};
    HorizontalGuide origHorizontal_{};
};

} // namespace pa::ui
