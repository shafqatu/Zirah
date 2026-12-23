// zirah-contacts: Zirah Contacts. Everyone from every account in one list
// (Google, Microsoft 365, iCloud, Fastmail, Nextcloud, and people kept only
// on this computer): cards, pictures, vCard and CSV in and out, the same
// person twice. The people themselves live in zirah-pim (src/pim).
//
//   zirah-contacts                 the window (one per session)
//   zirah-contacts --card UID      … on a person's card
//   zirah-contacts --new           … with a new card to fill in
//   zirah-contacts FILE.vcf|.csv   … importing a file (also --import FILE)
//   zirah-contacts --demo WHAT     pictures: people, card, edit, import, duplicates, export
//
// Session bus: org.zirah.Contacts /org/zirah/Contacts, interface org.zirah.Contacts:
//   Show(s page), ShowCard(s uid), NewCard(), Import(s path)
#include "appactivation.h"
#include "contactsapp.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "pimclient.h"

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QTimer>
#include <QUrl>

#include <cstdio>

class ContactsBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Contacts")
  public:
    QObject *window = nullptr;
  public slots:
    void Show(const QString &page) { call("showPage", page); }
    void ShowCard(const QString &uid) { call("showCard", uid); }
    void NewCard() { call("newCard", QString()); }
    void Import(const QString &path) { call("importFile", path); }

  private:
    void call(const char *fn, const QString &arg)
    {
        if (!window) return;
        QMetaObject::invokeMethod(window, fn, Q_ARG(QVariant, arg));
        QMetaObject::invokeMethod(window, "bringForward");
    }
};

int main(int argc, char *argv[])
{
    const bool noDisplay = qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM");
    if (noDisplay) qputenv("QT_QPA_PLATFORM", "offscreen");
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-contacts");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Contacts"));
    app.setDesktopFileName("org.zirah.Contacts");
    QIcon::setFallbackThemeName("Adwaita");

    QCommandLineParser parser;
    parser.setApplicationDescription("Everyone from every account in one list");
    parser.addHelpOption();
    parser.addOptions({{"card", "Open this person's card", "uid"}, {"new", "Start a new card"},
                       {"import", "Import people from a .vcf or .csv file", "file"},
                       {"page", "Show this list (all, favourites, birthdays, encrypted, noemail)", "page"},
                       {"demo", "Pictures of a state", "what"}});
    parser.addPositionalArgument("file", "A .vcf or .csv file to import", "[file]");
    parser.process(app);
    QString importPath = parser.value("import");
    if (importPath.isEmpty() && !parser.positionalArguments().isEmpty()) importPath = parser.positionalArguments().first();
    if (importPath.startsWith("file:")) importPath = QUrl(importPath).toLocalFile();
    if (!importPath.isEmpty()) importPath = QFileInfo(importPath).absoluteFilePath();
    const QString card = parser.value("card");
    const QString page = parser.value("page");
    const bool fresh = parser.isSet("new");

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.interface()->isServiceRegistered("org.zirah.Contacts")) {
        zirah::activateRunning("org.zirah.Contacts", "/org/zirah/Contacts");
        QString method = "Show";
        QString arg = page;
        if (!importPath.isEmpty()) { method = "Import"; arg = importPath; }
        else if (!card.isEmpty()) { method = "ShowCard"; arg = card; }
        else if (fresh) method = "NewCard";
        QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.Contacts", "/org/zirah/Contacts", "org.zirah.Contacts", method);
        if (method != "NewCard") m.setArguments({arg});
        bus.call(m, QDBus::Block, 3000);
        return 0;
    }
    if (noDisplay) {
        std::fprintf(stderr, "zirah-contacts: no display; start it in a Zirah session\n");
        return 1;
    }

    ContactsApp::instance();
    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    registerPim(engine);
    engine.loadFromModule("Zirah.Contacts", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    QObject *win = engine.rootObjects().first();
    if (!page.isEmpty()) QMetaObject::invokeMethod(win, "showPage", Q_ARG(QVariant, page));
    if (!card.isEmpty()) QMetaObject::invokeMethod(win, "showCard", Q_ARG(QVariant, card));
    if (fresh) QMetaObject::invokeMethod(win, "newCard", Q_ARG(QVariant, QString()));
    if (!importPath.isEmpty()) QMetaObject::invokeMethod(win, "importFile", Q_ARG(QVariant, importPath));
    if (const QString demo = parser.value("demo"); !demo.isEmpty())
        QTimer::singleShot(400, win, [win, demo] { QMetaObject::invokeMethod(win, "demo", Q_ARG(QVariant, demo)); });
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();

    ContactsBus object;
    object.window = win;
    if (bus.isConnected()) {
        new zirah::AppActivation(&object);
        bus.registerObject("/org/zirah/Contacts", &object, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAdaptors);
        bus.registerService("org.zirah.Contacts");
    }
    return app.exec();
}

#include "main.moc"
