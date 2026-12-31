// Zirah's style for Qt Widgets apps (zirahstyle.h). The colours are the
// themes' own (src/ui/Theme.qml: the app window's sidebar, content, fields,
// buttons and selection, and the night versions); the shapes stay Fusion's,
// made square and bevelled in the classic themes and drawn in one bit in Mono.
#include "zirahstyle.h"
#include "../../common/surroundingcap.h"

#include <QApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QStandardPaths>
#include <QStyleFactory>
#include <QStyleOption>

namespace
{
struct Colors
{
    const char *window, *base, *alt, *text, *muted, *button, *buttonText, *highlight, *highlightText, *light, *dark, *link;
};

// Light and night colours of each theme (Theme.qml's app tokens)
const Colors &colorsFor(const QString &theme, bool dark)
{
    static const Colors frosted{"#EEF2F7", "#FFFFFF", "#F8FAFC", "#0F172A", "#475569", "#FFFFFF", "#0F172A", "#2563EB", "#FFFFFF", "#FFFFFF", "#94A3B8", "#2563EB"};
    static const Colors frostedNight{"#111827", "#0B1220", "#0F172A", "#E2E8F0", "#94A3B8", "#1E293B", "#E2E8F0", "#60A5FA", "#0B1220", "#334155", "#020617", "#60A5FA"};
    static const Colors glass{"#1E1E21", "#18181B", "#232326", "#F4F4F5", "#A1A1AA", "#2A2A2E", "#F4F4F5", "#60A5FA", "#0B1220", "#3F3F46", "#09090B", "#93C5FD"};
    static const Colors glassNight{"#141416", "#101012", "#18181B", "#F4F4F5", "#A1A1AA", "#232326", "#F4F4F5", "#60A5FA", "#0B1220", "#3F3F46", "#000000", "#93C5FD"};
    static const Colors gel{"#E3E9F1", "#FFFFFF", "#F3F6FA", "#111827", "#4B5563", "#E9EEF5", "#111827", "#2F72DA", "#FFFFFF", "#FFFFFF", "#9AA4B2", "#1E6FE0"};
    static const Colors gelNight{"#262C35", "#1A1F27", "#20262E", "#E5E7EB", "#9CA3AF", "#374151", "#F3F4F6", "#4C8DF0", "#FFFFFF", "#4B5563", "#0B0F16", "#7FB2FF"};
    static const Colors unixLight{"#B4B8C5", "#D3D6DE", "#C3C7D2", "#111111", "#2F3440", "#B4B8C5", "#111111", "#5D6F99", "#FFFFFF", "#E6E8EE", "#5E6373", "#2C3E70"};
    static const Colors unixNight{"#3A3F4B", "#2A2F3A", "#343946", "#E6E8EE", "#AEB4C2", "#3A3F4B", "#E6E8EE", "#8FA3D6", "#0E1014", "#5A6070", "#15171C", "#A9BAE6"};
    static const Colors gray{"#DDDDDD", "#FFFFFF", "#F2F2F2", "#000000", "#3A3A3A", "#E4E4E4", "#000000", "#4A4AC4", "#FFFFFF", "#FFFFFF", "#888888", "#2F2FA8"};
    static const Colors grayNight{"#2E2E2E", "#1E1E1E", "#262626", "#F2F2F2", "#BDBDBD", "#3A3A3A", "#F2F2F2", "#7C7CF0", "#FFFFFF", "#5A5A5A", "#000000", "#A5A5FF"};
    static const Colors mono{"#FFFFFF", "#FFFFFF", "#FFFFFF", "#000000", "#000000", "#FFFFFF", "#000000", "#000000", "#FFFFFF", "#FFFFFF", "#000000", "#000000"};
    static const Colors monoNight{"#000000", "#000000", "#000000", "#FFFFFF", "#FFFFFF", "#000000", "#FFFFFF", "#FFFFFF", "#000000", "#000000", "#FFFFFF", "#FFFFFF"};
    if (theme == QLatin1String("Glass")) return dark ? glassNight : glass;
    if (theme == QLatin1String("Gel")) return dark ? gelNight : gel;
    if (theme == QLatin1String("Unix Classic")) return dark ? unixNight : unixLight;
    if (theme == QLatin1String("Gray Classic")) return dark ? grayNight : gray;
    if (theme == QLatin1String("Mono")) return dark ? monoNight : mono;
    return dark ? frostedNight : frosted;
}

QColor c(const char *hex) { return QColor(QLatin1String(hex)); }
}

ZirahLook zirahLook(const QString &theme, bool dark, const QString &accent, const QString &uiFont, const QString &textSize)
{
    ZirahLook l;
    static const QStringList themes{"Frosted", "Glass", "Gel", "Unix Classic", "Gray Classic", "Mono"};
    l.theme = themes.contains(theme) ? theme : QStringLiteral("Frosted");
    l.dark = dark;
    l.accent = accent;
    l.square = l.theme == QLatin1String("Unix Classic") || l.theme == QLatin1String("Gray Classic") || l.theme == QLatin1String("Mono");
    l.bevel = l.theme == QLatin1String("Unix Classic") || l.theme == QLatin1String("Gray Classic");
    l.mono = l.theme == QLatin1String("Mono");
    l.font = l.theme == QLatin1String("Unix Classic") ? QStringLiteral("IBM Plex Sans") : l.theme == QLatin1String("Gray Classic") ? QStringLiteral("Chivo")
           : l.theme == QLatin1String("Mono") ? QStringLiteral("Atkinson Hyperlegible") : QStringLiteral("Inter");
    if (!uiFont.trimmed().isEmpty()) l.font = uiFont.trimmed();
    // The scales of Theme.scaleFor (src/ui/Theme.qml)
    l.textScale = textSize == QLatin1String("Small") ? 0.9 : textSize == QLatin1String("Large") ? 1.15 : textSize == QLatin1String("Larger") ? 1.3 : 1.0;
    const Colors &k = colorsFor(l.theme, dark);
    QPalette p;
    const QColor highlight = (l.theme == QLatin1String("Frosted") && !accent.isEmpty() && QColor(accent).isValid()) ? QColor(accent) : c(k.highlight);
    for (const QPalette::ColorGroup g : {QPalette::Active, QPalette::Inactive}) {
        p.setColor(g, QPalette::Window, c(k.window));
        p.setColor(g, QPalette::WindowText, c(k.text));
        p.setColor(g, QPalette::Base, c(k.base));
        p.setColor(g, QPalette::AlternateBase, c(k.alt));
        p.setColor(g, QPalette::ToolTipBase, c(k.base));
        p.setColor(g, QPalette::ToolTipText, c(k.text));
        p.setColor(g, QPalette::PlaceholderText, c(k.muted));
        p.setColor(g, QPalette::Text, c(k.text));
        p.setColor(g, QPalette::Button, c(k.button));
        p.setColor(g, QPalette::ButtonText, c(k.buttonText));
        p.setColor(g, QPalette::BrightText, dark ? QColor("#FFFFFF") : QColor("#DC2626"));
        p.setColor(g, QPalette::Highlight, highlight);
        p.setColor(g, QPalette::HighlightedText, c(k.highlightText));
        p.setColor(g, QPalette::Link, c(k.link));
        p.setColor(g, QPalette::LinkVisited, c(k.link));
        p.setColor(g, QPalette::Light, c(k.light));
        p.setColor(g, QPalette::Midlight, QColor(c(k.light)).darker(l.mono ? 100 : 104));
        p.setColor(g, QPalette::Mid, QColor(c(k.dark)).lighter(l.mono ? 100 : 125));
        p.setColor(g, QPalette::Dark, c(k.dark));
        p.setColor(g, QPalette::Shadow, l.mono ? c(k.text) : QColor(0, 0, 0, dark ? 160 : 90));
        p.setColor(g, QPalette::Accent, highlight);
    }
    // Greyed out: the text and muted colours halfway (Mono keeps one bit)
    const QColor off = l.mono ? c(k.text) : c(k.muted);
    for (const QPalette::ColorRole r : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) p.setColor(QPalette::Disabled, r, off);
    for (const QPalette::ColorRole r : {QPalette::Window, QPalette::Base, QPalette::Button, QPalette::AlternateBase, QPalette::Light, QPalette::Midlight,
                                        QPalette::Mid, QPalette::Dark, QPalette::Shadow, QPalette::Link, QPalette::ToolTipBase, QPalette::ToolTipText})
        p.setColor(QPalette::Disabled, r, p.color(QPalette::Active, r));
    p.setColor(QPalette::Disabled, QPalette::Highlight, l.mono ? c(k.text) : c(k.dark));
    p.setColor(QPalette::Disabled, QPalette::HighlightedText, c(k.highlightText));
    l.palette = p;
    return l;
}

ZirahLook zirahLookFromSettings()
{
    QFile f(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/zirah/shell.json"));
    QJsonObject o;
    if (f.open(QIODevice::ReadOnly)) o = QJsonDocument::fromJson(f.read(64 * 1024)).object();
    const QString theme = qEnvironmentVariable("ZIRAH_STYLE_THEME", o.value(QLatin1String("theme")).toString(QStringLiteral("Frosted")));
    const bool dark = qEnvironmentVariableIsSet("ZIRAH_STYLE_DARK") ? qEnvironmentVariableIntValue("ZIRAH_STYLE_DARK") != 0
                                                                     : o.value(QLatin1String("dark")).toBool(false);
    return zirahLook(theme, dark, o.value(QLatin1String("accent")).toString(), o.value(QLatin1String("uiFont")).toString(),
                     o.value(QLatin1String("textSize")).toString());
}

ZirahStyle::ZirahStyle(const ZirahLook &look)
    : QProxyStyle(QStyleFactory::create(QStringLiteral("Fusion"))), m_look(look)
{
    setObjectName(QStringLiteral("zirah"));
}

QPalette ZirahStyle::standardPalette() const { return m_look.palette; }

void ZirahStyle::polish(QPalette &palette) { palette = m_look.palette; }

void ZirahStyle::polish(QApplication *app)
{
    QProxyStyle::polish(app);
    app->setPalette(m_look.palette);
    // The words: the theme's font (or the person's own) at Zirah's text size.
    // 9 points is 12 pixels, the size of most of Zirah's own words
    // (Theme.fs(12)); LibreOffice takes its menus', toolbars' and dialogs'
    // type from this font, in whole points.
    QFont f = app->font();
    if (!m_look.font.isEmpty()) f.setFamilies({m_look.font, QStringLiteral("Inter"), QStringLiteral("DejaVu Sans")});
    if (m_look.mono) f.setStyleStrategy(QFont::NoAntialias);
    f.setPointSizeF(9.0 * m_look.textScale);
    app->setFont(f);
}

int ZirahStyle::pixelMetric(PixelMetric metric, const QStyleOption *option, const QWidget *widget) const
{
    switch (metric) {
    case PM_DefaultFrameWidth:
        return m_look.bevel ? 2 : QProxyStyle::pixelMetric(metric, option, widget);
    case PM_ScrollBarExtent:
        return m_look.square ? 16 : 12;
    default:
        return QProxyStyle::pixelMetric(metric, option, widget);
    }
}

namespace
{
// A square box: bevelled (raised or sunk) in the classic themes, outlined in Mono
void squareBox(QPainter *p, const QRect &r, const QPalette &pal, bool sunken, bool bevel, bool mono, const QColor &fill)
{
    p->save();
    p->setRenderHint(QPainter::Antialiasing, false);
    p->fillRect(r, fill);
    if (mono) {
        p->setPen(pal.color(QPalette::WindowText));
        p->drawRect(r.adjusted(0, 0, -1, -1));
    } else if (bevel) {
        const QColor hi = pal.color(QPalette::Light), lo = pal.color(QPalette::Dark);
        p->setPen(sunken ? lo : hi);
        p->drawLine(r.topLeft(), r.topRight());
        p->drawLine(r.topLeft(), r.bottomLeft());
        p->drawLine(r.topLeft() + QPoint(1, 1), r.topRight() + QPoint(-1, 1));
        p->drawLine(r.topLeft() + QPoint(1, 1), r.bottomLeft() + QPoint(1, -1));
        p->setPen(sunken ? hi : lo);
        p->drawLine(r.bottomLeft(), r.bottomRight());
        p->drawLine(r.topRight(), r.bottomRight());
        p->drawLine(r.bottomLeft() + QPoint(1, -1), r.bottomRight() + QPoint(-1, -1));
        p->drawLine(r.topRight() + QPoint(-1, 1), r.bottomRight() + QPoint(-1, -1));
    } else {
        p->setPen(pal.color(QPalette::Dark));
        p->drawRect(r.adjusted(0, 0, -1, -1));
    }
    p->restore();
}
}

void ZirahStyle::drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const
{
    if (!m_look.square) {
        QProxyStyle::drawPrimitive(element, option, painter, widget);
        return;
    }
    const QPalette &pal = option->palette;
    const bool sunken = option->state & (State_Sunken | State_On);
    switch (element) {
    case PE_PanelButtonCommand:
    case PE_PanelButtonBevel: {
        QColor fill = pal.color(QPalette::Button);
        if (m_look.mono && sunken) fill = pal.color(QPalette::WindowText);
        else if (option->state & State_MouseOver && !m_look.mono) fill = fill.lighter(106);
        squareBox(painter, option->rect, pal, sunken, m_look.bevel, m_look.mono, fill);
        return;
    }
    case PE_PanelButtonTool:
        if (option->state & (State_Sunken | State_On | State_MouseOver))
            squareBox(painter, option->rect, pal, sunken, m_look.bevel, m_look.mono,
                      m_look.mono && sunken ? pal.color(QPalette::WindowText) : pal.color(QPalette::Button));
        return;
    case PE_FrameLineEdit:
    case PE_Frame:
    case PE_FrameMenu:
    case PE_FrameGroupBox:
    case PE_FrameTabWidget:
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, false);
        if (m_look.bevel) {
            const QRect r = option->rect;
            painter->setPen(pal.color(QPalette::Dark));
            painter->drawLine(r.topLeft(), r.topRight());
            painter->drawLine(r.topLeft(), r.bottomLeft());
            painter->setPen(pal.color(QPalette::Light));
            painter->drawLine(r.bottomLeft(), r.bottomRight());
            painter->drawLine(r.topRight(), r.bottomRight());
        } else {
            painter->setPen(pal.color(QPalette::WindowText));
            painter->drawRect(option->rect.adjusted(0, 0, -1, -1));
        }
        painter->restore();
        return;
    case PE_IndicatorCheckBox: {
        const QRect r = option->rect.adjusted(0, 0, -1, -1);
        squareBox(painter, r, pal, true, m_look.bevel, m_look.mono, pal.color(QPalette::Base));
        if (option->state & (State_On | State_NoChange)) {
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing, !m_look.mono);
            painter->setPen(QPen(m_look.mono ? pal.color(QPalette::Text) : pal.color(QPalette::Highlight), 2));
            painter->drawLine(QPointF(r.left() + 3, r.center().y()), QPointF(r.center().x() - 1, r.bottom() - 3));
            painter->drawLine(QPointF(r.center().x() - 1, r.bottom() - 3), QPointF(r.right() - 3, r.top() + 3));
            painter->restore();
        }
        return;
    }
    case PE_FrameFocusRect:
        painter->save();
        painter->setPen(QPen(pal.color(QPalette::WindowText), 1, Qt::DotLine));
        painter->drawRect(option->rect.adjusted(0, 0, -1, -1));
        painter->restore();
        return;
    default:
        QProxyStyle::drawPrimitive(element, option, painter, widget);
    }
}

void ZirahStyle::drawControl(ControlElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const
{
    if (m_look.square && element == CE_TabBarTabShape) {
        const bool selected = option->state & State_Selected;
        const QRect r = option->rect.adjusted(0, selected ? 0 : 2, -1, 0);
        squareBox(painter, r, option->palette, false, m_look.bevel, m_look.mono,
                  selected ? option->palette.color(QPalette::Window) : option->palette.color(QPalette::Button).darker(m_look.mono ? 100 : 106));
        return;
    }
    if (m_look.mono && element == CE_MenuItem) {
        // One bit: a highlighted item is black with white words
        QProxyStyle::drawControl(element, option, painter, widget);
        return;
    }
    QProxyStyle::drawControl(element, option, painter, widget);
}

QStyle *ZirahStylePlugin::create(const QString &key)
{
    if (key.compare(QLatin1String("zirah"), Qt::CaseInsensitive) != 0) return nullptr;
    // The style is LibreOffice's one way in: its writing keeps long
    // paragraphs typable too, as Zirah's apps (src/common/surroundingcap.h)
    zirah::keepSurroundingTextShort();
    return new ZirahStyle;
}
