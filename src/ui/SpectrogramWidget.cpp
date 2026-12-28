#include "pa_analyzer/ui/SpectrogramWidget.hpp"
#include "pa_analyzer/ui/UiTr.hpp"

#include "pa_analyzer/ui/Theme.hpp"

#include <QPainter>

#include <algorithm>
#include <cmath>

namespace pa::ui {

namespace {
// Must match SpectrumWidget left/right margins so frequencies align pixel-for-pixel
constexpr int kMarginLeft = 56;
constexpr int kMarginRight = 18;
constexpr int kMarginTop = 4;
constexpr int kMarginBottom = 18;
} // namespace

SpectrogramWidget::SpectrogramWidget(QWidget* parent)
    : QWidget(parent) {
    setMinimumHeight(135);
    setMaximumHeight(220);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    buildColorLut();
}

void SpectrogramWidget::buildColorLut() {
    // Acoustic thermal palette (Spectroid / Smaart style):
    //   0.00: #06080E (floor)
    //   0.22: #102A70 (deep blue)
    //   0.45: #00ACC1 (cyan)
    //   0.65: #00E676 (emerald green)
    //   0.82: #FFEA00 (yellow)
    //   0.93: #FF5722 (orange-red)
    //   1.00: #FFF8E1 (hot white-gold peak)
    struct Stop {
        float pos;
        int r, g, b;
    };
    static constexpr std::array<Stop, 7> kStops{{
        {0.00f,   6,   8,  14},
        {0.22f,  16,  42, 112},
        {0.45f,   0, 172, 193},
        {0.65f,   0, 230, 118},
        {0.82f, 255, 234,   0},
        {0.93f, 255,  87,  34},
        {1.00f, 255, 248, 225}
    }};

    for (int i = 0; i < 256; ++i) {
        const float t = static_cast<float>(i) / 255.0f;
        std::size_t s = 0;
        while (s + 2 < kStops.size() && t > kStops[s + 1].pos) {
            ++s;
        }
        const Stop& a = kStops[s];
        const Stop& b = kStops[s + 1];
        const float local = std::clamp((t - a.pos) / std::max(1e-5f, b.pos - a.pos), 0.0f, 1.0f);
        const int r = static_cast<int>(std::lround(a.r + (b.r - a.r) * local));
        const int g = static_cast<int>(std::lround(a.g + (b.g - a.g) * local));
        const int bl = static_cast<int>(std::lround(a.b + (b.b - a.b) * local));
        colorLut_[static_cast<std::size_t>(i)] = qRgb(r, g, bl);
    }
}

QRect SpectrogramWidget::plotRect() const noexcept {
    return QRect(kMarginLeft, kMarginTop,
                 std::max(16, width() - kMarginLeft - kMarginRight),
                 std::max(16, height() - kMarginTop - kMarginBottom));
}

void SpectrogramWidget::ensureBufferSize() {
    const QRect plot = plotRect();
    if (waterfall_.width() != plot.width() || waterfall_.height() != plot.height()) {
        waterfall_ = QImage(plot.width(), plot.height(), QImage::Format_RGB32);
        waterfall_.fill(colorLut_[0]);
        headRow_ = 0;
    }
}

void SpectrogramWidget::setViewRange(double minFreqHz, double maxFreqHz, double minDb, double maxDb) {
    const bool freqChanged = (std::abs(minFreqHz - minFreqHz_) > 0.5 || std::abs(maxFreqHz - maxFreqHz_) > 0.5);
    minFreqHz_ = std::max(10.0, minFreqHz);
    maxFreqHz_ = std::max(minFreqHz_ + 100.0, maxFreqHz);
    minDb_ = minDb;
    maxDb_ = std::max(minDb_ + 10.0, maxDb);
    if (freqChanged) {
        clearHistory();
    }
    update();
}

void SpectrogramWidget::clearHistory() {
    if (!waterfall_.isNull()) {
        waterfall_.fill(colorLut_[0]);
        headRow_ = 0;
    }
    update();
}

QRgb SpectrogramWidget::dbToColor(float db) const noexcept {
    const double norm = std::clamp((static_cast<double>(db) - minDb_) / std::max(1.0, maxDb_ - minDb_), 0.0, 1.0);
    const auto idx = static_cast<std::size_t>(std::lround(norm * 255.0));
    return colorLut_[std::min<std::size_t>(255, idx)];
}

void SpectrogramWidget::pushSpectrumFrame(const dsp::SpectrumFrame& frame) {
    if (frame.numBins < 2 || frame.binWidthHz <= 0.0) return;
    ensureBufferSize();
    const int w = waterfall_.width();
    const int h = waterfall_.height();
    if (w <= 2 || h <= 2) return;

    // Move circular write pointer upward so newest scanline renders at top edge
    headRow_ = (headRow_ - 1 + h) % h;
    auto* scanline = reinterpret_cast<QRgb*>(waterfall_.scanLine(headRow_));

    const double logMin = std::log10(minFreqHz_);
    const double logSpan = std::max(1e-6, std::log10(maxFreqHz_) - logMin);
    const double binW = frame.binWidthHz;
    const double maxIdx = static_cast<double>(frame.numBins - 1);

    for (int px = 0; px < w; ++px) {
        const double n0 = std::clamp((static_cast<double>(px) - 0.5) / static_cast<double>(w), 0.0, 1.0);
        const double n1 = std::clamp((static_cast<double>(px) + 0.5) / static_cast<double>(w), 0.0, 1.0);
        const double fLo = std::pow(10.0, logMin + n0 * logSpan);
        const double fHi = std::pow(10.0, logMin + n1 * logSpan);

        const double iLoF = fLo / binW;
        const double iHiF = fHi / binW;
        const auto iLo = static_cast<std::size_t>(std::clamp(std::floor(iLoF), 0.0, maxIdx));
        const auto iHi = static_cast<std::size_t>(std::clamp(std::ceil(iHiF), 0.0, maxIdx));

        float valDb = static_cast<float>(minDb_);
        if (iHi > iLo + 1) {
            valDb = frame.currentDb[iLo];
            for (std::size_t i = iLo + 1; i <= iHi; ++i) {
                if (frame.currentDb[i] > valDb) valDb = frame.currentDb[i];
            }
        } else {
            const double fc = 0.5 * (iLoF + iHiF);
            const auto idx0 = static_cast<std::size_t>(std::clamp(std::floor(fc), 0.0, maxIdx - 1));
            const double frac = std::clamp(fc - static_cast<double>(idx0), 0.0, 1.0);
            valDb = static_cast<float>(frame.currentDb[idx0] * (1.0 - frac) + frame.currentDb[idx0 + 1] * frac);
        }

        scanline[px] = dbToColor(valDb);
    }

    update();
}

void SpectrogramWidget::resizeEvent(QResizeEvent*) {
    ensureBufferSize();
}

void SpectrogramWidget::paintEvent(QPaintEvent*) {
    ensureBufferSize();
    QPainter p(this);
    p.fillRect(rect(), theme::kBgWindow);

    const QRect plot = plotRect();
    const int h = waterfall_.height();
    const int firstSliceH = h - headRow_;

    // Draw circular ring-buffered waterfall in 2 blits (newest at plot.top(), oldest at plot.bottom())
    if (firstSliceH > 0) {
        p.drawImage(QRect(plot.left(), plot.top(), plot.width(), firstSliceH),
                    waterfall_,
                    QRect(0, headRow_, waterfall_.width(), firstSliceH));
    }
    if (headRow_ > 0) {
        p.drawImage(QRect(plot.left(), plot.top() + firstSliceH, plot.width(), headRow_),
                    waterfall_,
                    QRect(0, 0, waterfall_.width(), headRow_));
    }

    // Left color scale bar inside margin
    const QRect barRect(kMarginLeft - 14, plot.top() + 2, 7, plot.height() - 4);
    for (int y = 0; y < barRect.height(); ++y) {
        const float ratio = 1.0f - static_cast<float>(y) / std::max(1, barRect.height() - 1);
        const auto lutIdx = static_cast<std::size_t>(std::clamp(static_cast<int>(ratio * 255.0f), 0, 255));
        p.fillRect(barRect.left(), barRect.top() + y, barRect.width(), 1, QColor(colorLut_[lutIdx]));
    }
    p.setPen(theme::kBorder);
    p.drawRect(barRect.adjusted(0, 0, -1, -1));
    p.drawRect(plot);

    // Label & time direction hint
    QFont f = font();
    f.setPointSizeF(7.5);
    p.setFont(f);
    p.setPen(theme::kTextSecondary);
    p.drawText(4, plot.top(), kMarginLeft - 18, 16, Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("0s"));
    p.drawText(plot.left(), plot.bottom() + 2, plot.width(), 15, Qt::AlignCenter,
               trUi("ESPECTROGRAMA (TEMPO ↓  |  ESCALA DE CORES SINCRONIZADA COM O RTA)"));
}

} // namespace pa::ui
