// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-once: "Open it just this once" (CONTRACT.md). Any program, document,
// archive or link in a locker of its own that sees only it, without the
// internet, and is thrown away when it closes. People never meet this command:
// Files, the Installer, the shell, Mail (through zirah-open) and Security
// Center call it.
#include "keeper.h"
#include "made.h"
#include "once.h"
#include "opener.h"
#include "store.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QProcess>
#include <QRandomGenerator>
#include <QUrl>

#include <cstdio>

using namespace zirah::once;

namespace
{
QString tr(const char *s) { return QCoreApplication::translate("zirah::Once", s); }

bool g_say = false;   // started apart from the app that asked (the Installer goes away): say it on screen

int refuse(const QString &why)
{
    std::fprintf(stderr, "%s\n", qPrintable(why));
    if (g_say) {
        QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                                           QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
        call << tr("Just this once") << uint(0) << QStringLiteral("org.zirah.Once") << tr("It couldn’t be opened just this once") << why << QStringList()
             << QVariantMap{{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.Once")}} << 8000;
        QDBusConnection::sessionBus().call(call, QDBus::Block, 2000);
    }
    return 1;
}

// A link as it may travel: http(s), no sign-in part, no spaces or control characters
QString goodLink(const QString &text)
{
    if (text.size() > 8000) return {};
    for (const QChar c : text)
        if (c.unicode() <= 0x20 || c.unicode() == 0x7f) return {};
    const QUrl u(text, QUrl::StrictMode);
    if (!u.isValid() || u.host().isEmpty() || (u.scheme() != QLatin1String("http") && u.scheme() != QLatin1String("https"))) return {};
    return u.toString(QUrl::FullyEncoded);
}

int open(const QString &what, const QString &from)
{
    if (qEnvironmentVariableIsSet("ZIRAH_ONCE")) return refuse(tr("This is in a once-locker already."));
    const Kind kind = kindOf(what);
    const QFileInfo info(what);
    QString url;
    if (kind == Kind::Link && (url = goodLink(what)).isEmpty()) return refuse(tr("That isn’t a link Zirah can open."));
    if (kind == Kind::None) return refuse(info.exists() ? tr("Zirah can’t open this kind of file just this once.") : tr("“%1” isn’t there any more.").arg(info.fileName()));
    if (!makeFolders()) return refuse(tr("Its locker couldn’t be made. Is there enough free space?"));

    QString id;
    do id = QStringLiteral("%1").arg(QRandomGenerator::system()->generate(), 8, 16, QLatin1Char('0'));
    while (QFileInfo::exists(statePath(id)) || QFileInfo::exists(scratch(id)));
    QString site = QUrl(url).host();
    if (site.startsWith(QLatin1String("www."))) site.remove(0, 4);
    const QString name = kind == Kind::Link ? site : info.fileName();
    QJsonObject s{{"id", id}, {"kind", kindName(kind)}, {"name", name}, {"title", name}, {"app", ""}, {"icon", ""}, {"from", from}, {"state", "starting"},
                  {"step", tr("Making a locker for it…")}, {"progress", -1}, {"started", double(QDateTime::currentSecsSinceEpoch())}, {"online", false}, {"asks", false},
                  {"tried", QJsonArray()}, {"written", QJsonObject{{"files", 0}, {"bytes", 0}}}, {"programs", QJsonArray()}};
    if (kind == Kind::Link) s.insert(QStringLiteral("url"), url);
    else s.insert(QStringLiteral("file"), info.absoluteFilePath());
    if (!writeState(s)) return refuse(tr("Its locker couldn’t be made. Is there enough free space?"));

    // Its keeper, in the service everything of it runs in
    QProcess p;
    p.start(QStringLiteral("systemd-run"), {QStringLiteral("--user"), QStringLiteral("--quiet"), QStringLiteral("--collect"), QStringLiteral("--slice=app.slice"),
                                            QStringLiteral("--unit=") + unitName(id), QStringLiteral("--description=Just this once: ") + name.left(100).replace(u'%', u'_'),
                                            QStringLiteral("--property=KillMode=mixed"), QStringLiteral("--property=TimeoutStopSec=25"), QStringLiteral("--property=Delegate=yes"),
                                            QStringLiteral("--"), QStringLiteral("/usr/bin/zirah-once"), QStringLiteral("run"), id});
    if (!p.waitForFinished(15000) || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        QFile::remove(statePath(id));
        return refuse(tr("It couldn’t be opened."));
    }
    // "Opening…", until its own window is there
    zirah::launchDetached({QStringLiteral("/usr/bin/zirah-once-window"), QStringLiteral("opening"), id}, QStringLiteral("org.zirah.Once"));
    std::printf("%s\n", qPrintable(id));
    return 0;
}

bool askKeeper(const QString &id, const char *what)
{
    QLocalSocket s;
    s.connectToServer(socketPath(id));
    if (!s.waitForConnected(1500)) return false;
    s.write(QByteArray(what) + '\n');
    s.flush();
    return s.waitForReadyRead(3000) && s.readLine().trimmed() == "ok";
}

QStringList ids()
{
    QStringList all;
    const QDir run(runFolder());
    for (const QString &f : run.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Time | QDir::Reversed))
        if (validId(f.chopped(5))) all << f.chopped(5);
    return all;
}

void forget(const QString &id)
{
    // (The wall and the container are gone with their service; only a container needs telling)
    QProcess::execute(QStringLiteral("podman"), {QStringLiteral("rm"), QStringLiteral("--force"), QStringLiteral("--time"), QStringLiteral("1"), QStringLiteral("--ignore"), QStringLiteral("zirah-once-") + id});
    const QString all = scratch(id);
    if (QFileInfo::exists(all)) {
        QProcess::execute(QStringLiteral("chmod"), {QStringLiteral("-R"), QStringLiteral("u+rwX"), QStringLiteral("--"), all});
        QDir(all).removeRecursively();
        if (QFileInfo::exists(all)) QProcess::execute(QStringLiteral("podman"), {QStringLiteral("unshare"), QStringLiteral("rm"), QStringLiteral("-rf"), QStringLiteral("--"), all});
    }
    QFile::remove(socketPath(id));
    QFile::remove(statePath(id));
    QFile::remove(lockPath(id));
}

// At sign-in: what a crash or a power cut left. Anything somebody still holds stays.
int tidy()
{
    if (!makeFolders()) return 1;
    QStringList all = ids();
    for (const QString &d : QDir(dataFolder()).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (validId(d) && !all.contains(d)) all << d;
    for (const QString &id : std::as_const(all)) {
        // (Just made: its keeper, or its card, is on its way)
        const QFileInfo state(statePath(id));
        if (state.exists() && state.lastModified().secsTo(QDateTime::currentDateTime()) < 60) continue;
        const Hold hold(id);
        if (hold.held()) forget(id);
    }
    return changeDiary([](QJsonArray &) {}) ? 0 : 1;   // (older than 30 days goes)
}

int usage()
{
    std::fputs("usage: zirah-once open FILE|URL | ask FILE|URL | check FILE|URL | list | online ID | throw ID|all\n"
               "                   | keep ID NAME | done ID | tidy      (src/once/CONTRACT.md)\n", stderr);
    return 2;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("zirah-once"));
    ::umask(077);
    QStringList args = app.arguments().mid(1);
    if (args.isEmpty()) return usage();
    const QString cmd = args.takeFirst();
    QString from;
    if (const qsizetype i = args.indexOf(QStringLiteral("--from")); i >= 0 && i + 1 < args.size()) {
        from = args.at(i + 1).left(40);
        args.remove(i, 2);
    }
    g_say = args.removeAll(QStringLiteral("--say")) > 0;
    const QString what = args.value(0);

    if (cmd == QLatin1String("open") && args.size() == 1) return open(what, from);
    if (cmd == QLatin1String("ask") && args.size() == 1) {
        if (kindOf(what) == Kind::None) return refuse(tr("“%1” isn’t there any more.").arg(QFileInfo(what).fileName()));
        return zirah::launchDetached({QStringLiteral("/usr/bin/zirah-once-window"), QStringLiteral("ask"), kindOf(what) == Kind::Link ? what : QFileInfo(what).absoluteFilePath()},
                                      QStringLiteral("org.zirah.Once")) ? 0 : 1;
    }
    if (cmd == QLatin1String("check") && args.size() == 1) {
        const Kind k = kindOf(what);
        std::fputs(QJsonDocument(QJsonObject{{"can", k != Kind::None}, {"kind", kindName(k)}, {"ask", k == Kind::Link ? QString() : whyAsk(what)}}).toJson(QJsonDocument::Compact).append('\n').constData(), stdout);
        return 0;
    }
    if (cmd == QLatin1String("list")) {
        QJsonArray all;
        for (const QString &id : ids()) all << readState(id);
        std::fputs(QJsonDocument(all).toJson().constData(), stdout);
        return 0;
    }
    if (cmd == QLatin1String("throw") && what == QLatin1String("all")) {
        bool ok = true;
        for (const QString &id : ids())
            if (readState(id).value(QLatin1String("state")).toString() != QLatin1String("gone")) ok = askKeeper(id, "throw") && ok;
        return ok ? 0 : 1;
    }
    if (cmd == QLatin1String("tidy")) return tidy();
    if (!validId(what)) return usage();
    if (cmd == QLatin1String("run")) {
        // (the click's token belongs to the windows, not to what runs in the locker)
        qunsetenv("XDG_ACTIVATION_TOKEN");
        Keeper keeper(what);
        QTimer::singleShot(0, &keeper, &Keeper::begin);
        return app.exec();
    }
    if (cmd == QLatin1String("online")) return askKeeper(what, "online") ? 0 : refuse(tr("It isn’t open any more."));
    if (cmd == QLatin1String("throw")) return askKeeper(what, "close") ? 0 : refuse(tr("It isn’t open any more."));
    if (cmd == QLatin1String("keep") && args.size() == 2) {
        const QJsonObject s = readState(what);
        const QString name = args.at(1);
        bool made = false;
        for (const QJsonValue &m : s.value(QLatin1String("made")).toArray()) made = made || m.toObject().value(QLatin1String("name")).toString() == name;
        if (!made || name.contains(u'/') || name.startsWith(u'.')) return refuse(tr("That file isn’t there any more."));
        QString why;
        const QString kept = keepInDownloads(madeFolder(what) + u'/' + name, s.value(QLatin1String("file")).toString(), &why);
        if (kept.isEmpty()) return refuse(why);
        noteKept(what, QFileInfo(kept).fileName());
        std::fputs(QJsonDocument(QJsonObject{{"kept", kept}}).toJson(QJsonDocument::Compact).append('\n').constData(), stdout);
        return 0;
    }
    if (cmd == QLatin1String("done")) {
        const QString state = readState(what).value(QLatin1String("state")).toString();
        if (state != QLatin1String("gone") && state != QLatin1String("failed")) return refuse(tr("It’s still open."));
        forget(what);
        return 0;
    }
    return usage();
}
