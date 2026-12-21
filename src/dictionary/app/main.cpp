// zirah-dictionary: Zirah Dictionary. English meanings, examples, similar
// words, opposites, word families and Webster's 1913, from dictionaries on
// this computer; other languages from FreeDict add-ons; Wiktionary (through
// zirah-dictionary-fetch, sealed) for words not found here, unless off.
//
//   zirah-dictionary [WORD]            the window (one per session), at WORD
//   zirah-dictionary --page PAGE       settings, search
//   zirah-dictionary --demo WHAT       a page or state, for pictures (Main.qml's demo())
//
// Session bus: org.zirah.Dictionary /org/zirah/Dictionary, interface
// org.zirah.Dictionary: Show(s page), LookUp(s word) (the shell's Look up card)
#include "appactivation.h"
#include "dictapp.h"
#include "zirahapp.h"
#include "fullframes.h"

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QTimer>

#include <cstdio>

class DictionaryBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Dictionary")
  public:
    QObject *window = nullptr;
  public slots:
    void Show(const QString &page)
    {
        if (!window) return;
        if (!page.isEmpty()) QMetaObject::invokeMethod(window, "showPage", Q_ARG(QVariant, page));
        QMetaObject::invokeMethod(window, "bringForward");
    }
    void LookUp(const QString &word)
    {
        if (!window) return;
        QMetaObject::invokeMethod(window, "lookUp", Q_ARG(QVariant, word.left(80)));
    }
};

int main(int argc, char *argv[])
{
    const bool noDisplay = qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM");
    if (noDisplay) qputenv("QT_QPA_PLATFORM", "offscreen");
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-dictionary");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Zirah Dictionary"));
    app.setDesktopFileName("org.zirah.Dictionary");
    QIcon::setFallbackThemeName("Adwaita");

    QCommandLineParser parser;
    parser.setApplicationDescription("Words: meanings, similar words, word families and Webster's 1913, on this computer");
    parser.addHelpOption();
    parser.addOptions({{"page", "Open this page: settings, search", "page"},
                       {"demo", "A page or state, for pictures", "what"}});
    parser.addPositionalArgument("word", "The word to show");
    parser.process(app);
    const QString page = parser.value("page");
    const QString word = parser.positionalArguments().join(u' ').left(80);

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.interface()->isServiceRegistered("org.zirah.Dictionary")) {
        zirah::activateRunning("org.zirah.Dictionary", "/org/zirah/Dictionary");
        QDBusMessage m = word.isEmpty()
            ? QDBusMessage::createMethodCall("org.zirah.Dictionary", "/org/zirah/Dictionary", "org.zirah.Dictionary", "Show")
            : QDBusMessage::createMethodCall("org.zirah.Dictionary", "/org/zirah/Dictionary", "org.zirah.Dictionary", "LookUp");
        m.setArguments({word.isEmpty() ? page : word});
        bus.call(m, QDBus::Block, 3000);
        return 0;
    }
    if (noDisplay) {
        std::fprintf(stderr, "zirah-dictionary: no display; start it in a Zirah session\n");
        return 1;
    }

    DictApp::instance();
    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.loadFromModule("Zirah.Dictionary", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    QObject *win = engine.rootObjects().first();
    if (!word.isEmpty()) QMetaObject::invokeMethod(win, "lookUp", Q_ARG(QVariant, word));
    if (!page.isEmpty()) QMetaObject::invokeMethod(win, "showPage", Q_ARG(QVariant, page));
    if (const QString demo = parser.value("demo"); !demo.isEmpty())
        QTimer::singleShot(300, win, [win, demo] { QMetaObject::invokeMethod(win, "demo", Q_ARG(QVariant, demo)); });
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();

    DictionaryBus object;
    object.window = win;
    if (bus.isConnected()) {
        new zirah::AppActivation(&object);
        bus.registerObject("/org/zirah/Dictionary", &object, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAdaptors);
        bus.registerService("org.zirah.Dictionary");
    }
    return app.exec();
}

#include "main.moc"
