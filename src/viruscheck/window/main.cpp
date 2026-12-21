// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-viruscheck: "Check for viruses" (../CONTRACT.md).
//   zirah-viruscheck PATH…    check these
//   zirah-viruscheck          what should I check?
//   zirah-viruscheck --how    how the virus check works
#include "activation.h"
#include "checkapp.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "themeicon.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QUrl>

#include <cstdio>

int main(int argc, char *argv[])
{
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-viruscheck"));
    app.setOrganizationName(QStringLiteral("Zirah"));
    app.setApplicationDisplayName(QObject::tr("Check for viruses"));
    app.setDesktopFileName(QStringLiteral("org.zirah.VirusCheck"));
    app.setQuitOnLastWindowClosed(false);                 // hidden, the check goes on
    QIcon::setFallbackThemeName(QStringLiteral("Adwaita"));
    QIcon::setThemeName(QStringLiteral("Papirus"));
    zirah::useActivationTokens();

    QStringList paths;
    bool how = false;
    for (const QString &a : app.arguments().mid(1)) {
        if (a == QLatin1String("--how")) {
            how = true;
            continue;
        }
        if (a.startsWith(QLatin1String("--"))) {
            std::fprintf(stderr, "usage: zirah-viruscheck [--how] [PATH…]\n");
            return 2;
        }
        const QString path = a.startsWith(QLatin1String("file:")) ? QUrl(a).toLocalFile() : a;
        const QFileInfo info(path);
        if (!path.isEmpty() && info.exists()) paths << info.absoluteFilePath();
        else std::fprintf(stderr, "zirah-viruscheck: %s isn't there\n", qPrintable(a));
    }
    // One that's checking this already, with its window away, comes back instead
    if (!how && qEnvironmentVariableIsEmpty("ZIRAH_VIRUS_SAMPLE") && paths.size() <= 1) {
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (bus.interface() && bus.interface()->isServiceRegistered(QStringLiteral("org.zirah.VirusCheck"))) {
            QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.VirusCheck"), QStringLiteral("/org/zirah/VirusCheck"), QStringLiteral("org.zirah.VirusCheck1"), QStringLiteral("Show"));
            m << paths.value(0) << qEnvironmentVariable("XDG_ACTIVATION_TOKEN");
            const QDBusReply<bool> r = bus.call(m, QDBus::Block, 3000);
            if (r.isValid() && r.value()) return 0;
        }
    }
    CheckApp::setStart(paths, how);

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.addImageProvider(QStringLiteral("themeicon"), new zirah::ThemeIconProvider);
    engine.loadFromModule("Zirah.VirusCheck", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}
