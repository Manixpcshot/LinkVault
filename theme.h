#pragma once
#include <QString>
#include <QColor>
#include <QEasingCurve>
#include <QPointF>

namespace Theme {
struct Colors { QColor bg, card, border, text, muted, accent, accentHover, input, glass; };

// global UI state shared by custom-painted widgets
inline bool& darkRef()  { static bool d = false; return d; }
inline bool& animRef()  { static bool a = true;  return a; }
inline bool isDark()     { return darkRef(); }
inline bool animations() { return animRef(); }

// ---- accent presets (v3.3): one accent hue drives buttons, selection,
// input focus, chips and card highlights in both light and dark modes ----
struct AccentPreset { const char* name; const char* light; const char* dark; };
inline const AccentPreset* accentPresets(int* count = nullptr) {
    static const AccentPreset kPresets[] = {
        { "بنفش",    "#6C5CE7", "#8B7CFF" },  // 0 violet (default)
        { "کهربایی", "#C77414", "#F5A524" },  // 1 amber
        { "زمردی",   "#059669", "#34D399" },  // 2 emerald
        { "صورتی",   "#DB2777", "#F472B6" },  // 3 pink
        { "آبی",     "#0284C7", "#38BDF8" },  // 4 sky blue
        { "فیروزه‌ای", "#0D9488", "#2DD4BF" },// 5 teal
        { "سرخ",     "#DC2626", "#F87171" },  // 6 red
        { "نارنجی",  "#EA580C", "#FB923C" },  // 7 orange
        { "لیمویی",  "#65A30D", "#A3E635" },  // 8 lime
        { "نیلی",    "#4F46E5", "#818CF8" },  // 9 indigo
        { "ارغوانی", "#C026D3", "#E879F9" },  // 10 fuchsia
        { "رز",      "#E11D48", "#FB7185" },  // 11 rose
    };
    if (count) *count = int(sizeof(kPresets) / sizeof(kPresets[0]));
    return kPresets;
}
inline int& accentRef() { static int a = 0; return a; }
inline int accentIndex() { return accentRef(); }
inline void setAccent(int i) {
    int n = 0; accentPresets(&n);
    accentRef() = qBound(0, i, n - 1);
}
inline QColor accentColor(bool dark) {
    const AccentPreset& p = accentPresets()[accentRef()];
    return QColor(dark ? p.dark : p.light);
}

// ---- motion: cubic-bezier curves close to Windows 11 / Fluent motion ----
// 3.1: durations and curves live here (single source of truth) so every surface
// moves with the same soft rhythm: gentle starts, long decelerating tails,
// small overshoot only where a playful "spring" is wanted.
inline QEasingCurve bezier(qreal x1, qreal y1, qreal x2, qreal y2) {
    QEasingCurve c(QEasingCurve::BezierSpline);
    c.addCubicBezierSegment(QPointF(x1, y1), QPointF(x2, y2), QPointF(1, 1));
    return c;
}
inline QEasingCurve easeOut()    { return bezier(0.16, 1.0, 0.30, 1.0); }  // soft decelerate (enter / move)
inline QEasingCurve easeInOut()  { return bezier(0.45, 0.0, 0.55, 1.0); }  // point to point / cross-fade (gentler than 0.65/0.35)
inline QEasingCurve easeIn()     { return bezier(0.55, 0.0, 0.85, 0.45); } // exits
inline QEasingCurve easeSpring(qreal overshoot = 1.08) {                   // gentle overshoot (was OutBack 1.70)
    QEasingCurve c(QEasingCurve::OutBack);
    c.setOvershoot(overshoot);
    return c;
}

// Durations (ms), tuned for a calm, soft feel. `scaled()` honours the
// animations-off setting for animations that set durations directly.
namespace Motion {
inline constexpr int kMicro    = 140;  // presses, tiny state flips
inline constexpr int kFast     = 220;  // hover in/out of small controls
inline constexpr int kNormal   = 320;  // toggles, chips, menus
inline constexpr int kEnter    = 440;  // panels, page cross-fades
inline constexpr int kPage     = 540;  // page slide transitions
inline constexpr int kCardIn   = 640;  // card appearance (staggered on top)
inline constexpr int kSpring   = 540;  // switches / pins (with overshoot)
inline int scaled(int ms) { return animations() ? ms : 1; }
} // namespace Motion

// ---- background shells (v3.4): tinted neutral palettes independent of the
// accent. The accent/hover fields of the stored palettes are placeholders --
// colors() always overwrites them from the active accent preset. ----
struct BgScheme { const char* name; Colors light; Colors dark; };
inline const BgScheme* bgSchemes(int* count = nullptr) {
    static const BgScheme kSchemes[] = {
        { "پیش‌فرض",
          Colors{QColor("#F6F5FC"), QColor("#FFFFFF"), QColor("#E4E4F0"), QColor("#1E1F2B"), QColor("#767B8C"), QColor(), QColor(), QColor("#FFFFFF"), QColor(255, 255, 255, 215)},
          Colors{QColor("#12131C"), QColor("#1C1E2A"), QColor("#2C2F3E"), QColor("#ECEDF4"), QColor("#8B90A3"), QColor(), QColor(), QColor("#1F2230"), QColor(30, 33, 48, 215)} },
        { "اقیانوس",
          Colors{QColor("#EDF2F9"), QColor("#FFFFFF"), QColor("#D3DFF0"), QColor("#16233A"), QColor("#68798F"), QColor(), QColor(), QColor("#F4F7FC"), QColor(255, 255, 255, 215)},
          Colors{QColor("#0A1120"), QColor("#101A2E"), QColor("#223350"), QColor("#E6EDF9"), QColor("#8296B4"), QColor(), QColor(), QColor("#0D1526"), QColor(16, 24, 42, 215)} },
        { "جنگل",
          Colors{QColor("#EDF4EE"), QColor("#FFFFFF"), QColor("#CFE0D2"), QColor("#17301F"), QColor("#64806B"), QColor(), QColor(), QColor("#F2F7F2"), QColor(255, 255, 255, 215)},
          Colors{QColor("#0B140F"), QColor("#111F17"), QColor("#20392A"), QColor("#E4F2E6"), QColor("#7E9C85"), QColor(), QColor(), QColor("#0D1911"), QColor(17, 31, 23, 215)} },
        { "غروب",
          Colors{QColor("#FBF1E7"), QColor("#FFFFFF"), QColor("#EDD9C6"), QColor("#3A2415"), QColor("#97755C"), QColor(), QColor(), QColor("#FCF6EF"), QColor(255, 255, 255, 215)},
          Colors{QColor("#180F08"), QColor("#22170D"), QColor("#3B2A1A"), QColor("#F7E8D8"), QColor("#B08E71"), QColor(), QColor(), QColor("#1C120A"), QColor(34, 23, 13, 215)} },
        { "رز",
          Colors{QColor("#FBEEF3"), QColor("#FFFFFF"), QColor("#F2CFDD"), QColor("#3A1626"), QColor("#96687E"), QColor(), QColor(), QColor("#FCF3F6"), QColor(255, 255, 255, 215)},
          Colors{QColor("#160B11"), QColor("#20111A"), QColor("#3A2230"), QColor("#F9E6EF"), QColor("#AC8299"), QColor(), QColor(), QColor("#1A0E16"), QColor(32, 17, 26, 215)} },
        { "نیمه‌شب",
          Colors{QColor("#E9ECF3"), QColor("#FFFFFF"), QColor("#CFD5E4"), QColor("#141826"), QColor("#6B7488"), QColor(), QColor(), QColor("#F3F5FA"), QColor(255, 255, 255, 215)},
          Colors{QColor("#000000"), QColor("#0B0B0D"), QColor("#1F1F23"), QColor("#F2F2F5"), QColor("#8A8A93"), QColor(), QColor(), QColor("#101013"), QColor(10, 10, 12, 220)} },
        { "مونو",
          Colors{QColor("#F4F4F4"), QColor("#FFFFFF"), QColor("#DDDDDD"), QColor("#1C1C1C"), QColor("#767676"), QColor(), QColor(), QColor("#FFFFFF"), QColor(255, 255, 255, 215)},
          Colors{QColor("#101010"), QColor("#1A1A1A"), QColor("#2C2C2C"), QColor("#ECECEC"), QColor("#909090"), QColor(), QColor(), QColor("#161616"), QColor(26, 26, 26, 215)} },
    };
    if (count) *count = int(sizeof(kSchemes) / sizeof(kSchemes[0]));
    return kSchemes;
}
inline int& bgSchemeRef() { static int s = 0; return s; }
inline int bgSchemeIndex() { return bgSchemeRef(); }
inline void setBgScheme(int i) {
    int n = 0; bgSchemes(&n);
    bgSchemeRef() = qBound(0, i, n - 1);
}

// ---- corner roundness (v3.4): 0 sharp, 1 normal (default), 2 round ----
inline int& radiusRef() { static int r = 1; return r; }
inline int radiusIndex() { return radiusRef(); }
inline void setRadius(int i) { radiusRef() = qBound(0, i, 2); }

inline Colors colors(bool dark) {
    const BgScheme& sch = bgSchemes()[bgSchemeRef()];
    Colors c = dark ? sch.dark : sch.light;
    const QColor acc = accentColor(dark);
    c.accent = acc;
    c.accentHover = dark ? acc.lighter(115) : acc.darker(115);
    return c;
}
inline Colors colors() { return colors(isDark()); }

inline QColor mix(const QColor& a, const QColor& b, qreal t) {
    t = qBound<qreal>(0.0, t, 1.0);
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t, a.alphaF() + (b.alphaF() - a.alphaF()) * t);
}

inline QString css(const QColor& c) {
    return QString("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
}

inline QString styleSheet(bool dark) {
    const Colors p = colors(dark);
    QColor soft = p.accent; soft.setAlpha(dark ? 40 : 28);
    QString s = R"(
QWidget { color: @text; font-size: 14px; }
QMainWindow, QDialog, QMessageBox { background: @bg; }
QLabel, QCheckBox { background: transparent; }
QScrollArea, QScrollArea > QWidget, #gridHolder, #grid, #emptyBox, #page { background: transparent; border: none; }
#appTitle { font-size: 24px; font-weight: 700; }
#dialogTitle { font-size: 18px; font-weight: 700; }
#muted { color: @muted; font-size: 12px; }
#emptyTitle { font-size: 18px; font-weight: 700; }
#emptyText { color: @muted; font-size: 14px; }
#resultLabel { color: @muted; font-size: 12px; }
#gridSection { color: @muted; font-size: 13px; font-weight: 700; }
#error { color: #E5484D; font-size: 12px; }
#settingsCard { background: @glass; border: 1px solid @border; border-radius: 20px; }
#browserBar { background: @glass; border-bottom: 1px solid @border; }
#cardTitle { font-size: 15px; font-weight: 700; color: @accent; }
#rowTitle { font-size: 14px; font-weight: 600; }
#sep { background: @border; border: none; }
#kbd { background: @input; border: 1px solid @border; border-bottom: 2px solid @border; border-radius: 7px;
       padding: 3px 10px; font-size: 12px; font-weight: 600; }
QLineEdit { background: @input; border: 1px solid @border; border-radius: 12px; padding: 10px 14px;
            selection-background-color: @accent; selection-color: white; }
QLineEdit:focus { border: 1px solid @accent; }
QLineEdit#search { background: @glass; border-radius: 14px; padding: 9px 8px; }
QLineEdit#search:focus { border: 1px solid @accent; background: @input; }
QPushButton { background: @card; border: 1px solid @border; border-radius: 10px; padding: 9px 16px; }
QPushButton:hover { border-color: @accent; }
QPushButton:pressed { background: @soft; }
QPushButton#primary { background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 @accentHover, stop:1 @accent);
                      color: white; border: none; font-weight: 600; border-radius: 12px; padding: 10px 18px; }
QPushButton#primary:hover { background: @accentHover; }
QPushButton#primary:pressed { background: @accent; }
QPushButton#ghost { background: transparent; border: 1px solid transparent; color: @accent; font-weight: 600;
                    padding: 8px 14px; border-radius: 12px; }
QPushButton#ghost:hover { background: @soft; }
QPushButton#iconBtn { background: @glass; padding: 0; min-width: 42px; max-width: 42px; min-height: 42px;
                      max-height: 42px; border-radius: 12px; font-size: 18px; }
QPushButton#sortBtn { background: @glass; border-radius: 12px; padding: 8px 14px; font-size: 13px; }
QPushButton::menu-indicator { image: none; width: 0; }
QScrollBar:vertical { background: transparent; width: 10px; margin: 4px; }
QScrollBar::handle:vertical { background: @border; border-radius: 5px; min-height: 30px; }
QScrollBar::handle:vertical:hover { background: @accent; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
QMenu { background: @card; border: 1px solid @border; border-radius: 14px; padding: 6px; }
QMenu::item { padding: 8px 20px; border-radius: 9px; }
QMenu::item:selected { background: @accent; color: white; }
QMenu::item:checked { color: @accent; font-weight: 600; }
QMenu::item:checked:selected { color: white; }
QMenu::indicator { width: 0; }
QMenu::separator { height: 1px; background: @border; margin: 4px 8px; }
QToolTip { background: @card; color: @text; border: 1px solid @border; padding: 6px; }
QComboBox, QDateTimeEdit { background: @input; border: 1px solid @border; border-radius: 12px; padding: 9px 14px; }
QComboBox:hover, QDateTimeEdit:hover { border-color: @accent; }
QComboBox::drop-down { border: none; width: 26px; }
QComboBox QAbstractItemView { background: @card; border: 1px solid @border; border-radius: 10px; padding: 4px;
                              selection-background-color: @accent; selection-color: white; outline: none; }
QLineEdit#paletteInput { font-size: 17px; padding: 12px 16px; border-radius: 14px; }
QPushButton#emojiBtn { padding: 0; font-size: 18px; border-radius: 10px; background: @glass; }
QPushButton#emojiBtn:checked { background: @soft; border: 2px solid @accent; }
QPushButton:disabled { color: @muted; }
)";
    // longest keys first so "@accent" doesn't eat "@accentHover"
    s.replace("@accentHover", css(p.accentHover));
    s.replace("@accent", css(p.accent));
    s.replace("@border", css(p.border));
    s.replace("@muted", css(p.muted));
    s.replace("@input", css(p.input));
    s.replace("@glass", css(p.glass));
    s.replace("@soft", css(soft));
    s.replace("@text", css(p.text));
    s.replace("@card", css(p.card));
    s.replace("@bg", css(p.bg));

    // corner roundness (v3.4): later rules win over the base sheet above
    const int radius = radiusRef();
    if (radius != 1) {
        struct Radii { int card, btn, input, search, menu, item, kbd, combo, list, emoji; };
        const Radii r = radius == 0
            ? Radii{12, 6, 8, 9, 9, 6, 5, 8, 6, 6}      // sharp
            : Radii{28, 15, 17, 20, 20, 13, 10, 17, 15, 15};  // round
        QString radii = QStringLiteral(
            "#settingsCard { border-radius: @Rcpx; }"
            "QPushButton { border-radius: @Rbpx; }"
            "QPushButton#iconBtn { border-radius: @Ripx; }"
            "QPushButton#sortBtn { border-radius: @Ripx; }"
            "QLineEdit { border-radius: @Ripx; }"
            "QLineEdit#search { border-radius: @Rspx; }"
            "QLineEdit#paletteInput { border-radius: @Rspx; }"
            "QComboBox, QDateTimeEdit { border-radius: @Ripx; }"
            "QComboBox QAbstractItemView { border-radius: @Rlpx; }"
            "QMenu { border-radius: @Rmpx; }"
            "QMenu::item { border-radius: @Ritpx; }"
            "#kbd { border-radius: @Rkpx; }"
            "QPushButton#emojiBtn { border-radius: @Repx; }");
        radii.replace(QStringLiteral("@Rc"), QString::number(r.card));
        radii.replace(QStringLiteral("@Rb"), QString::number(r.btn));
        radii.replace(QStringLiteral("@Rip"), QString::number(r.input + 1));
        radii.replace(QStringLiteral("@Rit"), QString::number(r.item));
        radii.replace(QStringLiteral("@Ri"), QString::number(r.input));
        radii.replace(QStringLiteral("@Rsp"), QString::number(r.search));
        radii.replace(QStringLiteral("@Rs"), QString::number(r.search));
        radii.replace(QStringLiteral("@Rl"), QString::number(r.list));
        radii.replace(QStringLiteral("@Rm"), QString::number(r.menu));
        radii.replace(QStringLiteral("@Rk"), QString::number(r.kbd));
        radii.replace(QStringLiteral("@Re"), QString::number(r.emoji));
        s += radii;
    }
    return s;
}
}
