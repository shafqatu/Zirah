// zirah-jobs: Zirah Jobs. Your scheduled jobs in plain words: what runs
// when, how it went, its log; making and changing jobs; system jobs with the
// administrator's password. There is no cron: every job is a systemd timer.
//
//   zirah-jobs                     the window (one per session)
//   zirah-jobs --job KEY           … on a job's page (KEY: an id, or system:ID)
//   zirah-jobs --page PAGE         next, week, yours, system, failed, paused, new, import,
//                                   new-lockers (a "Back up lockers" job; --lockers A,B ticks those)
//   zirah-jobs --demo WHAT         with the sample, for pictures (see Main.qml's demo())
//
// Session bus: org.zirah.Jobs /org/zirah/Jobs, interface org.zirah.Jobs:
//   Show(s page), ShowJob(s key)
#include "appactivation.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "jobsapp.h"

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QRegularExpression>
#include <QTimer>
#include <QWindow>

#include <cstdio>

namespace
{
QString keyFrom(QString s)
{
    s = s.trimmed();
    if (s.startsWith(QLatin1String("system:"))) return QStringLiteral("s:") + s.mid(7);
    if (s.startsWith(QLatin1String("u:")) || s.startsWith(QLatin1String("s:")) || s.startsWith(QLatin1String("own:")) || s.startsWith(QLatin1String("hand:"))) return s;
    return s.isEmpty() ? s : QStringLiteral("u:") + s;
}
}

class JobsBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Jobs")
  public:
    QObject *window = nullptr;
  public slots:
    void Show(const QString &page) { if (window) QMetaObject::invokeMethod(window, "showPage", Q_ARG(QVariant, page)); raise(); }
    void ShowJob(const QString &key) { if (window) QMetaObject::invokeMethod(window, "openJob", Q_ARG(QVariant, keyFrom(key))); raise(); }

  private:
    void raise() { if (window) QMetaObject::invokeMethod(window, "bringForward"); }
};

int main(int argc, char *argv[])
{
    const bool noDisplay = qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM");
    if (noDisplay) qputenv("QT_QPA_PLATFORM", "offscreen");
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-jobs");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Zirah Jobs"));
    app.setDesktopFileName("org.zirah.Jobs");
    QIcon::setFallbackThemeName("Adwaita");

    QCommandLineParser parser;
    parser.setApplicationDescription("Your scheduled jobs, in plain words");
    parser.addHelpOption();
    parser.addOptions({{"job", "Open this job's page", "key"}, {"page", "Open this page", "page"},
                       {"lockers", "With --page new-lockers: the lockers to tick (a,b,…)", "names"},
                       {"demo", "With the sample: pictures of a state", "what"}});
    parser.process(app);
    const QString jobKey = keyFrom(parser.value("job"));
    QString page = parser.value("page");
    // The lockers go with the page, so a running Jobs gets them over D-Bus too
    static const QRegularExpression namesRe(QStringLiteral("^[A-Za-z0-9:][A-Za-z0-9_.:-]*(,[A-Za-z0-9:][A-Za-z0-9_.:-]*)*$"));
    if (page == QLatin1String("new-lockers") && namesRe.match(parser.value("lockers")).hasMatch())
        page += u'=' + parser.value("lockers");

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.interface()->isServiceRegistered("org.zirah.Jobs")) {
        zirah::activateRunning("org.zirah.Jobs", "/org/zirah/Jobs");
        QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.Jobs", "/org/zirah/Jobs", "org.zirah.Jobs", jobKey.isEmpty() ? "Show" : "ShowJob");
        m.setArguments({jobKey.isEmpty() ? page : jobKey});
        bus.call(m, QDBus::Block, 3000);
        return 0;
    }
    if (noDisplay) {
        std::fprintf(stderr, "zirah-jobs: no display; start it in a Zirah session\n");
        return 1;
    }

    JobsApp::instance();
    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.loadFromModule("Zirah.Jobs", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    QObject *win = engine.rootObjects().first();
    // Its times move while it's on screen
    JobsApp::instance()->watchWindow(qobject_cast<QWindow *>(win));
    if (!page.isEmpty()) QMetaObject::invokeMethod(win, "showPage", Q_ARG(QVariant, page));
    if (!jobKey.isEmpty()) QMetaObject::invokeMethod(win, "openJob", Q_ARG(QVariant, jobKey));
    if (const QString demo = parser.value("demo"); !demo.isEmpty() && JobsApp::instance()->sample())
        QTimer::singleShot(300, win, [win, demo] { QMetaObject::invokeMethod(win, "demo", Q_ARG(QVariant, demo)); });
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();

    JobsBus object;
    object.window = win;
    if (bus.isConnected()) {
        new zirah::AppActivation(&object);
        bus.registerObject("/org/zirah/Jobs", &object, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAdaptors);
        bus.registerService("org.zirah.Jobs");
    }
    return app.exec();
}

#include "main.moc"
