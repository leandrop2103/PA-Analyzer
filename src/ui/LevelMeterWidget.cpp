#include "pa_analyzer/ui/LevelMeterWidget.hpp"
#include "pa_analyzer/ui/UiTr.hpp"

#include "pa_analyzer/ui/Theme.hpp"

#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>

namespace pa::ui {

LevelMeterWidget::LevelMeterWidget(QWidget* parent)
    : QWidget(parent) {
    setMinimumSize(180, 26);
    setMaximumHeight(30);
    setCursor(Qt::PointingHandCursor);
    setToolTip(trUi("Nível de entrada bruto em dBFS (clique para limpar alerta de CLIP)"));
}

void LevelMeterWidget::setLevels(float peakDbfs, float rmsDbfs, bool clipping) {
    peakDb_ = peakDbfs;
    rmsDb_ = rmsDbfs;
    clipping_ = clipping;
    update();
}

void LevelMeterWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        emit clippingResetRequested();
    }
    QWidget::mousePressEvent(event);
}

void LevelMeterWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, false);

    const QRect r = rect().adjusted(0, 2, 0, -2);
    p.fillRect(r, QColor("#0B0E14"));
    p.setPen(theme::kBorder);
    p.drawRect(r.adjusted(0, 0, -1, -1));

    constexpr float kMinDb = -60.0f;
    constexpr float kMaxDb = 0.0f;
    auto dbToRatio = [](float db) {
        return std::clamp((db - kMinDb) / (kMaxDb - kMinDb), 0.0f, 1.0f);
    };

    const int barX = r.left() + 2;
    const int barW = std::max(1, r.width() - 4);
    const int barY = r.top() + 2;
    const int barH = std::max(1, r.height() - 4);

    // RMS bar gradient
    const int rmsW = static_cast<int>(dbToRatio(rmsDb_) * static_cast<float>(barW));
    if (rmsW > 0) {
        QLinearGradient grad(barX, 0, barX + barW, 0);
        grad.setColorAt(0.0, QColor("#00A859"));
        grad.setColorAt(0.65, QColor("#00E676"));
        grad.setColorAt(0.85, QColor("#FFB300"));
        grad.setColorAt(1.0, QColor("#FF3D57"));
        p.fillRect(barX, barY, rmsW, barH, grad);
    }

    // Peak tick marker
    const int peakX = barX + static_cast<int>(dbToRatio(peakDb_) * static_cast<float>(barW - 2));
    if (peakDb_ > kMinDb + 0.5f) {
        p.fillRect(peakX, barY, 2, barH, clipping_ ? theme::kAccentRed : QColor("#FFFFFF"));
    }

    // Readout overlay
    p.setPen(QColor("#E6ECF5"));
    QFont f = font();
    f.setPointSizeF(8.0);
    f.setBold(true);
    p.setFont(f);
    const QString text = (peakDb_ <= -100.0f)
        ? QStringLiteral("IN: -∞ dBFS")
        : QStringLiteral("PK %1  |  RMS %2 dBFS")
              .arg(peakDb_, 0, 'f', 1)
              .arg(rmsDb_, 0, 'f', 1);
    p.drawText(r.adjusted(6, 0, -6, 0), Qt::AlignVCenter | Qt::AlignLeft, text);
}

} // namespace pa::ui
