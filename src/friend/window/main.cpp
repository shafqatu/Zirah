// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-friend: the windows of "Help between friends" (../CONTRACT.md).
//   zirah-friend              asks the desktop to open the app
//   zirah-friend --asked      its window, started by the desktop with its socket:
//                              the first page, and "Get help from a friend"
//   zirah-friend --give       "Help a friend"
#include "activation.h"
#include "askedapp.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "giveapp.h"
#include "pictures.h"
#include "themeicon.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>

#include <cstdio>

int main(int argc, char *argv[])
{
    const QByteArray first = argc > 1 ? argv[1] : "";
    const QString sample = qEnvironmentVariable("ZIRAH_FRIEND_SAMPLE");
    const bool asked = first == "--asked", give = first == "--give";
    if (argc > 2 || (argc == 2 && !asked && !give)) {
        std::fprintf(stderr, "usage: zirah-friend [--give]\n");
        return 2;
    }
    if (asked && !AskedApp::takeSocket() && sample.isEmpty()) {
        std::fprintf(stderr, "zirah-friend --asked is started by the desktop only\n");
        return 2;
    }
    if (argc == 1) {
        QCoreApplication app(argc, argv);
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"), QStringLiteral("org.zirah.Shell"), QStringLiteral("HelpFromAFriend"));
        const QDBusMessage r = QDBusConnection::sessionBus().call(m, QDBus::Block, 5000);
        if (r.type() != QDBusMessage::ErrorMessage) return 0;
        std::fprintf(stderr, "zirah-friend: the desktop doesn't answer: %s\n", qPrintable(r.errorMessage()));
        return 1;
    }

    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-friend"));
    app.setOrganizationName(QStringLiteral("Zirah"));
    // (two programs, one app: one name and one place in the dock)
    app.setApplicationDisplayName(QObject::tr("Help between friends"));
    app.setDesktopFileName(QStringLiteral("org.zirah.Friend"));
    QIcon::setFallbackThemeName(QStringLiteral("Adwaita"));
    QIcon::setThemeName(QStringLiteral("Papirus"));
    zirah::useActivationTokens();
    AskedApp::setSample(sample);
    GiveApp::setSample(sample);

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.addImageProvider(QStringLiteral("themeicon"), new zirah::ThemeIconProvider);
    engine.addImageProvider(QStringLiteral("friendpicture"), new friendpictures::Provider);
    engine.loadFromModule("Zirah.Friend", asked ? "AskedMain" : "GiveMain");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}
