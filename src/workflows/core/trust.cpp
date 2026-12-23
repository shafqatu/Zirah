#include "trust.h"

#include "catalog.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>
#include <QSaveFile>
#include <QRandomGenerator>
#include <QJsonArray>
#include <QSet>
#include <QUrl>
#include <algorithm>

namespace wf
{
namespace
{
QString allowedFile() { return stateDir() + QStringLiteral("/allowed.json"); }
QString webFile() { return stateDir() + QStringLiteral("/web.json"); }
QString hooksFile() { return stateDir() + QStringLiteral("/hooks.json"); }

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 4 * 1024 * 1024) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

bool writeJson(const QString &path, const QJsonObject &o)
{
    QDir().mkpath(stateDir());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(o).toJson()) < 0) return false;
    f.setPermissions(QFile::ReadOwner | QFile::WriteOwner);   // a secret may be in it
    return f.commit();
}

QJsonObject readAllowed()
{
    QFile f(allowedFile());
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

bool writeAllowed(const QJsonObject &o, QString *error)
{
    QDir().mkpath(stateDir());
    QSaveFile f(allowedFile());
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(o).toJson()) < 0 || !f.commit()) {
        if (error) *error = QStringLiteral("Zirah couldn’t note that it’s allowed: ") + f.errorString();
        return false;
    }
    return true;
}

QByteArray currentHash(const QString &id)
{
    QFile f(flowFile(id));
    if (!f.open(QIODevice::ReadOnly)) return {};
    return fileHash(f.readAll());
}

QString shortPath(const QString &p) { return wf::placeWords(p); }

QVariantMap reach(const QString &kind, const QString &text, const QString &tone) { return {{"kind", kind}, {"text", text}, {"tone", tone}}; }
} // namespace

QByteArray fileHash(const QByteArray &bytes) { return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex(); }

bool isAllowed(const Flow &flow)
{
    if (flow.loadedHash.isEmpty()) return isAllowed(flow.id);   // made in memory: its file as it is now
    return validId(flow.id) && readAllowed().value(flow.id).toString().toLatin1() == flow.loadedHash;
}

bool isAllowed(const QString &id)
{
    if (!validId(id)) return false;
    const QByteArray h = currentHash(id);
    return !h.isEmpty() && readAllowed().value(id).toString().toLatin1() == h;
}

bool allow(const QString &id, QString *error)
{
    const QByteArray h = currentHash(id);
    if (h.isEmpty()) { if (error) *error = QStringLiteral("There’s no such workflow."); return false; }
    // The web addresses it names, as it's allowed (before the hash: a run
    // can't start in between with yesterday's addresses)
    Flow f;
    QJsonObject web = readJson(webFile());
    const QStringList hosts = loadFlow(id, &f) ? webHostsOf(f) : QStringList();
    if (hosts.isEmpty() ? web.contains(id) : web.value(id).toVariant().toStringList() != hosts) {
        if (hosts.isEmpty()) web.remove(id); else web.insert(id, QJsonArray::fromStringList(hosts));
        if (!writeJson(webFile(), web)) { if (error) *error = QStringLiteral("Zirah couldn’t note its web addresses."); return false; }
    }
    QJsonObject o = readAllowed();
    o.insert(id, QString::fromLatin1(h));
    return writeAllowed(o, error);
}

void forget(const QString &id)
{
    QJsonObject o = readAllowed();
    if (o.contains(id)) { o.remove(id); writeAllowed(o, nullptr); }
    QJsonObject web = readJson(webFile());
    if (web.contains(id)) { web.remove(id); writeJson(webFile(), web); }
    forgetHook(id);
}

QStringList webHostsOf(const Flow &flow)
{
    QStringList out;
    for (const Node &n : flow.nodes) {
        if (n.action != QLatin1String("web.send")) continue;
        const QString url = n.set.value(QStringLiteral("url")).toString().trimmed();
        // Only an address written out: a detail in its host ({text}) is never one
        const int hostEnd = url.indexOf(u'/', 8);
        if (url.left(hostEnd < 0 ? url.size() : hostEnd).contains(u'{')) continue;
        const QUrl u(url);
        if (!u.isValid() || u.scheme() != QLatin1String("https") || u.host().isEmpty() || !u.userInfo().isEmpty()) continue;
        const QString h = u.host().toLower() + (u.port() > 0 && u.port() != 443 ? QStringLiteral(":%1").arg(u.port()) : QString());
        if (!out.contains(h)) out.append(h);
    }
    out.sort();
    return out;
}

QStringList allowedWebHosts(const QString &id)
{
    if (!validId(id) || !isAllowed(id)) return {};
    return readJson(webFile()).value(id).toVariant().toStringList();
}

QString hookSecret(const QString &id, bool make)
{
    if (!validId(id)) return {};
    QJsonObject o = readJson(hooksFile());
    QString s = o.value(id).toString();
    if (s.isEmpty() && make) {
        QByteArray raw(24, Qt::Uninitialized);
        QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(raw.data()), raw.size() / 4);
        s = QString::fromLatin1(raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
        o.insert(id, s);
        if (!writeJson(hooksFile(), o)) return {};
    }
    return s;
}

QString hookAddress(const QString &id) { return QStringLiteral("http://127.0.0.1:%1/run/%2").arg(kHookPort).arg(id); }

void forgetHook(const QString &id)
{
    QJsonObject o = readJson(hooksFile());
    if (o.contains(id)) { o.remove(id); writeJson(hooksFile(), o); }
}

bool saveAllowed(const Flow &flow, QString *error)
{
    if (!saveFlow(flow, error)) return false;
    return allow(flow.id, error);
}

bool hasCommands(const Flow &flow)
{
    for (const Node &n : flow.nodes)
        if (n.action == QLatin1String("advanced.command")) return true;
    return false;
}

QVariantList reachOf(const Flow &flow)
{
    const auto t = [](const char *x) { return QCoreApplication::translate("workflows", x); };
    QVariantList out;
    QStringList reads, writes, changes, boxes, sends, settings;
    bool command = false, hook = false, ai = false, clipIn = false, clipOut = false, nearby = false, mail = false, opens = false, downloads = false;
    QStringList commandTexts;
    for (const Starter &s : flow.starters) {
        const QString k = s.kind;
        if (k == QLatin1String("drop")) reads.append(t("the files you drop on it"));
        else if (k == QLatin1String("files")) reads.append(t("the files you pick in Files"));
        else if (k == QLatin1String("folder")) reads.append(t("files in %1").arg(shortPath(s.set.value("folder").toString())));
        else if (k == QLatin1String("usb")) reads.append(t("files on the drives you plug in"));
        else if (k == QLatin1String("phone")) reads.append(t("photos and videos on the iPhones you plug in"));
        else if (k == QLatin1String("arrive")) reads.append(t("files that arrive in Downloads or by Nearby Share"));
        else if (k == QLatin1String("terminal")) reads.append(t("what you pipe into it in the terminal"));
        else if (k == QLatin1String("hook")) hook = true;
    }
    const Node *st = flow.start();
    if (st) {
        const QString from = withDefaults(*st).value("from").toString();
        if (!from.isEmpty()) reads.append(t("files in %1").arg(shortPath(from)));
    }
    for (const Node &n : flow.nodes) {
        const QVariantMap s = withDefaults(n);
        const QString a = n.action;
        if (a == QLatin1String("files.copy") || a == QLatin1String("files.save")) writes.append(shortPath(s.value("folder").toString()));
        else if (a == QLatin1String("files.move")) changes.append(t("Moves files into %1").arg(shortPath(s.value("folder").toString())));
        else if (a == QLatin1String("files.rename")) changes.append(t("Renames the files where they are"));
        else if (a == QLatin1String("files.bin")) changes.append(t("Moves files to the Bin"));
        else if (a == QLatin1String("files.find")) reads.append(t("files in %1").arg(shortPath(s.value("folder").toString())));
        else if (a == QLatin1String("notes.add")) writes.append(t("a note in %1").arg(shortPath(s.value("folder").toString())));
        else if (a == QLatin1String("clip.get")) clipIn = true;
        else if (a == QLatin1String("clip.put")) clipOut = true;
        else if (a.startsWith(QLatin1String("ai."))) ai = true;
        else if (a == QLatin1String("nearby.send")) nearby = true;
        else if (a == QLatin1String("mail.draft")) mail = true;
        else if (a == QLatin1String("open.thing")) opens = true;
        else if (a == QLatin1String("downloads.get")) downloads = true;
        else if (a == QLatin1String("box.run")) boxes.append(s.value("box").toString());
        else if (a == QLatin1String("web.send")) {
            const QString host = QUrl(s.value("url").toString().trimmed()).host();
            sends.append(host.isEmpty() ? t("a web address") : host);
        } else if (a.startsWith(QLatin1String("computer."))) {
            settings.append(boxTitle(flow, n));
        } else if (a == QLatin1String("advanced.command")) { command = true; commandTexts.append(s.value("command").toString()); }
    }
    reads.removeDuplicates(); writes.removeDuplicates(); changes.removeDuplicates(); boxes.removeDuplicates(); sends.removeDuplicates(); settings.removeDuplicates();
    if (!reads.isEmpty()) out.append(reach(QStringLiteral("reads"), t("Reads %1").arg(reads.join(QStringLiteral(", "))), QStringLiteral("ok")));
    if (clipIn) out.append(reach(QStringLiteral("reads"), t("Reads what you copied, when it runs"), QStringLiteral("ok")));
    if (!writes.isEmpty()) out.append(reach(QStringLiteral("writes"), t("Writes into %1").arg(writes.join(QStringLiteral(", "))), QStringLiteral("ok")));
    for (const QString &c : std::as_const(changes)) out.append(reach(QStringLiteral("changes"), c, QStringLiteral("warn")));
    if (clipOut) out.append(reach(QStringLiteral("writes"), t("Puts text on the clipboard"), QStringLiteral("ok")));
    if (ai) out.append(reach(QStringLiteral("ai"), t("Uses the built-in AI, on this computer: nothing goes online"), QStringLiteral("ok")));
    if (opens) out.append(reach(QStringLiteral("opens"), t("Opens files, apps or links"), QStringLiteral("ok")));
    if (mail) out.append(reach(QStringLiteral("opens"), t("Makes an email for you to send"), QStringLiteral("ok")));
    if (!settings.isEmpty()) out.append(reach(QStringLiteral("changes"), t("Changes settings: %1").arg(settings.join(QStringLiteral(", "))), QStringLiteral("warn")));
    if (downloads) out.append(reach(QStringLiteral("sends"), t("Downloads the links it’s given"), QStringLiteral("warn")));
    if (nearby) out.append(reach(QStringLiteral("sends"), t("Sends files by Nearby Share, to the people you pick"), QStringLiteral("warn")));
    for (const QString &b : std::as_const(boxes))
        out.append(reach(QStringLiteral("box"), b.isEmpty() ? t("Runs a command in a Linux box: it can do anything inside that box")
                                                             : t("Runs a command in the box “%1”: it can do anything inside that box").arg(b), QStringLiteral("warn")));
    for (const QString &h : std::as_const(sends))
        out.append(reach(QStringLiteral("sends"), t("Sends to %1, once you allow that address").arg(h), QStringLiteral("bad")));
    if (hook) out.append(reach(QStringLiteral("hook"), t("Listens for a web hook: only programs on this computer can call it, at a secret address of yours"), QStringLiteral("warn")));
    if (command) {
        // Hosts named in the commands: shown, though a command can reach anything
        static const QRegularExpression host(QStringLiteral("(?:https?|ftp|sftp|ssh|rsync)://([A-Za-z0-9.-]+)|\\b([A-Za-z0-9-]+(?:\\.[A-Za-z0-9-]+)*\\.(?:com|net|org|io|dev|app|example))\\b"));
        QStringList hosts;
        for (const QString &c : std::as_const(commandTexts)) {
            auto it = host.globalMatch(c);
            while (it.hasNext()) {
                const auto m = it.next();
                hosts.append(m.captured(1).isEmpty() ? m.captured(2) : m.captured(1));
            }
        }
        hosts.removeDuplicates();
        if (!hosts.isEmpty()) out.append(reach(QStringLiteral("sends"), t("Can send to %1").arg(hosts.join(QStringLiteral(", "))), QStringLiteral("bad")));
        out.append(reach(QStringLiteral("runs"), t("Runs a command: it can do anything you can"), QStringLiteral("warn")));
    }
    return out;
}

Flow withoutCommands(const Flow &flow)
{
    Flow f = flow;
    for (;;) {
        QString cmd;
        for (const Node &n : f.nodes)
            if (n.action == QLatin1String("advanced.command")) { cmd = n.id; break; }
        if (cmd.isEmpty()) break;
        const QList<Wire> ins = f.wiresInto(cmd), outs = f.wiresOutOf(cmd);
        f.wires.erase(std::remove_if(f.wires.begin(), f.wires.end(), [&](const Wire &w) { return w.from == cmd || w.to == cmd; }), f.wires.end());
        f.nodes.erase(std::remove_if(f.nodes.begin(), f.nodes.end(), [&](const Node &n) { return n.id == cmd; }), f.nodes.end());
        // What went in goes straight to where it went out, where it still fits
        for (const Wire &i : ins)
            for (const Wire &o : outs) {
                const Wire joined{i.from, i.out, o.to};
                if (canConnect(f, joined).isEmpty()) f.wires.append(joined);
            }
    }
    return f;
}

QString importFlow(const QString &path, const QString &via, QString *error)
{
    Flow f;
    if (!loadFlowFile(path, &f, error)) return {};
    const QStringList taken = flowIds();
    f.id = makeId(f.id.isEmpty() ? f.name : f.id, taken);
    if (f.origin.from.isEmpty()) f.origin.from = QStringLiteral("someone else");
    f.origin.via = via;
    f.origin.at = QDateTime::currentMSecsSinceEpoch();
    // Its starters stay as they were sent, but nothing runs until it's allowed
    if (!saveFlow(f, error)) return {};
    forget(f.id);
    return f.id;
}

Flow sharedCopy(const Flow &flow)
{
    Flow f = flow;
    f.origin = {};
    f.questions.clear();
    // What stays home: the web hook (its secret lives outside the file anyway)
    f.starters.erase(std::remove_if(f.starters.begin(), f.starters.end(), [](const Starter &s) { return s.kind == QLatin1String("hook"); }), f.starters.end());
    const QString home = QDir::homePath();
    const auto isHomeFolder = [&](const QString &v) {
        const QString t = v.trimmed();
        return t == QLatin1String("~") || t.startsWith(QLatin1String("~/")) || t == home || t.startsWith(home + u'/');
    };
    const auto shown = [&](QString v) {   // "~/…" rather than the sender's own home
        v = v.trimmed();
        if (v == home || v.startsWith(home + u'/')) v = u'~' + v.mid(home.size());
        return v;
    };
    // Starters' folders
    for (Starter &s : f.starters) {
        if (s.kind == QLatin1String("folder") && isHomeFolder(s.set.value("folder").toString())) {
            s.set.insert("folder", shown(s.set.value("folder").toString()));
            f.questions.append({QStringLiteral("starter:folder"), QStringLiteral("folder"),
                                QCoreApplication::translate("workflows", "Which folder should it watch?"), QStringLiteral("folder"), s.set.value("folder")});
        }
        if (s.kind == QLatin1String("wifi") && !s.set.value("network").toString().isEmpty()) {
            // Where someone works or lives isn't sent: only the question
            f.questions.append({QStringLiteral("starter:wifi"), QStringLiteral("network"), QCoreApplication::translate("workflows", "Which Wi-Fi network?"),
                                QStringLiteral("network"), QString()});
            s.set.insert("network", QString());
        }
    }
    // Boxes' folders and boxes
    for (Node &n : f.nodes) {
        const Action *a = action(n.action);
        if (!a) continue;
        for (const Field &fld : a->fields) {
            const QVariant v = n.set.value(fld.key);
            if (fld.type == QLatin1String("folder") && v.isValid() && isHomeFolder(v.toString())) {
                n.set.insert(fld.key, shown(v.toString()));
                f.questions.append({n.id, fld.key, QCoreApplication::translate("workflows", "%1: %2").arg(boxTitle(f, n), fld.label), QStringLiteral("folder"),
                                    n.set.value(fld.key)});
            } else if (fld.key == QLatin1String("box") && !v.toString().isEmpty()) {
                f.questions.append({n.id, fld.key, QCoreApplication::translate("workflows", "%1: which of your boxes?").arg(boxTitle(f, n)), QStringLiteral("box"), v});
            }
            if (f.questions.size() >= 20) break;
        }
    }
    return f;
}

QString exportFlow(const Flow &flow, const QString &path)
{
    const Flow f = sharedCopy(flow);
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly)) return QCoreApplication::translate("workflows", "It couldn’t be saved there.");
    out.write(QJsonDocument(f.toJson()).toJson(QJsonDocument::Indented));
    if (!out.commit()) return QCoreApplication::translate("workflows", "It couldn’t be saved there.");
    return {};
}

void answerQuestions(Flow &flow, const QVariantMap &answers)
{
    for (int i = 0; i < flow.questions.size(); ++i) {
        const Question &q = flow.questions.at(i);
        const QString key = QString::number(i);
        const QVariant v = answers.contains(key) ? answers.value(key) : q.was;
        if (q.node.startsWith(QLatin1String("starter:"))) {
            for (Starter &s : flow.starters)
                if (s.kind == q.node.mid(8)) s.set.insert(q.key, v);
        } else {
            for (Node &n : flow.nodes)
                if (n.id == q.node) n.set.insert(q.key, v);
        }
    }
    flow.questions.clear();
}
}
