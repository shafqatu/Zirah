#pragma once
// Screenshot on the session bus: org.zirah.Screenshot at /org/zirah/Screenshot.
//
//   Bar()                      the capture bar (the kind of picture taken last)
//   Open(s mode, b copyOnly)   the bar on a mode ("" = as Bar()), e.g. ("", true) for
//                              Ctrl+Print: the bar with "copy only"
//   Area(b copyOnly)           the bar, on Area
//   Window(b copyOnly)         the window in use, at once (no bar): for the shell
//   Screen(b copyOnly)         the screen in use, at once (no bar): for the shell;
//                              anyone else's call shows Zirah's card first
//                              ("Terminal wants a picture of your screen", callers.h)
//   Colour()  Text()  Record() the bar, on Colour, Text or Record
//   StopRecording()            the shell's red light, and Super+Shift+R again
//   Edit(s path)  Pin(s path)  open a picture in the editor, or pin it on top
//   PickArea() → (b ok, s path)              for the portal: the person picks; the picture
//                                            goes to a private file in $XDG_RUNTIME_DIR
//   PickColour() → (b ok, d r, d g, d b)     for the portal: one click, 0..1 each
//
// copyOnly: put it on the clipboard without saving a file (Ctrl with the shortcut).
// Every request that reads the screen either shows the overlay for the person
// to choose, or (Window, Screen) flashes the screen and shows the thumbnail,
// so nothing is taken unseen; and Window and Screen are taken at once only
// for the shell, so nothing is taken without the person.
#include <QDBusContext>
#include <functional>
#include <QObject>

class ScreenshotApp;

class Service : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Screenshot")

  public:
    explicit Service(ScreenshotApp *app, QObject *parent = nullptr);
    bool registerOnBus();

  public slots:
    Q_SCRIPTABLE void Bar();
    Q_SCRIPTABLE void Open(const QString &mode, bool copyOnly);
    Q_SCRIPTABLE void Area(bool copyOnly);
    Q_SCRIPTABLE void Window(bool copyOnly);
    Q_SCRIPTABLE void Screen(bool copyOnly);
    Q_SCRIPTABLE void Colour();
    Q_SCRIPTABLE void Text();
    Q_SCRIPTABLE void Record();
    Q_SCRIPTABLE void StopRecording();
    Q_SCRIPTABLE void Edit(const QString &path);
    Q_SCRIPTABLE void Pin(const QString &path);
    Q_SCRIPTABLE bool PickArea(QString &path);
    Q_SCRIPTABLE bool PickColour(double &r, double &g, double &b);

  private:
    void later(std::function<void()> f);
    void takeNow(const QString &what, bool copyOnly);
    ScreenshotApp *m_app;
};
