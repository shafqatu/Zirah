// zirah-phone-engine: the half of the phone link that reads what phones
// send (README.md). Started only by the bridge (zirah-phone --service),
// behind zirah-seal's walls (spec "phone": the network, its own folder in
// the runtime folder, the keyring's socket; no session or system bus, no
// other programs' sockets). It talks to the bridge on one socket and to
// phones over the network; it writes only the phone link's folders and
// Downloads › Nearby (its AppArmor profile, zirah.phone-engine).
#include "engine.h"
#include "frames.h"
#include "seal.h"
#include "secrets.h"

#include <QCoreApplication>
#include <QDir>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QThread>

#include <sys/socket.h>
#include <unistd.h>

#include <csignal>

namespace
{
// The other end is the process that started us (the bridge), nothing else
bool fromParent(QLocalSocket *s)
{
    ucred cred{};
    socklen_t len = sizeof cred;
    if (::getsockopt(int(s->socketDescriptor()), SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0) return false;
    return cred.pid == ::getppid() && cred.uid == ::getuid();
}

QByteArray messageKey()
{
#ifdef ZIRAH_PHONE_TESTING
    if (const QByteArray hex = qgetenv("ZIRAH_PHONE_TEST_KEY"); hex.size() == 64) return QByteArray::fromHex(hex);
#endif
    if (!mail::keyringAvailable()) return {};
    auto store = mail::makeKeyringSecretStore();
    if (!store) return {};
    QByteArray key = store->read(QStringLiteral("messages"), QStringLiteral("message-key"));
    if (key.size() == 32) return key;
    phone::Vault::wipe(key);
    // The first time: a new key, kept only in the keyring
    key = phone::Vault::newKey();
    QByteArray copy = key;
    if (!store->write(QStringLiteral("messages"), QStringLiteral("message-key"), copy)) { phone::Vault::wipe(key); return {}; }
    return key;
}
}

int main(int argc, char *argv[])
{
    zirah::seal("phone", argc, argv);
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-phone-engine"));
    std::signal(SIGPIPE, SIG_IGN);

    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR", QStringLiteral("/run/user/%1").arg(::getuid()));
    phone::Engine::Paths paths;
    paths.settings = QDir::homePath() + QStringLiteral("/.config/zirah/phone.json");
    paths.data = QDir::homePath() + QStringLiteral("/.local/share/zirah/phone");
    paths.run = qEnvironmentVariable("ZIRAH_PHONE_RUN", runtime + QStringLiteral("/zirah-phone"));
    paths.shares = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) + QStringLiteral("/Nearby");

    phone::Engine engine(paths);
    if (!engine.start()) return 1;

    auto *socket = new QLocalSocket;
    socket->connectToServer(paths.run + QStringLiteral("/bridge.sock"));
    if (!socket->waitForConnected(5000) || !fromParent(socket)) {
        qWarning("zirah-phone-engine: the bridge isn't there (start zirah-phone --service)");
        return 1;
    }
    auto *bridge = new phone::FrameLink(socket, &app);
    QObject::connect(bridge, &phone::FrameLink::closed, &app, &QCoreApplication::quit);
    QObject::connect(&engine, &phone::Engine::changed, bridge, [bridge] { bridge->send({{"t", "sig"}, {"s", "Changed"}}); });
    QObject::connect(&engine, &phone::Engine::cardsChanged, bridge, [bridge] { bridge->send({{"t", "sig"}, {"s", "Cards"}}); });
    engine.attach(bridge);

    // The message key: the keyring may ask for the login password first, so
    // it's fetched beside the engine, which works meanwhile (in memory)
    QThread *keyThread = QThread::create([&engine] {
        QByteArray key = messageKey();
        QMetaObject::invokeMethod(&engine, [&engine, key]() mutable { engine.setKey(key); }, Qt::QueuedConnection);
    });
    QObject::connect(keyThread, &QThread::finished, keyThread, &QObject::deleteLater);
    keyThread->start();

    // (A key thread still waiting on the keyring ends with the process)
    return app.exec();
}
