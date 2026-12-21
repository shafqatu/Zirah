// zirah-recorder-ui-test: pictures of the recorder's windows (not
// installed). Loads tests/UiTest.qml with the real module (files.cmake),
// waits, draws a stroke on the drawing surface, then saves every window.
//
//   QT_QPA_PLATFORM=offscreen zirah-recorder-ui-test trim|rec [FILE]
//       --theme NAME --dark 0|1 --out PREFIX [--wait MS]
#include "zirahapp.h"

#include <QGuiApplication>
#include <QMouseEvent>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QTimer>
#include <cmath>
#include <cstdio>

static QString arg(const QStringList &a, const QString &name, const QString &fallback = {})
{
    const int i = a.indexOf(name);
    return i >= 0 && i + 1 < a.size() ? a[i + 1] : fallback;
}

static void stroke(QWindow *w)
{
    // A loop and a tail, as on the board
    QList<QPointF> pts;
    for (int i = 0; i <= 40; ++i) {
        const double t = i / 40.0 * 6.0;
        pts << QPointF(120 + 140 * std::cos(t) * (1 - t / 12), 140 + 40 * std::sin(t));
    }
    auto send = [w](QEvent::Type type, QPointF p, Qt::MouseButtons buttons) {
        QMouseEvent e(type, p, w->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, buttons, Qt::NoModifier);
        QGuiApplication::sendEvent(w, &e);
    };
    send(QEvent::MouseButtonPress, pts.first(), Qt::LeftButton);
    for (const QPointF &p : pts) send(QEvent::MouseMove, p, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, pts.last(), Qt::NoButton);
}

int main(int argc, char **argv)
{
    qputenv("ZIRAH_RECORDER_TEST", "1");
    if (!qEnvironmentVariableIsSet("QT_QUICK_BACKEND")) qputenv("QT_QUICK_BACKEND", "software");
    QGuiApplication app(argc, argv);
    app.setDesktopFileName("org.zirah.Screenshot");
    const QStringList a = app.arguments();
    const QString mode = a.value(1);
    const QString out = arg(a, "--out", "shot");

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    QQmlComponent component(&engine);
    component.loadFromModule("Zirah.Screenshot", "UiTest");
    if (component.isError()) {
        for (const auto &e : component.errors()) fprintf(stderr, "%s\n", qPrintable(e.toString()));
        return 1;
    }
    QObject *root = component.createWithInitialProperties({{"mode", mode}, {"file", a.value(2)},
                                                          {"themeName", arg(a, "--theme", "Frosted")},
                                                          {"dark", arg(a, "--dark", "0") == "1"}});
    if (!root) {
        for (const auto &e : component.errors()) fprintf(stderr, "%s\n", qPrintable(e.toString()));
        return 1;
    }
    const int wait = arg(a, "--wait", "3500").toInt();
    if (mode == "rec") {
        QTimer::singleShot(wait - 1200, [] {
            for (QWindow *w : QGuiApplication::topLevelWindows())
                if (w->title() == QLatin1String("Drawing")) stroke(w);
        });
    }
    QTimer::singleShot(wait, [&] {
        int n = 0;
        for (QWindow *w : QGuiApplication::topLevelWindows()) {
            auto *q = qobject_cast<QQuickWindow *>(w);
            if (!q || !q->isVisible()) continue;
            const QString file = QStringLiteral("%1-%2.png").arg(out, q->title().isEmpty() ? QString::number(n) : q->title());
            q->grabWindow().save(file);
            printf("%s (%dx%d)\n", qPrintable(file), q->width(), q->height());
            ++n;
        }
        app.quit();
    });
    return app.exec();
}
