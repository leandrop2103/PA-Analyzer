#include "pa_analyzer/ui/Theme.hpp"

namespace pa::ui::theme {

QString applicationStyleSheet() {
    return QStringLiteral(R"(
        QWidget {
            background-color: #0C0F14;
            color: #E6ECF5;
            font-family: "Segoe UI", "Inter", sans-serif;
            font-size: 10pt;
        }
        QMainWindow, QDialog {
            background-color: #0C0F14;
        }
        QFrame#panelFrame {
            background-color: #131822;
            border: 1px solid #253044;
            border-radius: 8px;
        }
        QLabel#sectionLabel {
            color: #8D9BB3;
            font-size: 8.5pt;
            font-weight: 600;
            letter-spacing: 0.6px;
        }
        QLabel#readoutLabel {
            background-color: #0F141D;
            border: 1px solid #253044;
            border-radius: 6px;
            padding: 4px 10px;
            font-family: "Consolas", "Cascadia Mono", monospace;
            font-size: 9.5pt;
            color: #29B6F6;
        }
        QLabel#statusBadge {
            background-color: #1A2130;
            border: 1px solid #2C3950;
            border-radius: 5px;
            padding: 3px 8px;
            font-size: 8.5pt;
            font-weight: 600;
            color: #B6C2D9;
        }
        QLabel#clipBadge {
            background-color: #1E1719;
            border: 1px solid #4A232B;
            border-radius: 5px;
            padding: 3px 10px;
            font-size: 8.5pt;
            font-weight: 700;
            color: #7D525B;
        }
        QLabel#clipBadge[clipping="true"] {
            background-color: #D50029;
            border: 1px solid #FF6B81;
            color: #FFFFFF;
        }
        QPushButton {
            background-color: #1A2130;
            border: 1px solid #2E3B52;
            border-radius: 6px;
            padding: 7px 14px;
            font-weight: 600;
            color: #E6ECF5;
            min-height: 22px;
        }
        QPushButton:hover {
            background-color: #232D42;
            border-color: #415575;
        }
        QPushButton:pressed {
            background-color: #151B28;
        }
        QPushButton:disabled {
            color: #5B677D;
            border-color: #1F2735;
            background-color: #121720;
        }
        QPushButton#btnStart {
            background-color: #0D472F;
            border-color: #00C853;
            color: #D9FFE8;
        }
        QPushButton#btnStart:hover {
            background-color: #126140;
        }
        QPushButton#btnStop {
            background-color: #3D1A21;
            border-color: #B71C3B;
            color: #FFD6DE;
        }
        QPushButton#btnStop:hover {
            background-color: #56232D;
        }
        QPushButton#btnPause[paused="true"] {
            background-color: #5E4300;
            border-color: #FFB300;
            color: #FFF3CC;
        }
        QPushButton#btnPinkNoise {
            background-color: #3B1B4A;
            border: 2px solid #C840E9;
            color: #F6DCFF;
            font-size: 10pt;
            font-weight: 700;
            padding: 8px 16px;
        }
        QPushButton#btnPinkNoise:hover {
            background-color: #522466;
            border-color: #E675FF;
        }
        QPushButton#btnPinkNoise[active="true"] {
            background-color: #A100C8;
            border: 2px solid #F3A6FF;
            color: #FFFFFF;
        }
        QComboBox {
            background-color: #1A2130;
            border: 1px solid #2E3B52;
            border-radius: 5px;
            padding: 5px 10px;
            color: #E6ECF5;
            min-height: 22px;
        }
        QComboBox:hover {
            border-color: #415575;
        }
        QComboBox::drop-down {
            border: none;
            width: 22px;
        }
        QComboBox QAbstractItemView {
            background-color: #151B26;
            border: 1px solid #2E3B52;
            selection-background-color: #244062;
            color: #E6ECF5;
        }
        QSlider::groove:horizontal {
            height: 6px;
            background: #232C3D;
            border-radius: 3px;
        }
        QSlider::handle:horizontal {
            width: 14px;
            margin: -5px 0;
            border-radius: 7px;
            background: #29B6F6;
            border: 1px solid #8BE0FF;
        }
        QSlider::sub-page:horizontal {
            background: #1C7FB0;
            border-radius: 3px;
        }
        QGroupBox {
            border: 1px solid #253044;
            border-radius: 6px;
            margin-top: 10px;
            padding-top: 12px;
            font-weight: 600;
            color: #B6C2D9;
        }
        QGroupBox::title {
            subcontrol-origin: margin;
            left: 10px;
            padding: 0 6px;
        }
        QSpinBox, QDoubleSpinBox {
            background-color: #1A2130;
            border: 1px solid #2E3B52;
            border-radius: 4px;
            padding: 4px 8px;
            color: #E6ECF5;
        }
        QStatusBar {
            background-color: #090C10;
            border-top: 1px solid #1E2736;
            color: #8D9BB3;
            font-size: 8.5pt;
        }
    )");
}

} // namespace pa::ui::theme
