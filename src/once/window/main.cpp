// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-once-window: the windows of "Open it just this once" (oncewindow.h).
// Started by zirah-once only.
#include "activation.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "oncewindow.h"
#include "themeicon.h"

#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>

#include <cstdio>

int main(int argc, char *argv[])
{
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-once-window"));
    app.setOrganizationName(QStringLiteral("Zirah"));
    app.setApplicationDisplayName(QObject::tr("Just this once"));
    app.setDesktopFileName(QStringLiteral("org.zirah.Once"));
    QIcon::setFallbackThemeName(QStringLiteral("Adwaita"));
    QIcon::setThemeName(QStringLiteral("Papirus"));
    zirah::useActivationTokens();

    const QStringList args = app.arguments().mid(1);
    const QString mode = args.value(0), what = args.value(1);
    const bool byId = mode == QLatin1String("opening") || mode == QLatin1String("gone");
    if (what.isEmpty() || (mode != QLatin1String("ask") && !byId) || (byId && !zirah::once::validId(what))) {
        std::fprintf(stderr, "usage: zirah-once-window ask FILE|URL | opening ID | gone ID   (started by zirah-once)\n");
        return 2;
    }
    OnceWindow::setStart(mode, what);

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.addImageProvider(QStringLiteral("themeicon"), new zirah::ThemeIconProvider);
    engine.loadFromModule("Zirah.Once", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}
