// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-doctor: Zirah Doctor, the check-up that fixes what it can (../CONTRACT.md).
//   zirah-doctor                     the window, on the check-up
//   zirah-doctor --page PAGE         on a page: checkup monthly speed startup space copies temps
//                                    safety repair health net log computer; a repair shop's (Lend it
//                                    safely): hardware drivers firmware
//   zirah-doctor --check-up          the window, and a check-up starts
//   zirah-doctor --check             This computer, and its check starts ("Will Zirah work on this
//                                    computer?": the install stick's first screen, Try Zirah's card)
//   zirah-doctor --resume            …and the check goes on where it was (after the stick's restart)
//   zirah-doctor --results           the last check-up's results
//   zirah-doctor --monthly           no window: the monthly check-up, when it's due (its timer)
//   zirah-doctor --record-start      no window: how long this start took (at sign-in, its service)
#include "activation.h"
#include "checkup.h"
#include "copies.h"
#include "doctorapp.h"
#include "fullframes.h"
#include "health.h"
#include "internet.h"
#include "logbook.h"
#include "monthly.h"
#include "repair.h"
#include "safety.h"
#include "space.h"
#include "speed.h"
#include "starts.h"
#include "startup.h"
#include "temps.h"
#include "themeicon.h"
#include "virus.h"
#include "zirahapp.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>

#include <cstdio>
#include <cstring>

// Every part names itself to the check-up (area.h); the window and the monthly run both need them all
static void makeParts()
{
    SpeedCheck::instance();
    StartupCheck::instance();
    SpaceCheck::instance();
    CopyFinder::instance();
    TempFiles::instance();
    HealthCheck::instance();
    RepairCheck::instance();
    SafetyCheck::instance();
    VirusScan::instance();
    NetCheck::instance();
    Checkup::instance()->watchParts();
}

// The monthly one, with no window: it only looks, and keeps what it found for
// the weekly report (pick P2). Nothing is changed, nothing is shown.
static int monthly(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-doctor"));
    app.setOrganizationName(QStringLiteral("Zirah"));
    QString why;
    if (!Monthly::dueNow(&why)) {
        std::printf("zirah-doctor: the monthly check-up waits (%s)\n", qPrintable(why));
        return 0;
    }
    makeParts();
    LogBook::instance();      // what the log held 30 days goes now, as when the window opens
    Checkup *c = Checkup::instance();
    QObject::connect(c, &Checkup::finished, &app, [c] {
        std::printf("zirah-doctor: the monthly check-up found %d things worth a look\n", c->worthCount());
        QCoreApplication::quit();
    });
    c->startMonthly();
    return app.exec();
}

int main(int argc, char *argv[])
{
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--monthly") == 0) return monthly(argc, argv);
        if (std::strcmp(argv[i], "--record-start") == 0) {
            QCoreApplication app(argc, argv);
            return doctor::starts::record() ? 0 : 1;
        }
    }

    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-doctor"));
    app.setOrganizationName(QStringLiteral("Zirah"));
    app.setApplicationDisplayName(QObject::tr("Zirah Doctor"));
    app.setDesktopFileName(QStringLiteral("org.zirah.Doctor"));
    QIcon::setFallbackThemeName(QStringLiteral("Adwaita"));
    QIcon::setThemeName(QStringLiteral("Papirus"));
    zirah::useActivationTokens();

    const QStringList args = app.arguments().mid(1);
    static const QStringList pages{QStringLiteral("checkup"), QStringLiteral("monthly"), QStringLiteral("speed"), QStringLiteral("startup"),
                                   QStringLiteral("space"), QStringLiteral("copies"), QStringLiteral("temps"), QStringLiteral("safety"),
                                   QStringLiteral("repair"), QStringLiteral("health"), QStringLiteral("net"), QStringLiteral("log"),
                                   QStringLiteral("hardware"), QStringLiteral("drivers"), QStringLiteral("firmware"), QStringLiteral("computer")};
    for (qsizetype i = 0; i < args.size(); ++i) {
        const QString &a = args.at(i);
        if (a == QLatin1String("--page") && i + 1 < args.size() && pages.contains(args.at(i + 1))) { ++i; continue; }
        if (a == QLatin1String("--check-up") || a == QLatin1String("--results") || a == QLatin1String("--check") || a == QLatin1String("--resume")) continue;
        std::fprintf(stderr, "usage: zirah-doctor [--page PAGE | --check-up | --results | --check | --resume | --monthly | --record-start]\n");
        return 2;
    }

    // One window: a later start hands it what it wants
    const QString service = QStringLiteral("org.zirah.Doctor"), path = QStringLiteral("/org/zirah/Doctor");
    QDBusConnection bus = QDBusConnection::sessionBus();
    const bool alone = qEnvironmentVariableIsSet("ZIRAH_SNAPSHOT") || !bus.isConnected();
    if (!alone && bus.interface() && bus.interface()->isServiceRegistered(service)) {
        QDBusMessage m = QDBusMessage::createMethodCall(service, path, QStringLiteral("org.zirah.Doctor1"), QStringLiteral("Show"));
        m << args << qEnvironmentVariable("XDG_ACTIVATION_TOKEN");
        if (bus.call(m, QDBus::Block, 3000).type() == QDBusMessage::ReplyMessage) return 0;
    }

    makeParts();
    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.addImageProvider(QStringLiteral("themeicon"), new zirah::ThemeIconProvider);
    DoctorApp *doctor = DoctorApp::instance();
    doctor->start(args);
    if (!alone) {
        bus.registerObject(path, doctor, QDBusConnection::ExportScriptableSlots);
        bus.registerService(service);
    }
    engine.loadFromModule("Zirah.Doctor", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}
