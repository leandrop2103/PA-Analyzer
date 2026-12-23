#include "pa_analyzer/ui/DecibelMeterWidget.hpp"

#include "pa_analyzer/ui/Theme.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QTextStream>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace pa::ui {

namespace {

constexpr std::size_t kMaxHistoryPoints = 9000; // 15 minutes @ 10 Hz (100 ms per sample)

QString metricDisplayName(dsp::SplPrimaryMetric m) {
    switch (m) {
    case dsp::SplPrimaryMetric::FastA: return QStringLiteral("dBA Fast (LAF)");
    case dsp::SplPrimaryMetric::SlowA: return QStringLiteral("dBA Slow (LAS)");
    case dsp::SplPrimaryMetric::LeqA:  return QStringLiteral("LAeq (Média A)");
    case dsp::SplPrimaryMetric::FastC: return QStringLiteral("dBC Fast (LCF)");
    case dsp::SplPrimaryMetric::SlowC: return QStringLiteral("dBC Slow (LCS)");
    case dsp::SplPrimaryMetric::LeqC:  return QStringLiteral("LCeq (Média C)");
    case dsp::SplPrimaryMetric::FastZ: return QStringLiteral("dBZ Fast (Linear)");
    case dsp::SplPrimaryMetric::PeakC: return QStringLiteral("Pico C (LCpk)");
    default: return QStringLiteral("dBA Fast");
    }
}

QString metricUnitTag(dsp::SplPrimaryMetric m, bool calibrated) {
    if (!calibrated) {
        return QStringLiteral("dBFS");
    }
    switch (m) {
    case dsp::SplPrimaryMetric::FastA:
    case dsp::SplPrimaryMetric::SlowA:
    case dsp::SplPrimaryMetric::LeqA:
        return QStringLiteral("dBA SPL");
    case dsp::SplPrimaryMetric::FastC:
    case dsp::SplPrimaryMetric::SlowC:
    case dsp::SplPrimaryMetric::LeqC:
    case dsp::SplPrimaryMetric::PeakC:
        return QStringLiteral("dBC SPL");
    case dsp::SplPrimaryMetric::FastZ:
    default:
        return QStringLiteral("dBZ SPL");
    }
}

QString formatDbValue(float v) {
    if (v <= -135.0f) return QStringLiteral("—");
    return QString::number(v, 'f', 1);
}

QString formatDurationMmSs(float totalSec) {
    const int sec = std::max(0, static_cast<int>(std::round(totalSec)));
    const int mm = sec / 60;
    const int ss = sec % 60;
    return QStringLiteral("%1:%2")
        .arg(mm, 2, 10, QLatin1Char('0'))
        .arg(ss, 2, 10, QLatin1Char('0'));
}

} // namespace

// ============================================================================
// Custom 60 FPS Painted Gauge + Stats + Time-History Logger Canvas
// ============================================================================

class DecibelMeterCanvas final : public QWidget {
public:
    explicit DecibelMeterCanvas(DecibelMeterWidget* owner)
        : QWidget(owner)
        , owner_(owner) {
        setMinimumSize(640, 380);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const auto& snap = owner_->lastSnap_;
        const auto& trk  = owner_->tracker_;
        const auto& cfg  = owner_->cfg_;
        const auto metric = static_cast<dsp::SplPrimaryMetric>(cfg.splPrimaryMetric);

        const float warnLim  = owner_->activeWarnThreshold();
        const float alarmLim = owner_->activeLimitThreshold();
        const float curVal   = trk.currentDb();
        const bool overLim   = trk.isLimitExceededNow();
        const bool overWarn  = (!overLim && trk.isWarningActive());
        const float pulse    = 0.5f + 0.5f * std::sin(owner_->alarmAnimPhase_ * 2.4f);

        // Outer background + pulsing red strobe frame when alarm triggers
        const QRect outer = rect().adjusted(2, 2, -2, -2);
        if (overLim && cfg.splVisualAlarmEnabled) {
            p.setBrush(QColor(static_cast<int>(30 + 28 * pulse), 9, 15));
            p.setPen(QPen(QColor(255, static_cast<int>(20 + 70 * pulse), 64), 3.0));
        } else {
            p.setBrush(QColor("#090D14"));
            p.setPen(QPen(theme::kBorder, 1.2));
        }
        p.drawRoundedRect(outer, 10, 10);

        int topY = outer.top() + 10;

        // 1. Alarm Banner (live strobe when exceeding limit, or latched reminder if exceeded earlier)
        if ((overLim && cfg.splVisualAlarmEnabled) || trk.isAlarmLatched()) {
            const QRect bannerRect(outer.left() + 12, topY, outer.width() - 24, 32);
            if (overLim && cfg.splVisualAlarmEnabled) {
                p.setBrush(QColor(static_cast<int>(135 + 75 * pulse), 16, 36));
                p.setPen(QPen(QColor("#FF8A80"), 1.5));
                p.drawRoundedRect(bannerRect, 6, 6);

                QFont bf = font();
                bf.setPointSizeF(10.5);
                bf.setBold(true);
                p.setFont(bf);
                p.setPen(Qt::white);
                const float diff = curVal - alarmLim;
                const QString unit = snap.calibrated ? QStringLiteral("dB SPL") : QStringLiteral("dBFS");
                p.drawText(bannerRect, Qt::AlignCenter,
                           QStringLiteral("🚨 ALARME DE DECIBÉIS: LIMITE DE %1 %2 ULTRAPASSADO! (+%3 dB acima  |  %4× no evento)")
                               .arg(alarmLim, 0, 'f', 1)
                               .arg(unit)
                               .arg(diff, 0, 'f', 1)
                               .arg(trk.exceedanceCount()));
            } else {
                p.setBrush(QColor("#2A1810"));
                p.setPen(QPen(QColor("#FF7043"), 1.0));
                p.drawRoundedRect(bannerRect, 6, 6);

                QFont bf = font();
                bf.setPointSizeF(9.0);
                bf.setBold(true);
                p.setFont(bf);
                p.setPen(QColor("#FFCCBC"));
                const QString unit = snap.calibrated ? QStringLiteral("dB SPL") : QStringLiteral("dBFS");
                p.drawText(bannerRect, Qt::AlignCenter,
                           QStringLiteral("⚠ Histórico de Alarme: o limite de %1 %2 foi ultrapassado %3× (tempo acima: %4  |  Máx: %5 %2)")
                               .arg(alarmLim, 0, 'f', 1)
                               .arg(unit)
                               .arg(trk.exceedanceCount())
                               .arg(formatDurationMmSs(trk.secondsAboveLimit()))
                               .arg(formatDbValue(trk.maxDb())));
            }
            topY += 40;
        }

        const int availH = outer.bottom() - topY - 10;
        const int upperH = std::max(185, static_cast<int>(availH * 0.58));
        const int lowerH = std::max(110, availH - upperH - 10);

        const int leftW  = std::max(270, static_cast<int>((outer.width() - 34) * 0.50));
        const int rightW = std::max(240, outer.width() - 34 - leftW);

        const QRect gaugeCard(outer.left() + 12, topY, leftW, upperH);
        const QRect statsCard(gaugeCard.right() + 10, topY, rightW, upperH);
        const QRect histCard(outer.left() + 12, topY + upperH + 10, outer.width() - 24, lowerH);

        drawGaugeCard(p, gaugeCard, snap, trk, metric, warnLim, alarmLim, overWarn, overLim);
        drawStatsAndBalanceCard(p, statsCard, snap, trk, warnLim, alarmLim);
        drawHistoryCard(p, histCard, snap, metric, warnLim, alarmLim);
    }

private:
    void drawGaugeCard(QPainter& p,
                       const QRect& box,
                       const dsp::SplSnapshot& snap,
                       const dsp::SplAlarmSessionTracker& trk,
                       dsp::SplPrimaryMetric metric,
                       float warnLim,
                       float alarmLim,
                       bool overWarn,
                       bool overLim) {
        p.setBrush(QColor("#0E141E"));
        p.setPen(QPen(overLim ? QColor("#FF1744") : (overWarn ? QColor("#FFB300") : QColor("#1F2D40")), 1.4));
        p.drawRoundedRect(box, 8, 8);

        // Scale range
        const float minScale = snap.calibrated ? 35.0f : -85.0f;
        const float maxScale = snap.calibrated ? 130.0f : 0.0f;
        auto normOf = [&](float db) -> float {
            return std::clamp((db - minScale) / std::max(1.0f, maxScale - minScale), 0.0f, 1.0f);
        };

        // Calibration badge top-left & active metric top-right
        QFont smallBold = font();
        smallBold.setPointSizeF(8.2);
        smallBold.setBold(true);
        p.setFont(smallBold);

        const bool isEst = (snap.calibrated && owner_->cfg_.splCalibrationMode == audio::SplCalibrationMode::ExternalReference);
        const QString calLabel = !snap.calibrated
            ? QStringLiteral("● MODO dBFS (SEM CALIBRAÇÃO)")
            : (isEst ? QStringLiteral("● SPL ESTIMADO (REF. EXTERNA)")
                     : QStringLiteral("● SPL CALIBRADO OFICIAL (IEC)"));
        p.setPen(!snap.calibrated ? QColor("#FFD54F") : (isEst ? QColor("#4DD0E1") : QColor("#00E676")));
        p.drawText(box.adjusted(12, 8, -12, 0), Qt::AlignTop | Qt::AlignLeft, calLabel);

        p.setPen(QColor("#9FB2CC"));
        p.drawText(box.adjusted(12, 8, -12, 0), Qt::AlignTop | Qt::AlignRight, metricDisplayName(metric));

        // 220-degree radial arc gauge (from 200 deg clockwise to -20 deg -> Qt 1/16th deg: start=200*16, span=-220*16)
        const int arcDiam = std::clamp(std::min(box.width() - 56, static_cast<int>((box.height() - 28) * 1.28)), 130, 340);
        const QRectF arcRect(box.center().x() - arcDiam * 0.5,
                             box.top() + 30,
                             arcDiam,
                             arcDiam);
        constexpr double kStartDeg = 200.0;
        constexpr double kSweepDeg = 220.0; // clockwise

        auto drawArcSegment = [&](float n0, float n1, const QColor& col, double widthPx) {
            if (n1 <= n0 + 0.001f) return;
            const double a0 = kStartDeg - n0 * kSweepDeg;
            const double span = -(n1 - n0) * kSweepDeg;
            QPen pen(col, widthPx, Qt::SolidLine, Qt::FlatCap);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            p.drawArc(arcRect, static_cast<int>(std::round(a0 * 16.0)), static_cast<int>(std::round(span * 16.0)));
        };

        const float nWarn = normOf(warnLim);
        const float nLim  = normOf(alarmLim);

        // Background track zones
        drawArcSegment(0.0f, nWarn, QColor(0, 200, 83, 55), 14.0);
        drawArcSegment(nWarn, nLim, QColor(255, 179, 0, 65), 14.0);
        drawArcSegment(nLim, 1.0f, QColor(255, 23, 68, 75), 14.0);

        // Active live level arc
        const float curVal = trk.currentDb();
        if (curVal > -135.0f) {
            const float nCur = normOf(curVal);
            const QColor liveCol = overLim ? QColor("#FF1744")
                                 : (overWarn ? QColor("#FFB300") : QColor("#00E676"));
            drawArcSegment(0.0f, std::min(nCur, nWarn), QColor("#00E676"), 14.0);
            if (nCur > nWarn) drawArcSegment(nWarn, std::min(nCur, nLim), QColor("#FFB300"), 14.0);
            if (nCur > nLim)  drawArcSegment(nLim, nCur, QColor("#FF1744"), 14.0);

            // Glowing pointer dot on arc tip
            const double angRad = (kStartDeg - nCur * kSweepDeg) * std::numbers::pi_v<double> / 180.0;
            const double r = arcDiam * 0.5;
            const QPointF tip(arcRect.center().x() + r * std::cos(angRad),
                              arcRect.center().y() - r * std::sin(angRad));
            p.setPen(QPen(Qt::white, 1.8));
            p.setBrush(liveCol);
            p.drawEllipse(tip, 6.0, 6.0);
        }

        // Session MAX marker tick on the arc
        if (trk.hasValidReading()) {
            const float nMax = normOf(trk.maxDb());
            const double angRad = (kStartDeg - nMax * kSweepDeg) * std::numbers::pi_v<double> / 180.0;
            const double rIn  = arcDiam * 0.5 - 10.0;
            const double rOut = arcDiam * 0.5 + 10.0;
            const QPointF p1(arcRect.center().x() + rIn * std::cos(angRad),
                             arcRect.center().y() - rIn * std::sin(angRad));
            const QPointF p2(arcRect.center().x() + rOut * std::cos(angRad),
                             arcRect.center().y() - rOut * std::sin(angRad));
            p.setPen(QPen(QColor("#FF80AB"), 2.4));
            p.drawLine(p1, p2);
        }

        // Scale endpoint & limit labels around the arc
        QFont tickFont = font();
        tickFont.setPointSizeF(7.6);
        p.setFont(tickFont);
        p.setPen(QColor("#788CA6"));
        p.drawText(QRectF(arcRect.left() - 18, arcRect.bottom() - 28, 54, 18), Qt::AlignCenter,
                   QString::number(static_cast<int>(minScale)));
        p.drawText(QRectF(arcRect.right() - 36, arcRect.bottom() - 28, 54, 18), Qt::AlignCenter,
                   QString::number(static_cast<int>(maxScale)));

        // Giant Digital Readout inside the arc
        QFont giantFont = font();
        giantFont.setPointSizeF(std::clamp(arcDiam * 0.21, 26.0, 54.0));
        giantFont.setBold(true);
        p.setFont(giantFont);

        const QColor digitColor = (curVal <= -135.0f) ? QColor("#5A6E87")
                                : (overLim ? QColor("#FF5252")
                                : (overWarn ? QColor("#FFD740") : QColor("#E8F8F5")));
        p.setPen(digitColor);
        const QRectF numRect(box.left() + 12, arcRect.center().y() - 34, box.width() - 24, 58);
        p.drawText(numRect, Qt::AlignCenter, formatDbValue(curVal));

        QFont unitFont = font();
        unitFont.setPointSizeF(10.5);
        unitFont.setBold(true);
        p.setFont(unitFont);
        p.setPen(overLim ? QColor("#FF8A80") : QColor("#4DD0E1"));
        const QRectF unitRect(box.left() + 12, numRect.bottom() - 2, box.width() - 24, 22);
        p.drawText(unitRect, Qt::AlignCenter, metricUnitTag(metric, snap.calibrated));

        // Bottom limit summary bar inside gauge card
        QFont limFont = font();
        limFont.setPointSizeF(8.3);
        p.setFont(limFont);
        p.setPen(QColor("#9FB0C7"));
        const QString unitShort = snap.calibrated ? QStringLiteral("dB") : QStringLiteral("dBFS");
        p.drawText(box.adjusted(10, 0, -10, -7), Qt::AlignBottom | Qt::AlignHCenter,
                   QStringLiteral("Atenção: %1 %3   |   LIMITE ALARME: %2 %3")
                       .arg(warnLim, 0, 'f', 1)
                       .arg(alarmLim, 0, 'f', 1)
                       .arg(unitShort));
    }

    void drawStatsAndBalanceCard(QPainter& p,
                                 const QRect& box,
                                 const dsp::SplSnapshot& snap,
                                 const dsp::SplAlarmSessionTracker& trk,
                                 float /*warnLim*/,
                                 float alarmLim) {
        p.setBrush(QColor("#0E141E"));
        p.setPen(QPen(QColor("#1F2D40"), 1.2));
        p.drawRoundedRect(box, 8, 8);

        const QString unit = snap.calibrated ? QStringLiteral("dB") : QStringLiteral("dBFS");
        const QString leqSpan = (snap.leqWindowSeconds >= 60)
            ? QStringLiteral("%1m").arg(snap.leqWindowSeconds / 60)
            : QStringLiteral("%1s").arg(snap.leqWindowSeconds);

        // Top row: 4 session tiles (MIN, LEQ, MAX, EXCEEDANCES)
        const int pad = 10;
        const int tileGap = 6;
        const int tileW = (box.width() - 2 * pad - 3 * tileGap) / 4;
        const int tileH = 50;

        struct StatTile {
            QString title;
            QString val;
            QColor col;
        };
        const std::array<StatTile, 4> tiles{{
            {QStringLiteral("MÍNIMO"),
             QStringLiteral("%1 %2").arg(formatDbValue(trk.minDb()), unit),
             QColor("#81D4FA")},
            {QStringLiteral("LAeq (%1)").arg(leqSpan),
             QStringLiteral("%1 %2").arg(formatDbValue(snap.leqA), unit),
             QColor("#69F0AE")},
            {QStringLiteral("MÁXIMO"),
             QStringLiteral("%1 %2").arg(formatDbValue(trk.maxDb()), unit),
             (trk.hasValidReading() && trk.maxDb() >= alarmLim) ? QColor("#FF5252") : QColor("#FFD54F")},
            {QStringLiteral("ACIMA LIMITE"),
             QStringLiteral("%1× (%2)").arg(trk.exceedanceCount()).arg(formatDurationMmSs(trk.secondsAboveLimit())),
             trk.exceedanceCount() > 0 ? QColor("#FF8A80") : QColor("#9FB0C7")}
        }};

        QFont fT = font();
        fT.setPointSizeF(7.3);
        fT.setBold(true);
        QFont fV = font();
        fV.setPointSizeF(9.4);
        fV.setBold(true);

        for (int i = 0; i < 4; ++i) {
            const QRect tr(box.left() + pad + i * (tileW + tileGap), box.top() + pad, tileW, tileH);
            p.setBrush(QColor("#131C29"));
            p.setPen(QColor("#24344B"));
            p.drawRoundedRect(tr, 5, 5);

            p.setFont(fT);
            p.setPen(QColor("#8CA0BC"));
            p.drawText(tr.adjusted(6, 5, -4, 0), Qt::AlignTop | Qt::AlignLeft, tiles[static_cast<std::size_t>(i)].title);

            p.setFont(fV);
            p.setPen(tiles[static_cast<std::size_t>(i)].col);
            p.drawText(tr.adjusted(6, 0, -4, -6), Qt::AlignBottom | Qt::AlignLeft, tiles[static_cast<std::size_t>(i)].val);
        }

        // Middle table: Simultaneous A / C / Z / Peak readouts
        int y = box.top() + pad + tileH + 10;
        const int rowH = 24;
        struct WeightRow {
            QString label;
            QString c1;
            QString c2;
            QString c3;
            QColor color;
        };
        const std::array<WeightRow, 3> rows{{
            {QStringLiteral("Pond. A (Voz/Ouvido)"),
             QStringLiteral("Fast: %1").arg(formatDbValue(snap.fastA)),
             QStringLiteral("Slow: %1").arg(formatDbValue(snap.slowA)),
             QStringLiteral("LAeq: %1").arg(formatDbValue(snap.leqA)),
             QColor("#4FC3F7")},
            {QStringLiteral("Pond. C (PA + Sub)"),
             QStringLiteral("Fast: %1").arg(formatDbValue(snap.fastC)),
             QStringLiteral("Slow: %1").arg(formatDbValue(snap.slowC)),
             QStringLiteral("LCeq: %1").arg(formatDbValue(snap.leqC)),
             QColor("#80CBC4")},
            {QStringLiteral("Linear Z & Picos"),
             QStringLiteral("Fast Z: %1").arg(formatDbValue(snap.fastZ)),
             QStringLiteral("Peak C: %1").arg(formatDbValue(snap.peakC)),
             QStringLiteral("Peak Z: %1").arg(formatDbValue(snap.peakZ)),
             QColor("#FFAB91")}
        }};

        QFont rowFont = font();
        rowFont.setPointSizeF(8.3);
        rowFont.setBold(true);
        p.setFont(rowFont);

        for (const auto& r : rows) {
            if (y + rowH > box.bottom() - 48) break;
            const QRect rr(box.left() + pad, y, box.width() - 2 * pad, rowH - 2);
            p.setBrush(QColor("#111925"));
            p.setPen(QColor("#1D2B3E"));
            p.drawRoundedRect(rr, 4, 4);

            const int wName = static_cast<int>(rr.width() * 0.36);
            const int wCol  = (rr.width() - wName) / 3;
            p.setPen(QColor("#A9BCD6"));
            p.drawText(QRect(rr.left() + 7, rr.top(), wName - 7, rr.height()), Qt::AlignVCenter | Qt::AlignLeft, r.label);

            p.setPen(r.color);
            p.drawText(QRect(rr.left() + wName, rr.top(), wCol, rr.height()), Qt::AlignVCenter | Qt::AlignLeft, r.c1);
            p.drawText(QRect(rr.left() + wName + wCol, rr.top(), wCol, rr.height()), Qt::AlignVCenter | Qt::AlignLeft, r.c2);
            p.drawText(QRect(rr.left() + wName + 2 * wCol, rr.top(), wCol, rr.height()), Qt::AlignVCenter | Qt::AlignLeft, r.c3);
            y += rowH;
        }

        // Bottom card: Subgrave vs Voz differential (dBC - dBA)
        const QRect balRect(box.left() + pad, box.bottom() - 44, box.width() - 2 * pad, 36);
        if (balRect.top() >= y) {
            p.setBrush(QColor("#121B28"));
            p.setPen(QColor("#24364E"));
            p.drawRoundedRect(balRect, 5, 5);

            const float diffCA = trk.cMinusADb();
            QString verdict = QStringLiteral("Aguardando áudio...");
            QColor vCol("#8CA0BC");
            if (trk.hasValidReading()) {
                if (diffCA > 16.0f) {
                    verdict = QStringLiteral("dBC − dBA = +%1 dB  (⚠ Subgrave elevado sobre a voz)").arg(diffCA, 0, 'f', 1);
                    vCol = QColor("#FFD54F");
                } else if (diffCA >= 5.0f) {
                    verdict = QStringLiteral("dBC − dBA = +%1 dB  (✔ Equilíbrio Subgrave × Voz ideal)").arg(diffCA, 0, 'f', 1);
                    vCol = QColor("#00E676");
                } else {
                    verdict = QStringLiteral("dBC − dBA = %1%2 dB  (Predominância vocal / pouco subgrave)")
                        .arg(diffCA >= 0.0f ? QStringLiteral("+") : QString())
                        .arg(diffCA, 0, 'f', 1);
                    vCol = QColor("#4DD0E1");
                }
            }
            p.setFont(rowFont);
            p.setPen(vCol);
            p.drawText(balRect.adjusted(10, 0, -10, 0), Qt::AlignVCenter | Qt::AlignLeft,
                       QStringLiteral("Balanço Grave × Voz:  %1").arg(verdict));
        }
    }

    void drawHistoryCard(QPainter& p,
                         const QRect& box,
                         const dsp::SplSnapshot& snap,
                         dsp::SplPrimaryMetric metric,
                         float warnLim,
                         float alarmLim) {
        p.setBrush(QColor("#0B1018"));
        p.setPen(QPen(QColor("#1F2D40"), 1.2));
        p.drawRoundedRect(box, 8, 8);

        const int spanSec = std::clamp(owner_->cfg_.splHistorySpanSeconds, 60, 900);
        const QString unit = snap.calibrated ? QStringLiteral("dB SPL") : QStringLiteral("dBFS");

        QFont headFont = font();
        headFont.setPointSizeF(8.1);
        headFont.setBold(true);
        p.setFont(headFont);
        p.setPen(QColor("#9FB0C7"));
        p.drawText(box.adjusted(12, 5, -12, 0), Qt::AlignTop | Qt::AlignLeft,
                   QStringLiteral("Histórico de Decibéis no Tempo (últimos %1)   —   ● %2   ● LAeq   ● dBC Slow")
                       .arg(spanSec >= 60 ? QStringLiteral("%1 min").arg(spanSec / 60) : QStringLiteral("%1 s").arg(spanSec),
                            metricDisplayName(metric)));

        const QRect plot(box.left() + 48, box.top() + 25, std::max(40, box.width() - 62), std::max(36, box.height() - 44));
        p.fillRect(plot, QColor("#070A0F"));

        const float yMin = snap.calibrated ? 35.0f : -85.0f;
        const float yMax = snap.calibrated ? 130.0f : 3.0f;
        auto dbToY = [&](float db) -> double {
            const double norm = (yMax - std::clamp(db, yMin, yMax)) / std::max(1.0f, yMax - yMin);
            return plot.top() + norm * plot.height();
        };

        // Horizontal dB grid lines
        QFont axisFont = font();
        axisFont.setPointSizeF(7.4);
        p.setFont(axisFont);
        const float stepDb = 15.0f;
        for (float g = std::ceil(yMin / stepDb) * stepDb; g <= yMax - 2.0f; g += stepDb) {
            const int gy = static_cast<int>(std::round(dbToY(g)));
            p.setPen(QColor("#151F2E"));
            p.drawLine(plot.left(), gy, plot.right(), gy);
            p.setPen(QColor("#6E829E"));
            p.drawText(QRect(box.left() + 4, gy - 8, 40, 16), Qt::AlignRight | Qt::AlignVCenter,
                       QString::number(static_cast<int>(g)));
        }

        p.save();
        p.setClipRect(plot);

        // Danger red zone shading above Alarm Limit
        const double yLim  = dbToY(alarmLim);
        const double yWarn = dbToY(warnLim);
        if (yLim > plot.top()) {
            p.fillRect(QRectF(plot.left(), plot.top(), plot.width(), yLim - plot.top()),
                       QColor(255, 23, 68, 26));
        }

        // Dashed Warning & Alarm Limit horizontal lines
        p.setPen(QPen(QColor(255, 179, 0, 190), 1.2, Qt::DashLine));
        p.drawLine(QPointF(plot.left(), yWarn), QPointF(plot.right(), yWarn));

        p.setPen(QPen(QColor(255, 23, 68, 235), 1.6, Qt::DashLine));
        p.drawLine(QPointF(plot.left(), yLim), QPointF(plot.right(), yLim));

        p.setPen(QColor("#FF8A80"));
        p.drawText(QRectF(plot.left() + 6, std::max<double>(plot.top() + 1, yLim - 15.0), 170, 14),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("LIMITE: %1 %2").arg(alarmLim, 0, 'f', 1).arg(unit));

        // Plot time-history curves
        const auto& hist = owner_->history_;
        if (hist.size() >= 2) {
            const double tNow = hist.back().elapsedSec;
            const double tStart = tNow - static_cast<double>(spanSec);

            QPolygonF polyC;
            QPolygonF polyLeq;
            QPolygonF polyMain;
            for (const auto& pt : hist) {
                if (pt.elapsedSec < tStart) continue;
                const double xNorm = (pt.elapsedSec - tStart) / static_cast<double>(spanSec);
                const double x = plot.left() + std::clamp(xNorm, 0.0, 1.0) * plot.width();
                if (pt.slowCDb > -135.0f)   polyC.append(QPointF(x, dbToY(pt.slowCDb)));
                if (pt.leqADb > -135.0f)    polyLeq.append(QPointF(x, dbToY(pt.leqADb)));
                if (pt.primaryDb > -135.0f) polyMain.append(QPointF(x, dbToY(pt.primaryDb)));
            }

            if (polyC.size() >= 2) {
                p.setPen(QPen(QColor(128, 203, 196, 130), 1.2));
                p.drawPolyline(polyC);
            }
            if (polyLeq.size() >= 2) {
                p.setPen(QPen(QColor(255, 213, 79, 200), 1.5));
                p.drawPolyline(polyLeq);
            }
            if (polyMain.size() >= 2) {
                p.setPen(QPen(QColor("#29B6F6"), 2.0));
                p.drawPolyline(polyMain);

                // Highlight red dots where limit was exceeded
                p.setPen(Qt::NoPen);
                p.setBrush(QColor("#FF1744"));
                for (const auto& pt : hist) {
                    if (pt.elapsedSec < tStart || !pt.exceeded || pt.primaryDb <= -135.0f) continue;
                    const double xNorm = (pt.elapsedSec - tStart) / static_cast<double>(spanSec);
                    const double x = plot.left() + std::clamp(xNorm, 0.0, 1.0) * plot.width();
                    p.drawEllipse(QPointF(x, dbToY(pt.primaryDb)), 2.4, 2.4);
                }
            }
        } else {
            p.setPen(QColor("#60748E"));
            p.drawText(plot, Qt::AlignCenter,
                       QStringLiteral("Inicie a captura de áudio para gravar o gráfico histórico de decibéis em tempo real"));
        }

        p.restore();
        p.setPen(QColor("#1E2C3F"));
        p.setBrush(Qt::NoBrush);
        p.drawRect(plot);

        // X-axis time markers
        p.setFont(axisFont);
        p.setPen(QColor("#6E829E"));
        p.drawText(QRect(plot.left(), plot.bottom() + 2, 70, 14), Qt::AlignLeft | Qt::AlignVCenter,
                   spanSec >= 60 ? QStringLiteral("-%1 min").arg(spanSec / 60) : QStringLiteral("-%1 s").arg(spanSec));
        p.drawText(QRect(plot.center().x() - 35, plot.bottom() + 2, 70, 14), Qt::AlignCenter,
                   spanSec >= 120 ? QStringLiteral("-%1:%2").arg((spanSec / 2) / 60).arg((spanSec / 2) % 60, 2, 10, QLatin1Char('0'))
                                  : QStringLiteral("-30 s"));
        p.drawText(QRect(plot.right() - 60, plot.bottom() + 2, 60, 14), Qt::AlignRight | Qt::AlignVCenter,
                   QStringLiteral("Agora"));
    }

    DecibelMeterWidget* owner_{nullptr};
};

// ============================================================================
// DecibelMeterWidget
// ============================================================================

DecibelMeterWidget::DecibelMeterWidget(bool showDetachButton, QWidget* parent)
    : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(6);

    // Top Control Bar (direct user-configurable Limit, Alarm toggle, Metric, History & Actions)
    auto* ctrlBar = new QFrame(this);
    ctrlBar->setObjectName(QStringLiteral("panelFrame"));
    auto* cl = new QHBoxLayout(ctrlBar);
    cl->setContentsMargins(10, 6, 10, 6);
    cl->setSpacing(8);

    cl->addWidget(new QLabel(QStringLiteral("Medida:"), ctrlBar));
    cbMetric_ = new QComboBox(ctrlBar);
    cbMetric_->addItem(QStringLiteral("dBA Fast (LAF 125ms)"), static_cast<int>(dsp::SplPrimaryMetric::FastA));
    cbMetric_->addItem(QStringLiteral("dBA Slow (LAS 1.0s)"),  static_cast<int>(dsp::SplPrimaryMetric::SlowA));
    cbMetric_->addItem(QStringLiteral("LAeq (Média A)"),       static_cast<int>(dsp::SplPrimaryMetric::LeqA));
    cbMetric_->addItem(QStringLiteral("dBC Fast (LCF 125ms)"), static_cast<int>(dsp::SplPrimaryMetric::FastC));
    cbMetric_->addItem(QStringLiteral("dBC Slow (LCS 1.0s)"),  static_cast<int>(dsp::SplPrimaryMetric::SlowC));
    cbMetric_->addItem(QStringLiteral("LCeq (Média Graves)"),  static_cast<int>(dsp::SplPrimaryMetric::LeqC));
    cbMetric_->addItem(QStringLiteral("dBZ Fast (Linear)"),    static_cast<int>(dsp::SplPrimaryMetric::FastZ));
    cbMetric_->addItem(QStringLiteral("Pico C (LCpk)"),        static_cast<int>(dsp::SplPrimaryMetric::PeakC));
    cl->addWidget(cbMetric_);

    cl->addWidget(new QLabel(QStringLiteral("Atenção:"), ctrlBar));
    spWarnLimit_ = new QDoubleSpinBox(ctrlBar);
    spWarnLimit_->setDecimals(1);
    spWarnLimit_->setSingleStep(1.0);
    spWarnLimit_->setToolTip(QStringLiteral("Nível em que o mostrador entra na faixa amarela de atenção"));
    cl->addWidget(spWarnLimit_);

    auto* lblLim = new QLabel(QStringLiteral("LIMITE ALARME:"), ctrlBar);
    lblLim->setStyleSheet(QStringLiteral("color: #FF8A80; font-weight: bold;"));
    cl->addWidget(lblLim);

    spAlarmLimit_ = new QDoubleSpinBox(ctrlBar);
    spAlarmLimit_->setDecimals(1);
    spAlarmLimit_->setSingleStep(1.0);
    spAlarmLimit_->setStyleSheet(QStringLiteral(
        "QDoubleSpinBox { border: 1px solid #FF5252; background-color: #261016; color: #FFD0D6; font-weight: bold; }"));
    spAlarmLimit_->setToolTip(QStringLiteral("Defina aqui o limite máximo de decibéis para disparar o Alarme Visual!"));
    cl->addWidget(spAlarmLimit_);

    chkVisualAlarm_ = new QCheckBox(QStringLiteral("Alarme Piscante"), ctrlBar);
    chkVisualAlarm_->setChecked(true);
    chkVisualAlarm_->setToolTip(QStringLiteral("Pisca a borda e o painel em vermelho de alta visibilidade quando o nível atinge o limite definido (100% seguro sem emitir bipes no PA!)"));
    cl->addWidget(chkVisualAlarm_);

    cbHistorySpan_ = new QComboBox(ctrlBar);
    cbHistorySpan_->addItem(QStringLiteral("Hist: 1 min"), 60);
    cbHistorySpan_->addItem(QStringLiteral("Hist: 5 min"), 300);
    cbHistorySpan_->addItem(QStringLiteral("Hist: 15 min"), 900);
    cl->addWidget(cbHistorySpan_);

    cl->addStretch(1);

    btnCalibrate_ = new QPushButton(QStringLiteral("Calibrar / Igualar dB"), ctrlBar);
    btnCalibrate_->setObjectName(QStringLiteral("btnStart"));
    btnResetStats_ = new QPushButton(QStringLiteral("Zerar MIN/MAX/Alarme"), ctrlBar);
    btnExportCsv_ = new QPushButton(QStringLiteral("Exportar CSV"), ctrlBar);

    cl->addWidget(btnCalibrate_);
    cl->addWidget(btnResetStats_);
    cl->addWidget(btnExportCsv_);

    if (showDetachButton) {
        btnDetach_ = new QPushButton(QStringLiteral("Janela Flutuante ↗"), ctrlBar);
        btnDetach_->setToolTip(QStringLiteral("Abre o Decibelímetro em uma janela separada para usar junto com o gráfico RTA/FFT ou em um 2º monitor"));
        cl->addWidget(btnDetach_);
        connect(btnDetach_, &QPushButton::clicked, this, &DecibelMeterWidget::detachWindowRequested);
    }

    root->addWidget(ctrlBar);

    canvas_ = new DecibelMeterCanvas(this);
    root->addWidget(canvas_, 1);

    connect(cbMetric_, qOverload<int>(&QComboBox::currentIndexChanged), this, &DecibelMeterWidget::onMetricChanged);
    connect(spWarnLimit_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &DecibelMeterWidget::onWarnSpinChanged);
    connect(spAlarmLimit_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &DecibelMeterWidget::onLimitSpinChanged);
    connect(chkVisualAlarm_, &QCheckBox::toggled, this, &DecibelMeterWidget::onAlarmToggled);
    connect(cbHistorySpan_, qOverload<int>(&QComboBox::currentIndexChanged), this, &DecibelMeterWidget::onHistorySpanChanged);
    connect(btnCalibrate_, &QPushButton::clicked, this, &DecibelMeterWidget::calibrateRequested);
    connect(btnResetStats_, &QPushButton::clicked, this, [this]() {
        resetSessionStats();
        emit resetSessionRequested();
    });
    connect(btnExportCsv_, &QPushButton::clicked, this, &DecibelMeterWidget::onExportCsvClicked);

    syncThresholdSpinBoxes();
}

void DecibelMeterWidget::applyConfiguration(const core::AppConfiguration& cfg) {
    updatingControls_ = true;
    const bool calChanged = (cfg_.splCalibrated != cfg.splCalibrated);
    cfg_ = cfg;

    if (const int idx = cbMetric_->findData(cfg_.splPrimaryMetric); idx >= 0) {
        cbMetric_->setCurrentIndex(idx);
    }
    if (const int idx = cbHistorySpan_->findData(cfg_.splHistorySpanSeconds); idx >= 0) {
        cbHistorySpan_->setCurrentIndex(idx);
    }
    chkVisualAlarm_->setChecked(cfg_.splVisualAlarmEnabled);
    syncThresholdSpinBoxes();
    updatingControls_ = false;

    if (calChanged) {
        resetSessionStats();
    }
    canvas_->update();
}

void DecibelMeterWidget::syncThresholdSpinBoxes() {
    spWarnLimit_->blockSignals(true);
    spAlarmLimit_->blockSignals(true);

    if (cfg_.splCalibrated) {
        spWarnLimit_->setRange(40.0, 135.0);
        spWarnLimit_->setSuffix(QStringLiteral(" dB SPL"));
        spWarnLimit_->setValue(cfg_.splWarnThresholdDb);

        spAlarmLimit_->setRange(45.0, 140.0);
        spAlarmLimit_->setSuffix(QStringLiteral(" dB SPL"));
        spAlarmLimit_->setValue(cfg_.splLimitThresholdDb);
    } else {
        spWarnLimit_->setRange(-100.0, -1.0);
        spWarnLimit_->setSuffix(QStringLiteral(" dBFS"));
        spWarnLimit_->setValue(cfg_.splWarnDbfs);

        spAlarmLimit_->setRange(-95.0, 0.0);
        spAlarmLimit_->setSuffix(QStringLiteral(" dBFS"));
        spAlarmLimit_->setValue(cfg_.splLimitDbfs);
    }

    spWarnLimit_->blockSignals(false);
    spAlarmLimit_->blockSignals(false);
}

float DecibelMeterWidget::activeWarnThreshold() const noexcept {
    return cfg_.splCalibrated ? cfg_.splWarnThresholdDb : cfg_.splWarnDbfs;
}

float DecibelMeterWidget::activeLimitThreshold() const noexcept {
    return cfg_.splCalibrated
        ? std::max(cfg_.splWarnThresholdDb + 0.5f, cfg_.splLimitThresholdDb)
        : std::max(cfg_.splWarnDbfs + 0.5f, cfg_.splLimitDbfs);
}

void DecibelMeterWidget::pushSnapshot(const dsp::SplSnapshot& snap, float dtSec) {
    // If calibration state toggled asynchronously, re-sync spinbox ranges
    if (snap.calibrated != cfg_.splCalibrated) {
        cfg_.splCalibrated = snap.calibrated;
        syncThresholdSpinBoxes();
        resetSessionStats();
    }

    lastSnap_ = snap;
    const auto metric = static_cast<dsp::SplPrimaryMetric>(cfg_.splPrimaryMetric);
    const float warnLim = activeWarnThreshold();
    const float alarmLim = activeLimitThreshold();

    tracker_.update(snap, metric, warnLim, alarmLim, dtSec);

    alarmAnimPhase_ += dtSec * 6.0f;
    if (alarmAnimPhase_ > 62.83185f) alarmAnimPhase_ -= 62.83185f;

    if (tracker_.hasValidReading() && tracker_.currentDb() > -135.0f) {
        elapsedSec_ += static_cast<double>(std::clamp(dtSec, 0.0f, 1.0f));
        historySampleAccumSec_ += dtSec;
        if (historySampleAccumSec_ >= 0.10f) {
            historySampleAccumSec_ = 0.0f;
            SplHistoryPoint pt;
            pt.epochMs   = QDateTime::currentMSecsSinceEpoch();
            pt.elapsedSec = elapsedSec_;
            pt.primaryDb = tracker_.currentDb();
            pt.fastADb   = snap.fastA;
            pt.slowADb   = snap.slowA;
            pt.leqADb    = snap.leqA;
            pt.fastCDb   = snap.fastC;
            pt.slowCDb   = snap.slowC;
            pt.leqCDb    = snap.leqC;
            pt.peakCDb   = snap.peakC;
            pt.limitDb   = alarmLim;
            pt.exceeded  = tracker_.isLimitExceededNow();

            history_.push_back(pt);
            while (history_.size() > kMaxHistoryPoints) {
                history_.pop_front();
            }
        }
    }

    if (isVisible()) {
        canvas_->update();
    }
}

void DecibelMeterWidget::resetSessionStats() {
    tracker_.reset();
    history_.clear();
    elapsedSec_ = 0.0;
    historySampleAccumSec_ = 0.0f;
    canvas_->update();
}

void DecibelMeterWidget::onMetricChanged(int) {
    if (updatingControls_) return;
    cfg_.splPrimaryMetric = cbMetric_->currentData().toInt();
    tracker_.reset();
    emit configurationEdited(cfg_);
    canvas_->update();
}

void DecibelMeterWidget::onWarnSpinChanged(double val) {
    if (updatingControls_) return;
    if (cfg_.splCalibrated) {
        cfg_.splWarnThresholdDb = static_cast<float>(val);
        if (cfg_.splLimitThresholdDb < cfg_.splWarnThresholdDb + 0.5f) {
            cfg_.splLimitThresholdDb = cfg_.splWarnThresholdDb + 0.5f;
            syncThresholdSpinBoxes();
        }
    } else {
        cfg_.splWarnDbfs = static_cast<float>(val);
        if (cfg_.splLimitDbfs < cfg_.splWarnDbfs + 0.5f) {
            cfg_.splLimitDbfs = std::min(0.0f, cfg_.splWarnDbfs + 0.5f);
            syncThresholdSpinBoxes();
        }
    }
    emit configurationEdited(cfg_);
    canvas_->update();
}

void DecibelMeterWidget::onLimitSpinChanged(double val) {
    if (updatingControls_) return;
    if (cfg_.splCalibrated) {
        cfg_.splLimitThresholdDb = static_cast<float>(val);
        if (cfg_.splWarnThresholdDb > cfg_.splLimitThresholdDb - 0.5f) {
            cfg_.splWarnThresholdDb = cfg_.splLimitThresholdDb - 0.5f;
            syncThresholdSpinBoxes();
        }
    } else {
        cfg_.splLimitDbfs = static_cast<float>(val);
        if (cfg_.splWarnDbfs > cfg_.splLimitDbfs - 0.5f) {
            cfg_.splWarnDbfs = cfg_.splLimitDbfs - 0.5f;
            syncThresholdSpinBoxes();
        }
    }
    tracker_.clearAlarmLatch();
    emit configurationEdited(cfg_);
    canvas_->update();
}

void DecibelMeterWidget::onAlarmToggled(bool checked) {
    if (updatingControls_) return;
    cfg_.splVisualAlarmEnabled = checked;
    emit configurationEdited(cfg_);
    canvas_->update();
}

void DecibelMeterWidget::onHistorySpanChanged(int) {
    if (updatingControls_) return;
    cfg_.splHistorySpanSeconds = cbHistorySpan_->currentData().toInt();
    emit configurationEdited(cfg_);
    canvas_->update();
}

bool DecibelMeterWidget::exportHistoryCsv(const std::string& filePath) const {
    QFile file(QString::fromUtf8(filePath.data(), static_cast<qsizetype>(filePath.size())));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        return false;
    }

    const QString modeTag = !cfg_.splCalibrated
        ? QStringLiteral("dBFS_NAO_CALIBRADO")
        : (cfg_.splCalibrationMode == audio::SplCalibrationMode::ExternalReference
               ? QStringLiteral("dB_SPL_ESTIMADO_REF_EXTERNA")
               : QStringLiteral("dB_SPL_CALIBRADO_IEC"));

    QTextStream out(&file);
    out << "horario_iso,segundos,modo,medida_principal_dB,dBA_fast,dBA_slow,LAeq,dBC_fast,dBC_slow,LCeq,dBC_menos_dBA,peak_C,limite_alarme_dB,acima_do_limite\n";

    for (const auto& pt : history_) {
        const QString iso = QDateTime::fromMSecsSinceEpoch(pt.epochMs).toString(Qt::ISODateWithMs);
        const float cMinusA = (pt.slowCDb > -135.0f && pt.slowADb > -135.0f) ? (pt.slowCDb - pt.slowADb) : 0.0f;
        out << iso << ','
            << QString::number(pt.elapsedSec, 'f', 2) << ','
            << modeTag << ','
            << QString::number(pt.primaryDb, 'f', 2) << ','
            << QString::number(pt.fastADb, 'f', 2) << ','
            << QString::number(pt.slowADb, 'f', 2) << ','
            << QString::number(pt.leqADb, 'f', 2) << ','
            << QString::number(pt.fastCDb, 'f', 2) << ','
            << QString::number(pt.slowCDb, 'f', 2) << ','
            << QString::number(pt.leqCDb, 'f', 2) << ','
            << QString::number(cMinusA, 'f', 2) << ','
            << QString::number(pt.peakCDb, 'f', 2) << ','
            << QString::number(pt.limitDb, 'f', 2) << ','
            << (pt.exceeded ? 1 : 0) << '\n';
    }
    out.flush();
    return file.error() == QFile::NoError;
}

void DecibelMeterWidget::onExportCsvClicked() {
    if (history_.empty()) {
        QMessageBox::information(this, QStringLiteral("Histórico de Decibéis"),
                                 QStringLiteral("Ainda não há pontos gravados no histórico. Inicie a captura de áudio primeiro."));
        return;
    }
    const QString defaultName = QStringLiteral("historico_decibeis_%1.csv")
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmm")));
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Exportar Histórico de Decibéis (.csv)"),
                                                      defaultName, QStringLiteral("Arquivos CSV (*.csv)"));
    if (path.isEmpty()) return;

    if (!exportHistoryCsv(path.toStdString())) {
        QMessageBox::warning(this, QStringLiteral("Erro ao Exportar"),
                             QStringLiteral("Não foi possível salvar o arquivo CSV no caminho selecionado."));
    }
}

} // namespace pa::ui
