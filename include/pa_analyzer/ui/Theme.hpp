#pragma once

#include <QColor>
#include <QString>

namespace pa::ui::theme {

inline const QColor kBgWindow("#0C0F14");
inline const QColor kBgPanel("#131822");
inline const QColor kBgControl("#1A2130");
inline const QColor kBorder("#253044");
inline const QColor kTextPrimary("#E6ECF5");
inline const QColor kTextSecondary("#8D9BB3");

inline const QColor kSpectrumLine("#29B6F6");
inline const QColor kSpectrumFillTop(41, 182, 246, 95);
inline const QColor kSpectrumFillBottom(41, 182, 246, 6);
inline const QColor kPeakHoldLine("#FF6D3B");
inline const QColor kGridMajor(255, 255, 255, 34);
inline const QColor kGridMinor(255, 255, 255, 14);
inline const QColor kRefLine(255, 193, 7, 110);

inline const QColor kAccentGreen("#00E676");
inline const QColor kAccentAmber("#FFB300");
inline const QColor kAccentRed("#FF3D57");
inline const QColor kAccentPink("#E040FB");

QString applicationStyleSheet();

} // namespace pa::ui::theme
