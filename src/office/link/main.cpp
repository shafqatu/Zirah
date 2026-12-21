// zirah-office-link: "Open this website?" for a link someone clicked in the
// editor (/usr/libexec/zirah-office-link, run by LibreOffice's open-url,
// which the office add-on replaces). It runs inside the editor's walls (no
// network, no session bus) under its AppArmor profile, asks in Zirah's look,
// and only on a yes hands the address to zirah-open (src/open), which
// checks it again and starts the person's browser or Mail outside the walls.
//
// The add-on's "Older versions" button comes through here too: nothing to ask,
// Files shows them.
//
//   zirah-office-link URL
//   zirah-office-link --versions PATH
#include "askopener.h"
#include "zirahapp.h"
#include "fullframes.h"

#include <QFile>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QUrl>

#include <cstdio>
#include <cstring>

class LinkAsk : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString url MEMBER url CONSTANT)
    Q_PROPERTY(QString host MEMBER host CONSTANT)
    Q_PROPERTY(bool mail MEMBER mail CONSTANT)
  public:
    QString url, host;
    bool mail = false;
    Q_INVOKABLE QString open() { return zirah::askOpener({QStringLiteral("url"), url}); }
};

int main(int argc, char *argv[])
{
    if (argc == 3 && std::strcmp(argv[1], "--versions") == 0) {
        QCoreApplication app(argc, argv);
        const QString why = zirah::askOlderVersions(QFile::decodeName(argv[2]));
        if (!why.isEmpty()) std::fprintf(stderr, "zirah-office-link: %s\n", qPrintable(why));
        return why.isEmpty() ? 0 : 1;
    }
    if (argc != 2) {
        std::fprintf(stderr, "usage: zirah-office-link URL | --versions PATH\n");
        return 2;
    }
    const QUrl u = QUrl::fromUserInput(QString::fromUtf8(argv[1]));
    const QString scheme = u.scheme().toLower();
    // Only web and email links leave the editor; anything else (file:, macros,
    // other programs' schemes) is never handed on
    if (!u.isValid() || !(scheme == QLatin1String("http") || scheme == QLatin1String("https") || scheme == QLatin1String("mailto"))) {
        std::fprintf(stderr, "zirah-office-link: only web and email links are opened from documents\n");
        return 3;
    }
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-office-link");
    app.setOrganizationName("Zirah");
    app.setDesktopFileName("org.zirah.Office");
    LinkAsk ask;
    ask.url = u.toString(QUrl::FullyEncoded);
    ask.host = scheme == QLatin1String("mailto") ? u.path() : u.host();
    ask.mail = scheme == QLatin1String("mailto");
    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.rootContext()->setContextProperty(QStringLiteral("Ask"), &ask);
    engine.loadFromModule("Zirah.OfficeLink", "Link");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}

#include "main.moc"
