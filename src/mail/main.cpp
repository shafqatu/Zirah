// zirah-mail: Gmail, Outlook and any IMAP/SMTP account, with S/MIME
// signing and encryption, in the desktop's own look.
//
//   zirah-mail [mailto:…]            a second start hands mailto: links to the open window
//   zirah-mail --demo FOLDER         read .eml files from a folder instead of a server
//               [--open TEXT] [--compose new|reply|replyAll|forward] [--add-account [google|microsoft|other]] [--settings]
//   zirah-mail --check-keyring       keep, read back and remove a throwaway secret where
//                                     Mail keeps passwords, and say how it went (no window)
//
// Mail isn't on D-Bus at all (its AppArmor profile, zirah.mail, refuses
// both buses: on Zirah's kernel AppArmor can't limit what an app says
// there, and the session bus can start programs). One Mail per session goes
// over its own socket (src/common/instancesocket.h), its passwords over the
// keyring's control socket (secrets.h).
#include "activation.h"
#include "zirahapp.h"
#include "fullframes.h"
#include "instancesocket.h"
#include "mailapp.h"
#include "partimages.h"
#include "seal.h"
#include "secrets.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>

#include <cstdio>
#include <cstring>

namespace
{
int checkKeyring(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName("zirah-mail");
    mail::SecretStore &store = mail::SecretStore::instance();
    const QString account = QStringLiteral("check-keyring");
    const QByteArray secret = "zirah-mail-check-" + QByteArray::number(QCoreApplication::applicationPid());
    const bool wrote = store.write(account, QStringLiteral("password"), secret);
    const bool read = wrote && store.read(account, QStringLiteral("password")) == secret;
    store.removeAccount(account);
    const bool removed = store.read(account, QStringLiteral("password")).isEmpty();
    std::printf("%s: kept %s, read back %s, removed %s\n", qPrintable(store.kind()), wrote ? "yes" : "no", read ? "yes" : "no",
                removed ? "yes" : "no");
    return wrote && read && removed ? 0 : 1;
}
}

int main(int argc, char *argv[])
{
    // Behind zirah-seal's walls first (src/common/seal.h): no session bus,
    // systemd or other programs' sockets in here; the keyring's own socket is
    zirah::seal("mail", argc, argv);
    if (argc == 2 && std::strcmp(argv[1], "--check-keyring") == 0) return checkKeyring(argc, argv);
    zirah::prepareRendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("zirah-mail");
    app.setOrganizationName("Zirah");
    app.setApplicationDisplayName(QObject::tr("Mail"));
    app.setDesktopFileName("org.zirah.Mail");
    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");
    // Links and files it opens through zirah-open come forward (src/common/activation.h)
    zirah::useActivationTokens();

    const QStringList args = app.arguments().mid(1);
    const bool demo = args.contains("--demo");

    // One Mail at a time: a second start passes its mailto: link to the first.
    // (The demo runs beside a real Mail.)
    zirah::InstanceSocket instance(QStringLiteral("zirah-mail"));
    if (!demo && instance.handOverOrListen(args, [](const QStringList &more) { MailApp::instance()->handleArguments(more); }))
        return 0;

    MailApp *mail = MailApp::instance();
    mail->setOptions(args);

    QQmlApplicationEngine engine;
    zirah::registerAppTypes(engine);
    engine.addImageProvider("mailpart", PartImages::instance());
    mail->start();
    engine.loadFromModule("Zirah.Mail", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    zirah::snapshotIfAsked();
    return app.exec();
}
