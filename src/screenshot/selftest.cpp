#include "selftest.h"

#include "app.h"
#include "settings.h"

#include <QClipboard>
#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QQuickWindow>
#include <QScreen>
#include <QTimer>

namespace selftest
{
namespace
{
void snap(const QString &name)
{
    const QString dir = qEnvironmentVariable("ZIRAH_SCREENSHOT_SNAPSHOTS", QStringLiteral("."));
    QDir().mkpath(dir);
    int n = 0;
    for (QWindow *w : QGuiApplication::topLevelWindows()) {
        auto *qw = qobject_cast<QQuickWindow *>(w);
        if (!qw || !qw->isVisible()) continue;
        const QImage img = qw->grabWindow();
        // Fully see-through windows (the idle thumbnail, other screens) aren't worth a file
        bool empty = true;
        for (int y = 0; y < img.height() && empty; y += 7)
            for (int x = 0; x < img.width() && empty; x += 7)
                if (qAlpha(img.pixel(x, y)) > 8 && (img.pixel(x, y) & 0xF0F0F0) != 0) empty = false;
        if (empty) continue;
        const QString title = qw->title().isEmpty() ? QStringLiteral("window") : qw->title().replace(' ', '-');
        img.save(QStringLiteral("%1/%2-%3-%4.png").arg(dir, name, title).arg(n++));
    }
}

void run(ScreenshotApp *app, QStringList steps)
{
    if (steps.isEmpty()) return;
    const QString step = steps.takeFirst().trimmed();
    const QString cmd = step.section(':', 0, 0).trimmed();
    const QString arg = step.section(':', 1).trimmed();
    const QString screen = QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->name() : QString();
    auto nums = [&arg] {
        QList<int> v;
        for (const QString &s : arg.split(',')) v << s.trimmed().toInt();
        return v;
    };
    int delay = 400;
    if (cmd == "bar") app->bar(arg);
    else if (cmd == "mode") app->setMode(arg);
    else if (cmd == "record") app->setRecordWhat(arg);
    else if (cmd == "sel") { const auto v = nums(); if (v.size() == 4) app->setSelection(QRectF(v[0], v[1], v[2], v[3]), screen); }
    else if (cmd == "views") app->setViewsForTest(QJsonDocument::fromJson(arg.toUtf8()).array().toVariantList());
    else if (cmd == "hover") { const QVariantList views = app->views(); const int i = arg.toInt(); if (i < views.size()) app->setHoverView(views.at(i).toMap().value("id").toInt()); }
    else if (cmd == "hoverscreen") app->setHoverOutput(screen);
    else if (cmd == "aim") { const auto v = nums(); if (v.size() == 2) app->setAim(screen, QPointF(v[0], v[1])); }
    else if (cmd == "pick") app->pickAtAim();
    else if (cmd == "msg") app->flashMessage(arg);
    else if (cmd == "scroll") app->startScrolling();
    else if (cmd == "thumb") app->showThumbForTest(arg);
    else if (cmd == "pin") app->pin(arg);
    else if (cmd == "timer") ShotSettings::instance()->set(QStringLiteral("timer"), arg.toInt());
    else if (cmd == "set") ShotSettings::instance()->set(arg.section('=', 0, 0), QJsonDocument::fromJson("[" + arg.section('=', 1).toUtf8() + "]").array().first().toVariant());
    else if (cmd == "take") app->take(false);
    else if (cmd == "edit") app->edit(arg.section(',', 0, 0), arg.section(',', 1).isEmpty() ? QStringLiteral("markup") : arg.section(',', 1));
    else if (cmd == "clip") qInfo("selftest: clipboard text: %s; picture: %dx%d", qPrintable(QGuiApplication::clipboard()->text()),
                                  QGuiApplication::clipboard()->image().width(), QGuiApplication::clipboard()->image().height());
    else if (cmd == "whiteboard") app->setWhiteboardForTest(true);   // shows the button; nothing is sent
    else if (cmd == "snap") snap(arg);
    else if (cmd == "wait") delay = arg.toInt();
    else if (cmd == "cancel") app->cancel();
    else if (cmd == "quit") { QCoreApplication::exit(0); return; }
    else if (!cmd.isEmpty()) qWarning("selftest: unknown step %s", qPrintable(step));
    QTimer::singleShot(delay, app, [app, steps] { run(app, steps); });
}
}

bool start(ScreenshotApp *app)
{
    const QString script = qEnvironmentVariable("ZIRAH_SCREENSHOT_SCRIPT");
    if (script.isEmpty()) return false;
    const QStringList steps = script.split(';', Qt::SkipEmptyParts);
    QTimer::singleShot(600, app, [app, steps] { run(app, steps); });
    return true;
}
}
