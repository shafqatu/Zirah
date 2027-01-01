#pragma once
// Zirah's style for Qt Widgets apps (QT_STYLE_OVERRIDE=zirah): Qt's Fusion
// with each Zirah theme's colours, type and corners, light or dark, so an
// app drawn with Qt Widgets (LibreOffice's Qt 6 windows in Zirah Office)
// sits on the desktop in the person's theme rather than in Fusion's grey.
// The theme comes from the shell's settings (~/.config/zirah/shell.json:
// theme, dark, accent, and Control Panel › Fonts' uiFont and textSize), read
// when the style starts; a theme changed later shows from the app's next start.
//
//   Frosted       light slate, white fields, the blue accent, Inter, soft corners
//   Glass         clear glass, pale green, the blue accent, soft corners
//   Gel           pale blue-grey, glossy blue selection, rounder buttons
//   Unix Classic  Motif's blue-grey, square, bevelled, IBM Plex Sans
//   Gray Classic  late-90s grey, square, bevelled, the violet selection, Chivo
//   Mono          one bit: white and black only, square, black selection
// Each theme's dark version follows the shell's night colours.
#include <QProxyStyle>
#include <QStylePlugin>

struct ZirahLook
{
    QString theme = QStringLiteral("Frosted");
    bool dark = false;
    QString accent;            // Frosted's own accent, if the person picked one
    bool square = false;       // the classic themes and Mono
    bool bevel = false;        // Unix Classic, Gray Classic
    bool mono = false;
    QString font;              // the theme's, or the person's own (Control Panel › Fonts)
    double textScale = 1.0;    // Control Panel › Fonts › Text size: Small 0.9, Large 1.15, Larger 1.3
    QPalette palette;
};

/** The look for a theme ("Frosted" … "Mono"), light or dark; uiFont is the
    person's own font ("" for the theme's), textSize the shell's name for the
    text size ("Default", "Small", "Large", "Larger"). */
ZirahLook zirahLook(const QString &theme, bool dark, const QString &accent = QString(), const QString &uiFont = QString(),
                    const QString &textSize = QString());
/** The look the shell's settings ask for now. */
ZirahLook zirahLookFromSettings();

class ZirahStyle : public QProxyStyle
{
    Q_OBJECT
  public:
    explicit ZirahStyle(const ZirahLook &look = zirahLookFromSettings());
    QPalette standardPalette() const override;
    void polish(QPalette &palette) override;
    void polish(QApplication *app) override;
    using QProxyStyle::polish;
    int pixelMetric(PixelMetric metric, const QStyleOption *option = nullptr, const QWidget *widget = nullptr) const override;
    void drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget = nullptr) const override;
    void drawControl(ControlElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget = nullptr) const override;
    const ZirahLook &look() const { return m_look; }

  private:
    ZirahLook m_look;
};

class ZirahStylePlugin : public QStylePlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "org.qt-project.Qt.QStyleFactoryInterface" FILE "zirahstyle.json")
  public:
    QStyle *create(const QString &key) override;
};
