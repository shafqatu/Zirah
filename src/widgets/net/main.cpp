// zirah-widget-net (src/widgets/CONTRACT.md, "The courier"): the network of
// one widget that uses a key, or of Control Panel's live pictures of one.
// Started by the widget host only, with the socket to the widget as
// descriptor 3; walls itself in (wall.h, Kind::Courier) before it reads a
// request.
//
//   zirah-widget-net --online host,host [--keys host,host] [--rate N]
//   zirah-widget-net --check-wall
#include "courier.h"
#include "rules.h"
#include "wall.h"

#include <QCoreApplication>
#include <QSslConfiguration>
#include <QSslSocket>

#include <cstdio>
#include <cstdlib>
#include <sys/stat.h>

using namespace zirah::widgetnet;

namespace
{
// Not a word to the journal: Qt's and the TLS library's warnings can hold an
// address, and an address can hold a key
void silent(QtMsgType, const QMessageLogContext &, const QString &) {}
}

int main(int argc, char *argv[])
{
    wall::early("zirah-widget-net");
    QStringList online, keyHosts;
    int rate = 30;
    bool check = false;
    for (int i = 1; i < argc; ++i) {
        const QByteArray k = argv[i];
        if (k == "--check-wall") { check = true; continue; }
        if (i + 1 >= argc) return 2;
        const QString v = QString::fromUtf8(argv[++i]);
        if (k == "--online" || k == "--keys") {
            for (const QString &h : v.toLower().split(u',', Qt::SkipEmptyParts)) {
                if (!isHostName(h)) return 2;
                QStringList &list = k == "--online" ? online : keyHosts;
                if (!list.contains(h) && list.size() < 16) list << h;
            }
        } else if (k == "--rate") {
            bool ok = false;
            rate = v.toInt(&ok);
            if (!ok || rate < 1 || rate > 120) return 2;
        } else {
            fputs("usage: zirah-widget-net --online host,host [--keys host,host] [--rate N]\n       zirah-widget-net --check-wall\n", stderr);
            return 2;
        }
    }
    if (check) return wall::checkCourier();
    struct stat st{};
    if (online.isEmpty() || fstat(3, &st) != 0 || !S_ISSOCK(st.st_mode)) {
        fputs("zirah-widget-net: started by the widget host only (descriptor 3 is the widget's socket)\n", stderr);
        return 2;
    }
    for (const QString &h : keyHosts)
        if (!online.contains(h) || !isKeyHost(h)) return 2;

    qInstallMessageHandler(silent);
    // Landlock now, while there is one thread
    if (!wall::landlock(wall::Kind::Courier, true, wall::Places{})) return 4;
    // Nothing from elsewhere: no other plugins, no proxy, no other certificates or name lookups
    for (const char *var : {"QT_PLUGIN_PATH", "QT_DEBUG_PLUGINS", "LD_PRELOAD", "LD_LIBRARY_PATH", "http_proxy", "https_proxy", "HTTP_PROXY",
                            "HTTPS_PROXY", "all_proxy", "ALL_PROXY", "no_proxy", "NO_PROXY", "SSLKEYLOGFILE", "QT_LOGGING_RULES",
                            "SSL_CERT_FILE", "SSL_CERT_DIR", "OPENSSL_CONF", "OPENSSL_MODULES", "OPENSSL_ENGINES", "HOSTALIASES",
                            "RES_OPTIONS", "LOCALDOMAIN", "QT_SSL_USE_TEMPORARY_KEYCHAIN"})
        unsetenv(var);
    setenv("DBUS_SESSION_BUS_ADDRESS", "disabled:", 1);
    setenv("DBUS_SYSTEM_BUS_ADDRESS", "disabled:", 1);

    int qtArgc = 1;
    char *qtArgv[] = {argv[0], nullptr};
    QCoreApplication app(qtArgc, qtArgv);
    QCoreApplication::setApplicationName(QStringLiteral("zirah-widget-net"));

    // Everything that loads code, then the seal: the TLS backend and the
    // certificates' settings, the name lookup's modules
    if (!QSslSocket::supportsSsl()) {
        fputs("zirah-widget-net: no TLS\n", stderr);
        return 4;
    }
    (void)QSslConfiguration::defaultConfiguration();
    wall::warmNames(online.first().toUtf8());
    if (!wall::seal(wall::Kind::Courier, true)) return 4;

    Courier courier(online, keyHosts, 3, rate, 120);
    courier.start();
    return app.exec();
}
