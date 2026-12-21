// zirah-passwords: Zirah Passwords, the password manager. Website logins,
// verification codes and secure notes, kept in the login keyring on this
// computer (src/keyring). Nothing leaves it except an export file locked with a
// passphrase the person chooses, for moving to a new install.
//
//   zirah-passwords                       the window (one per session)
//   zirah-passwords --view codes          open at a group: all, codes, notes, wifi, security, deleted
//   zirah-passwords --view export         or a sheet: new, edit, export, import; or locked
//   zirah-passwords --view all --select Gitforge --reveal     (for the design's states and snapshots)
//   zirah-passwords "Passwords 30 Nov 2026.zirahpasswords"  the Import sheet with that file
#include "appactivation.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "passwordsapp.h"

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QUrl>

#include <sys/resource.h>

// org.zirah.Passwords on the session bus: Show("export") from another start,
// Import(path) when an export file is opened from Files.
class PasswordsBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Passwords")
  public slots:
    void Show(const QString &view) { PasswordsApp::instance()->requestShow(view); }
    void Import(const QString &path) { PasswordsApp::instance()->requestShow(QStringLiteral("import:") + path); }
};

int main(int argc, char *argv[])
{
    // No core dumps of a process that shows passwords. (Not PR_SET_DUMPABLE:
    // the keyring tells programs apart by /proc/PID/exe, which it can't read
    // for a non-dumpable process. systemd-coredump honours the limit too.)
    const rlimit noCore{0, 0};
    ::setrlimit(RLIMIT_CORE, &noCore);
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-passwords");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Passwords"));
    // The app id Wayfire sees: the frame plugin gives org.zirah.* windows
    // the theme's outline, shadow and resize margin.
    app.setDesktopFileName("org.zirah.Passwords");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");

    QCommandLineParser parser;
    parser.setApplicationDescription("Your passwords, verification codes and secure notes, kept on this computer");
    parser.addHelpOption();
    const QCommandLineOption view("view", "Open at a group (all, codes, notes, wifi, security, deleted), a sheet (new, edit, export, import) or locked",
                                  "view");
    const QCommandLineOption select("select", "Select the item with this title", "title");
    const QCommandLineOption reveal("reveal", "Show the selected password (asks for the login password like the Show button)");
    const QCommandLineOption fill("fill", "Fill a sheet's fields with the design's made-up examples (for pictures of it)");
    const QCommandLineOption noUnlock("no-unlock", "Don't ask for the login password on start");
    parser.addOptions({view, select, reveal, fill, noUnlock});
    parser.addPositionalArgument("file", "A .zirahpasswords export to import", "[file]");
    parser.process(app);
    QString startView = parser.value(view).toLower();
    // An export opened from Files: the Import sheet, with that file
    QString importFile;
    if (!parser.positionalArguments().isEmpty()) {
        const QString arg = parser.positionalArguments().constFirst();
        importFile = QFileInfo(arg.startsWith("file:") ? QUrl(arg).toLocalFile() : arg).absoluteFilePath();
        startView = QStringLiteral("import");
    }

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.interface()->isServiceRegistered("org.zirah.Passwords")) {
        // The token from the person's click brings the open window forward
        zirah::activateRunning("org.zirah.Passwords", "/org/zirah/Passwords");
        QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.Passwords", "/org/zirah/Passwords", "org.zirah.Passwords",
                                                        importFile.isEmpty() ? "Show" : "Import");
        m.setArguments({importFile.isEmpty() ? startView : importFile});
        bus.call(m, QDBus::Block, 3000);
        return 0;
    }

    PasswordsApp::setStart({{"view", startView},
                            {"importFile", importFile},
                            {"select", parser.value(select)},
                            {"reveal", parser.isSet(reveal)},
                            {"fill", parser.isSet(fill)},
                            {"noUnlock", parser.isSet(noUnlock)}});
    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.loadFromModule("Zirah.Passwords", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();

    PasswordsBus object;
    if (bus.isConnected()) {
        new zirah::AppActivation(&object);   // org.freedesktop.Application: a second start's token
        bus.registerObject("/org/zirah/Passwords", &object, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAdaptors);
        bus.registerService("org.zirah.Passwords");
    }
    return app.exec();
}

#include "main.moc"
