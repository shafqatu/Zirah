// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-report: the professor's weekly report (../CONTRACT.md).
//   zirah-report                        the newest week
//   zirah-report 2026-W52 [--look ID]   a week, or one thing in it
//   zirah-report --weeks                the earlier weeks
//   zirah-report --how                  how the report is made
#include "activation.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "reportapp.h"
#include "themeicon.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>

#include <cstdio>

int main(int argc, char *argv[])
{
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-report"));
    app.setOrganizationName(QStringLiteral("Zirah"));
    app.setApplicationDisplayName(QObject::tr("Weekly report"));
    app.setDesktopFileName(QStringLiteral("org.zirah.WeeklyReport"));
    QIcon::setFallbackThemeName(QStringLiteral("Adwaita"));
    QIcon::setThemeName(QStringLiteral("Papirus"));
    zirah::useActivationTokens();

    const QStringList args = app.arguments().mid(1);
    for (qsizetype i = 0; i < args.size(); ++i) {
        const QString &a = args.at(i);
        if (a == QLatin1String("--look")) { ++i; continue; }
        if (a == QLatin1String("--weeks") || a == QLatin1String("--how") || weekly::Week::fromKey(a).valid()) continue;
        std::fprintf(stderr, "usage: zirah-report [YYYY-Wnn [--look ID] | --weeks | --how]\n");
        return 2;
    }

    // One window: a later start hands it what it wants to see
    const QString service = QStringLiteral("org.zirah.WeeklyReport"), path = QStringLiteral("/org/zirah/WeeklyReport");
    QDBusConnection bus = QDBusConnection::sessionBus();
    const bool alone = qEnvironmentVariableIsSet("ZIRAH_SNAPSHOT") || !bus.isConnected();
    if (!alone && bus.interface() && bus.interface()->isServiceRegistered(service)) {
        QDBusMessage m = QDBusMessage::createMethodCall(service, path, QStringLiteral("org.zirah.WeeklyReport1"), QStringLiteral("Show"));
        m << args << qEnvironmentVariable("XDG_ACTIVATION_TOKEN");
        if (bus.call(m, QDBus::Block, 3000).type() == QDBusMessage::ReplyMessage) return 0;
    }

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.addImageProvider(QStringLiteral("themeicon"), new zirah::ThemeIconProvider);
    ReportApp *report = ReportApp::create(&engine, nullptr);
    report->start(args);
    if (!alone) {
        bus.registerObject(path, report, QDBusConnection::ExportScriptableSlots);
        bus.registerService(service);
    }
    engine.loadFromModule("Zirah.Report", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}
