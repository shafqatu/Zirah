// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-travel: pack for a trip, and unpack again (../CONTRACT.md).
//   zirah-travel             the next step: pack, or the pass while away
//   zirah-travel --unpack    "Welcome home"
//   zirah-travel --copy      a trip's copy from another computer, on a drive here
//   zirah-travel --fetch     one file from what waits on a computer or in a cloud drive
#include "activation.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "themeicon.h"
#include "travelstart.h"

#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>

#include <cstdio>

QString TravelStart::s_page;

int main(int argc, char *argv[])
{
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-travel"));
    app.setOrganizationName(QStringLiteral("Zirah"));
    app.setApplicationDisplayName(QObject::tr("Travel"));
    app.setDesktopFileName(QStringLiteral("org.zirah.Travel"));
    QIcon::setFallbackThemeName(QStringLiteral("Adwaita"));
    QIcon::setThemeName(QStringLiteral("Papirus"));
    zirah::useActivationTokens();
    for (const QString &a : app.arguments().mid(1)) {
        if (a == QLatin1String("--unpack")) TravelStart::s_page = QStringLiteral("home");
        else if (a == QLatin1String("--copy")) TravelStart::s_page = QStringLiteral("copy");
        else if (a == QLatin1String("--fetch")) TravelStart::s_page = QStringLiteral("inside");
        else if (a == QLatin1String("--pack")) TravelStart::s_page = QStringLiteral("new");
        else {
            std::fprintf(stderr, "usage: zirah-travel [--pack | --unpack | --copy | --fetch]\n");
            return 2;
        }
    }

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.addImageProvider(QStringLiteral("themeicon"), new zirah::ThemeIconProvider);
    engine.loadFromModule("Zirah.Travel", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}
