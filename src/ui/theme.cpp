#include "theme.h"
#include <QPixmap>

QIcon Theme::icon(Symbol symbol, QString color)
{
    static const char *paths[] = {
        "M2 12H5L8 4L12 20L16 7L19 12H22",
        "M5 5H19L21 8L19 17H5L3 8ZM8 9H8.2M12 9H12.2M16 9H16.2M10 13H10.2M14 13H14.2",
        "M3 7H20L16 3M21 17H4L8 21",
        "M8 4H4V20H8M16 4H20V20H16M9 12H15",
        "M3 19V5H10L13 8H21V19ZM3 11H21",
        "M12 2V11M6 5A9 9 0 1 0 18 5",
        "M3 4L21 12L3 20L6 12ZM6 12H20",
        "M3 6H21M9 6V3H15V6M6 6L7 21H17L18 6M10 10V17M14 10V17",
        "M4 5L11 12L4 19M13 19H21",
        "M6 9L12 15L18 9",
        "M8 5V19M16 5V19",
        "M6 4L19 12L6 20Z"
    };
    auto svg = QString(R"(<svg xmlns="http://www.w3.org/2000/svg" width="72" height="72" viewBox="0 0 24 24">
        <path d="%1" fill="none" stroke="%2" stroke-width="2" stroke-linejoin="round" stroke-linecap="round"/>
        </svg>)").arg(paths[symbol],color);
    QPixmap image;
    image.loadFromData(svg.toUtf8(),"SVG");
    return QIcon(image);
}

QString Theme::stylesheet()
{
    return R"(
        QWidget { color:#e3e8f2; font-size:13px; }
        #workspace { background:#0d1016; }
        #header { background:#151920; border-bottom:1px solid #292f3b; }
        #brand { font-size:20px; font-weight:700; color:#f4f8ff; }
        #divider { background:#343a46; }
        #state { color:#a9b7c8; background:#232a35; padding:5px 11px; border-radius:12px; }
        #muted, #stats { color:#98a7bc; font-size:12px; }
        #heading { font-size:14px; font-weight:600; color:#e6edf7; }
        #notice { color:#f3b879; }
        #side, #panel, #monitor, #composer {
            background:#171b23; border:1px solid #2b323f; border-radius:12px;
        }
        #panel { border:none; }
        #panel QLabel { color:#aebacc; }
        #panel QLabel[fieldLabel="true"] { min-width:68px; }
        #panel QLabel#heading { color:#edf3fd; }
        QScrollArea { background:transparent; border:none; }
        QComboBox, QSpinBox, QLineEdit {
            background:#10141b; border:1px solid #333b49; padding:6px 9px;
            min-height:18px; border-radius:6px; selection-background-color:#276855;
        }
        QSpinBox QLineEdit { border:none; padding:0; min-height:0; }
        QComboBox:hover, QSpinBox:hover, QLineEdit:hover { border-color:#526074; }
        QComboBox:on { background:#192f2e; border-color:#62d9b3; }
        QComboBox:focus, QSpinBox:focus, QLineEdit:focus { border-color:#62d9b3; }
        QComboBox:disabled, QSpinBox:disabled, QLineEdit:disabled { color:#8492a6; }
        QComboBox::drop-down { border:none; width:26px; }
        QComboBox { padding:0 9px; min-height:30px; combobox-popup:0; }
        QComboBox QAbstractItemView {
            background:#1b222d; border:1px solid #404e61; padding:3px 0; outline:none;
        }
        QPushButton {
            color:#c6d1df; background:#212834; border:1px solid #343d4c;
            border-radius:7px; padding:7px 13px;
        }
        QPushButton:hover { background:#303948; border-color:#475368; }
        QPushButton:pressed { background:#131922; }
        QPushButton#action {
            color:#092a23; background:#70e2bd; font-weight:600;
            border:none; padding:10px 20px; border-radius:8px;
        }
        QPushButton#action:hover { background:#94f1d3; }
        QPushButton#action:disabled { background:#283739; color:#86aa9e; }
        QPushButton#apply { background:#1c3734; color:#86e9c8; border-color:#2c554b; }
        QPushButton#apply:hover { background:#264940; }
        QPushButton#tool { background:transparent; border:none; padding:6px 8px; }
        QPushButton#textMode, QPushButton#hexMode {
            background:#10141b; color:#aab8ca; padding:5px 10px; border:1px solid #35404e;
        }
        QPushButton#textMode { border-top-right-radius:0; border-bottom-right-radius:0; }
        QPushButton#hexMode { border-top-left-radius:0; border-bottom-left-radius:0; }
        QPushButton#textMode:checked, QPushButton#hexMode:checked {
            background:#23443e; border-color:#345d52; color:#81e6c4;
        }
        QPushButton#filter {
            background:transparent; border:1px solid #384253; color:#9aa9bf;
            padding:5px 9px; border-radius:6px;
        }
        QPushButton#filter:checked { background:#253344; color:#c5dcfa; border-color:#30445b; }
        QPushButton#filter:hover { border-color:#6b94bb; }
        QPushButton#filter:disabled { color:#697a90; background:#191f29; border-color:#293240; }
        QPushButton#tool:checked { background:#69472e; }
        QPushButton#tool:hover { background:#303846; }
        QPlainTextEdit { background:transparent; border:none; padding:4px; font-size:14px;
            selection-background-color:#295b58; color:#e0e9f4; }
        QPlainTextEdit#console {
            background:#0d121a; color:#d4e4fb; padding:15px; font-size:15px;
            border-top:1px solid #282f3b; border-bottom:1px solid #282f3b;
        }
        QCheckBox { spacing:7px; color:#c3cddd; }
        QCheckBox:disabled { color:#697688; }
        QCheckBox::indicator { width:13px; height:13px; border:1px solid #546074; border-radius:4px; }
        QCheckBox::indicator:checked { background:#70e2bd; border-color:#70e2bd; image:url(:/check.svg); }
        QCheckBox::indicator:disabled { background:#28303c; border-color:#3d4857; }
        QCheckBox::indicator:checked:disabled { background:#548a7d; border-color:#548a7d; }
        QComboBox::down-arrow { image:url(:/down.svg); width:14px; height:14px; }
        QScrollBar:vertical { width:7px; background:transparent; }
        QScrollBar:horizontal { height:7px; background:transparent; }
        QScrollBar::handle { background:#3a4555; border-radius:3px; min-height:28px; min-width:28px; }
        QScrollBar::add-line, QScrollBar::sub-line { height:0; width:0; }
        QScrollBar::add-page, QScrollBar::sub-page { background:none; }
        QToolTip { color:#eff6ff; background:#212b39; border:1px solid #435067; padding:4px; }
    )";
}
