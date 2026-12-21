#include "activation.h"

#include <QElapsedTimer>
#include <QEvent>
#include <QEventLoop>
#include <QPointer>
#include <QTimer>
#include <qpa/qplatformwindow_p.h>

// Asking for a token: Qt's own request (QNativeInterface::Private::QWaylandWindow,
// which LayerShellQt implements for the shell's layer surfaces too) with the
// serial of the person's last input and the surface that got it. Wayfire 0.9
// takes a token only if it was made with the seat and a serial the
// compositor really sent to this program (wlroots checks both), and a token
// lives 30 s and works once.

namespace zirah
{
namespace
{
// The window that last got a click, tap or key press, and when. An
// application-wide filter sees the input before the window's items do, so
// it's known by the time a click handler starts something.
class LastInput : public QObject
{
  public:
    QPointer<QWindow> window;
    QElapsedTimer when;

  protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::KeyPress:
        case QEvent::KeyRelease:
        case QEvent::TouchBegin:
        case QEvent::TouchEnd:
        case QEvent::TabletPress:
            if (auto *w = qobject_cast<QWindow *>(object)) {
                window = w;
                when.start();
            }
            break;
        default:
            break;
        }
        return false;
    }
};

LastInput *lastInput()
{
    static QPointer<LastInput> last;
    if (!last && qGuiApp) {
        last = new LastInput;
        last->setParent(qGuiApp);
        qGuiApp->installEventFilter(last);
    }
    return last;
}
}

QString activationToken()
{
    auto *app = qGuiApp ? qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>() : nullptr;
    LastInput *last = lastInput();
    if (!app || !last || !last->window || !last->when.isValid() || last->when.elapsed() > 10000) return {};
    auto *wl = last->window->nativeInterface<QNativeInterface::Private::QWaylandWindow>();
    if (!wl || !wl->surface()) return {};

    QString token;
    bool answered = false;
    QEventLoop loop;
    const QMetaObject::Connection done = QObject::connect(wl, &QNativeInterface::Private::QWaylandWindow::xdgActivationTokenCreated, &loop,
                                                          [&](const QString &t) {
                                                              token = t;
                                                              answered = true;
                                                              loop.quit();
                                                          });
    wl->requestXdgActivationToken(app->lastInputSerial());
    if (!answered) {
        // One round trip to the compositor. Clicks and keys wait meanwhile, so
        // nothing the person does runs inside this call.
        QTimer::singleShot(500, &loop, &QEventLoop::quit);
        loop.exec(QEventLoop::ExcludeUserInputEvents);
    }
    QObject::disconnect(done);
    return plausibleActivationToken(token) ? token : QString();
}

void useActivationTokens()
{
    lastInput();
    launchTokenSource() = [] { return activationToken(); };
}
}
