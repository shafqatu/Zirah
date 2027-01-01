// SPDX-License-Identifier: GPL-3.0-or-later
// Zirah Remote's rules for work, in the security service (remote.h's
// "rules" section; remoterules.h; CONTRACT.md "Rules")
#include "remote.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTimer>

#include <sys/stat.h>

namespace {
// A damaged remote-work.json's rules: every part off, only administrators
// pairing, no log server (each the "less" side, remoterules::less)
remoterules::Rules rulesAllOff()
{
    remoterules::Rules r;
    r.printing = r.filesFrom = r.filesTo = r.copyFrom = r.copyTo = r.sound = r.microphone = false;
    r.adminPairs = true;
    r.logTo.clear();
    return r;
}

// What the company's file says of each state, in the log and on the page
QString refusedWords(const remoterules::Read &r, qint64 lastSerial)
{
    const QString s = r.state;
    if (s == QLatin1String("bad-key")) return r.why.isEmpty() ? QStringLiteral("company.pub isn’t a key") : r.why;
    if (s == QLatin1String("no-signature")) return QStringLiteral("rules.json.sig isn’t there");
    if (s == QLatin1String("bad-signature")) return r.why.isEmpty() ? QStringLiteral("it isn’t signed by your company’s key") : r.why;
    if (s == QLatin1String("broken")) return QStringLiteral("it’s broken: %1").arg(r.why);
    if (s == QLatin1String("older")) return QStringLiteral("its serial, %1, is lower than the last one taken, %2").arg(r.file.serial).arg(lastSerial);
    if (s == QLatin1String("reused")) return QStringLiteral("its serial, %1, was taken before with other rules").arg(r.file.serial);
    return r.why;
}

// Each rule in a line of the log: what it is now
QString ruleWords(const QString &name, const remoterules::Rules &r)
{
    const auto onOff = [](bool on, const QString &what) { return on ? what + QStringLiteral(": on") : what + QStringLiteral(": off"); };
    if (name == QLatin1String("printing")) return onOff(r.printing, QStringLiteral("printing on the app’s computer"));
    if (name == QLatin1String("filesFrom")) return onOff(r.filesFrom, QStringLiteral("files from the Zirah to the app’s computer"));
    if (name == QLatin1String("filesTo")) return onOff(r.filesTo, QStringLiteral("files to the Zirah"));
    if (name == QLatin1String("copyFrom")) return onOff(r.copyFrom, QStringLiteral("copying from the Zirah"));
    if (name == QLatin1String("copyTo")) return onOff(r.copyTo, QStringLiteral("copying to the Zirah"));
    if (name == QLatin1String("sound")) return onOff(r.sound, QStringLiteral("sound on the app’s computer"));
    if (name == QLatin1String("microphone")) return onOff(r.microphone, QStringLiteral("the app’s microphone"));
    if (name == QLatin1String("adminPairs")) return r.adminPairs ? QStringLiteral("only administrators pair apps") : QStringLiteral("the person signed in pairs apps");
    if (name == QLatin1String("logTo")) return r.logTo.isEmpty() ? QStringLiteral("the log stays here") : QStringLiteral("the log goes to %1").arg(r.logTo);
    if (name == QLatin1String("comeBack")) return QStringLiteral("a dropped session kept %1 minutes").arg(r.comeBack / 60);
    if (name == QLatin1String("endAfter")) return r.endAfter ? QStringLiteral("sessions end after %1 hours").arg(r.endAfter / 3600) : QStringLiteral("sessions don’t end by themselves");
    return name;
}

// What a line of this service's own is about, for the company's log (its
// MSGID). Remote login's lines (OpenSSH) aren't Zirah Remote's: none of them go
bool isWork(const QString &text)
{
    return !text.contains(QLatin1String("remote login"), Qt::CaseInsensitive) && !text.contains(QLatin1String("logged in remotely"));
}
QString workKind(const QString &text)
{
    if (text.startsWith(QLatin1String("Pairing"))) return QStringLiteral("pairing");
    if (text.startsWith(QLatin1String("Paired"))) return QStringLiteral("paired");
    if (text.startsWith(QLatin1String("Forgot"))) return QStringLiteral("forgot");
    if (text.startsWith(QLatin1String("Remote desktop"))) return QStringLiteral("desktop");
    if (text.contains(QLatin1String("relay"))) return QStringLiteral("relay");
    if (text.contains(QLatin1String("second step"))) return QStringLiteral("second-step");
    if (text.contains(QLatin1String(" may now "))) return QStringLiteral("may");
    if (text.contains(QLatin1String("session"))) return QStringLiteral("rules");
    return QStringLiteral("zirah-remote");
}
bool isWarning(const QString &text)
{
    return text.contains(QLatin1String("wrong")) || text.contains(QLatin1String("refused")) || text.contains(QLatin1String("too many"), Qt::CaseInsensitive);
}

// The folder's and its three files' stat: size, times and inodes (a file
// copied over, or moved in its place, is seen)
QByteArray stampOf(const QString &dir)
{
    QByteArray out;
    for (const QString &f : {QString(), QStringLiteral("/company.pub"), QStringLiteral("/rules.json"), QStringLiteral("/rules.json.sig")}) {
        struct stat st{};
        if (::lstat(QFile::encodeName(dir + f).constData(), &st) != 0) {
            out += "-;";
            continue;
        }
        out += QByteArray::number(qulonglong(st.st_dev)) + ':' + QByteArray::number(qulonglong(st.st_ino)) + ':' + QByteArray::number(qlonglong(st.st_size)) + ':'
             + QByteArray::number(qlonglong(st.st_mtim.tv_sec)) + '.' + QByteArray::number(qlonglong(st.st_mtim.tv_nsec)) + ':'
             + QByteArray::number(qlonglong(st.st_ctim.tv_sec)) + '.' + QByteArray::number(qlonglong(st.st_ctim.tv_nsec)) + ':'
             + QByteArray::number(uint(st.st_mode)) + ':' + QByteArray::number(uint(st.st_uid)) + ';';
    }
    return out;
}
}   // namespace

void RemoteAccess::startWork()
{
    // This service's own Zirah Remote lines go to the company's log too (the
    // door's go there from doorLog, with the door's kind); the same words for
    // two people (the relay's) once
    connect(this, &RemoteAccess::logged, this, [this](const QString &kind, const QString &text, qint64) {
        static QString last;
        static qint64 lastAt = 0;
        if (kind != QLatin1String("remote") || m_doorWork || !isWork(text)) return;
        if (text == last && timeNow() - lastAt < 2) return;
        last = text;
        lastAt = timeNow();
        emit workLine(workKind(text), text, isWarning(text), false);
    });
}

void RemoteAccess::work(const QString &kind, const QString &text, bool warning)
{
    m_doorWork = true;
    emit logged(QStringLiteral("remote"), text);
    m_doorWork = false;
    emit workLine(kind, text, warning, false);
}

// ---- its own, saved -----------------------------------------------------------------

void RemoteAccess::loadWork(const QJsonObject &w)
{
    // (each it knows, as saved; one that no longer passes keeps its default)
    remoterules::Rules r;
    // (0.9.14's first names, if saved so: as both ways, the review's L8)
    const QJsonObject own = remoterules::withOldNames(w.value(QLatin1String("rules")).toObject());
    for (const QString &n : remoterules::kNames) {
        if (n == QLatin1String("comeBack") || n == QLatin1String("endAfter") || !own.contains(n)) continue;
        remoterules::Rules t = r;
        if (remoterules::setOne(t, n, own.value(n)).isEmpty()) r = t;
    }
    m_own = r;
    m_workDamaged = w.value(QLatin1String("damaged")).toInteger();
    m_companySeen = w.value(QLatin1String("companySeen")).toObject();
    // The company's file in force before: only if it's still signed by its key
    const QJsonObject kept = w.value(QLatin1String("company")).toObject();
    const QByteArray key = QByteArray::fromHex(kept.value(QLatin1String("key")).toString().toLatin1());
    const QByteArray json = QByteArray::fromBase64(kept.value(QLatin1String("json")).toString().toLatin1());
    const QByteArray sig = QByteArray::fromBase64(kept.value(QLatin1String("sig")).toString().toLatin1());
    remoterules::File f;
    m_company = {};
    if (!json.isEmpty() && remoterules::verify(key, json, sig) && remoterules::parse(json, &f).isEmpty()) {
        m_company.key = key;
        m_company.json = json;
        m_company.sig = sig;
        m_company.file = f;
        m_company.since = kept.value(QLatin1String("since")).toInteger();
    }
    readCompany();
}

QJsonObject RemoteAccess::savedWork() const
{
    return workJson(m_own, m_workDamaged);
}

QJsonObject RemoteAccess::workJson(const remoterules::Rules &rules, qint64 damaged) const
{
    QJsonObject own = remoterules::toJson(rules);
    own.remove(QStringLiteral("comeBack"));
    own.remove(QStringLiteral("endAfter"));
    QJsonObject kept;
    if (!m_company.json.isEmpty())
        kept = QJsonObject{{"key", QString::fromLatin1(m_company.key.toHex())}, {"json", QString::fromLatin1(m_company.json.toBase64())},
                           {"sig", QString::fromLatin1(m_company.sig.toBase64())}, {"since", m_company.since}};
    QJsonObject w{{"rules", own}, {"companySeen", m_companySeen}, {"company", kept}};
    if (damaged > 0) w.insert(QStringLiteral("damaged"), damaged);
    return w;
}

QJsonObject RemoteAccess::readWork()
{
    if (workFile.isEmpty()) return {};
    const QString aside = workFile + QStringLiteral(".damaged");
    QString why;
    if (QFileInfo::exists(workFile) || QFileInfo(workFile).isSymLink()) {
        QFile f(workFile);
        QJsonParseError e{};
        QJsonDocument d;
        if (f.open(QIODevice::ReadOnly)) d = QJsonDocument::fromJson(f.readAll(), &e);
        if (f.isOpen() && e.error == QJsonParseError::NoError && d.isObject()) {
            m_workWritten = d.object();
            return m_workWritten;
        }
        why = f.isOpen() ? (e.error != QJsonParseError::NoError ? e.errorString() : QStringLiteral("not a JSON object")) : f.errorString();
        f.close();
        // (moved aside, in place of the one moved before; if it can't be,
        // nothing is written over it)
        if (QFileInfo::exists(aside)) QFile::remove(aside);
        m_workWritable = QFile::rename(workFile, aside);
        m_workDamaged = timeNow();
        m_workWritten = {};
    } else if (QFileInfo::exists(aside)) {
        why = QStringLiteral("none, but a damaged one was moved aside before");
        m_workDamaged = qMax<qint64>(1, QFileInfo(aside).lastModified().toSecsSinceEpoch());
    } else {
        return {};   // (a first start)
    }
    const QString kept = m_workWritable ? aside : workFile;
    qWarning("zirah-securityd: %s couldn't be read (%s): the rules for work are all off until an administrator sets them again",
             qPrintable(workFile), qPrintable(why));
    // (said once the service is up: the log isn't listened to yet)
    QTimer::singleShot(0, this, [this, why, kept] {
        work(QStringLiteral("rules"),
             QStringLiteral("Zirah Remote couldn’t read its rules for work (%1), so its own rules turn every part off, let only administrators "
                            "pair apps and send the log nowhere, until an administrator sets them again; the file is kept as %2").arg(why, kept),
             true);
    });
    return workJson(rulesAllOff(), m_workDamaged);
}

bool RemoteAccess::saveWork()
{
    if (writeWork(savedWork())) {
        m_workFailSaid = false;
        return true;
    }
    // (once until it's written again: each save tries)
    if (!m_workFailSaid)
        work(QStringLiteral("rules"), QStringLiteral("Zirah Remote couldn’t save its rules for work to %1; it tries again at the next change").arg(workFile), true);
    m_workFailSaid = true;
    return false;
}

bool RemoteAccess::writeWork(const QJsonObject &w)
{
    if (w == m_workWritten) return true;
    if (workFile.isEmpty()) {
        m_workWritten = w;
        return true;
    }
    if (!m_workWritable) return false;
    QSaveFile f(workFile);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    const QByteArray bytes = QJsonDocument(w).toJson(QJsonDocument::Compact);
    if (f.write(bytes) != bytes.size()) {
        f.cancelWriting();
        return false;
    }
    if (!f.commit()) return false;
    QFile::setPermissions(workFile, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    m_workWritten = w;
    return true;
}

remoterules::Rules RemoteAccess::ownRules() const
{
    remoterules::Rules r = m_own;
    r.comeBack = m_comeBack;
    r.endAfter = m_endAfter;
    return r;
}

remoterules::Rules RemoteAccess::rules() const
{
    remoterules::Rules r = ownRules();
    if (m_company.inForce)
        for (const QString &n : m_company.file.set) remoterules::setOne(r, n, remoterules::valueOf(m_company.file.rules, n));
    return r;
}

bool RemoteAccess::forgotten(const QString &ed25519) const
{
    return m_company.inForce && !m_company.file.forget.isEmpty() && m_company.file.forget.contains(remoterules::appId(ed25519));
}

QJsonObject RemoteAccess::rulesStatus() const
{
    const remoterules::Rules in = rules();
    QJsonObject o = remoterules::toJson(in);
    o.insert(QStringLiteral("own"), remoterules::toJson(ownRules()));
    o.insert(QStringLiteral("set"), QJsonArray::fromStringList(m_company.inForce ? m_company.file.set : QStringList()));
    o.insert(QStringLiteral("off"), QJsonArray::fromStringList(remoterules::offForLine(in)));
    // (its rules couldn't be read: since when, and where the file is kept)
    if (m_workDamaged > 0) {
        o.insert(QStringLiteral("damaged"), m_workDamaged);
        const QString kept = workFile.isEmpty() ? QString() : m_workWritable ? workFile + QStringLiteral(".damaged") : workFile;
        o.insert(QStringLiteral("damagedFile"), !kept.isEmpty() && QFileInfo::exists(kept) ? kept : QString());
    }
    const remoterules::Read &look = m_company.look;
    const QString print = look.key.isEmpty() ? QString() : remoterules::keyPrint(look.key);
    const qint64 last = print.isEmpty() ? 0 : m_companySeen.value(print).toObject().value(QLatin1String("serial")).toInteger();
    const bool refused = !look.state.isEmpty() && look.state != QLatin1String("ok") && look.state != QLatin1String("same") && look.state != QLatin1String("none");
    o.insert(QStringLiteral("company"), QJsonObject{
        {"state", look.state.isEmpty() ? QStringLiteral("none") : look.state},
        {"why", refused ? refusedWords(look, last) : QString()},
        {"inForce", m_company.inForce},
        {"name", m_company.inForce ? m_company.file.company : QString()},
        {"serial", m_company.inForce ? m_company.file.serial : 0},
        {"since", m_company.inForce ? m_company.since : 0},
        {"key", print},
        {"unknown", QJsonArray::fromStringList(m_company.inForce ? m_company.file.unknown : QStringList())},
        {"forget", qint64(m_company.inForce ? m_company.file.forget.size() : 0)}});
    return o;
}

QString RemoteAccess::checkRules(const QJsonObject &change, remoterules::Rules *to) const
{
    remoterules::Rules r = ownRules();
    if (change.isEmpty()) return QStringLiteral("Nothing to change.");
    for (auto it = change.begin(); it != change.end(); ++it) {
        if (!remoterules::kNames.contains(it.key())) return QStringLiteral("That isn’t one of Zirah Remote’s rules.");
        if (companySets(it.key())) return QStringLiteral("Your company’s rules set this, so it can’t be changed here.");
        const QString why = remoterules::setOne(r, it.key(), it.value());
        if (!why.isEmpty()) return why;
    }
    if (to) *to = r;
    return {};
}

bool RemoteAccess::rulesLess(const remoterules::Rules &to) const
{
    const remoterules::Rules own = ownRules();
    for (const QString &n : remoterules::kNames)
        if (remoterules::valueOf(own, n) != remoterules::valueOf(to, n) && !remoterules::less(own, to, n)) return false;
    return true;
}

bool RemoteAccess::rulesShorter(const remoterules::Rules &to) const
{
    const remoterules::Rules own = ownRules();
    return to.comeBack != own.comeBack || to.endAfter != own.endAfter;
}

QString RemoteAccess::setRules(const remoterules::Rules &to, uint uid, bool admin)
{
    const remoterules::Rules own = ownRules();
    const qint64 damaged = admin ? 0 : m_workDamaged;
    if (to == own && damaged == m_workDamaged) return {};
    // (written first: a change that can't be kept isn't made)
    if (!writeWork(workJson(to, damaged))) return QStringLiteral("The rules couldn’t be saved, so nothing changed.");
    m_workFailSaid = false;
    if (damaged != m_workDamaged) {
        m_workDamaged = damaged;
        work(QStringLiteral("rules"), QStringLiteral("Zirah Remote’s rules for work were set again by %1, after they couldn’t be read").arg(nameOf(uid)));
    }
    if (to == own) {
        emit changed();
        return {};
    }
    QStringList said;
    for (const QString &n : remoterules::kNames) {
        if (n == QLatin1String("comeBack") || n == QLatin1String("endAfter")) continue;
        if (remoterules::valueOf(own, n) != remoterules::valueOf(to, n)) said << ruleWords(n, to);
    }
    m_own = to;
    if (!said.isEmpty()) work(QStringLiteral("rules"), QStringLiteral("Zirah Remote’s rules changed by %1: %2").arg(nameOf(uid), said.join(QStringLiteral("; "))));
    // (these two say it themselves)
    if (to.comeBack != m_comeBack) setComeBack(to.comeBack);
    if (to.endAfter != m_endAfter) setEndAfter(to.endAfter);
    emit changed();
    emit rulesChanged();
    return {};
}

// ---- the company's file ---------------------------------------------------------------

void RemoteAccess::readCompany()
{
    const QByteArray stamp = stampOf(companyDir);
    if (stamp == m_company.stamp) return;
    m_company.stamp = stamp;
    remoterules::Read r = remoterules::readDir(companyDir, 0, {}, companyRootOnly);
    // Against what was taken with this key before
    qint64 last = 0;
    if (r.state == QLatin1String("ok")) {
        const QJsonObject seen = m_companySeen.value(remoterules::keyPrint(r.key)).toObject();
        last = seen.value(QLatin1String("serial")).toInteger();
        const QByteArray sha = QByteArray::fromHex(seen.value(QLatin1String("sha256")).toString().toLatin1());
        if (r.file.serial < last) r.state = QStringLiteral("older");
        else if (r.file.serial == last) r.state = r.sha256 == sha ? QStringLiteral("same") : QStringLiteral("reused");
    }
    const remoterules::Read before = m_company.look;
    m_company.look = r;
    const bool wasInForce = m_company.inForce;
    if (r.state == QLatin1String("ok") || r.state == QLatin1String("same")) {
        takeCompany(r, r.state == QLatin1String("same"));
        return;
    }
    if (r.state == QLatin1String("none") || r.state == QLatin1String("no-key")) {
        companyGone(r.state);
        return;
    }
    // Refused: said, and the file in force before stays, if the key there is its own
    // (or can't be read: nobody took the key away)
    m_company.inForce = !m_company.json.isEmpty() && (r.key.isEmpty() || r.key == m_company.key);
    if (before.state != r.state || before.sha256 != r.sha256 || before.why != r.why)
        work(QStringLiteral("company"), QStringLiteral("Zirah Remote refused your company’s rules file: %1%2")
                 .arg(refusedWords(r, last),
                      m_company.inForce ? QStringLiteral("; the rules taken before stay (serial %1)").arg(m_company.file.serial) : QString()),
             true);
    emit changed();
    if (wasInForce != m_company.inForce) emit rulesChanged();
}

void RemoteAccess::takeCompany(const remoterules::Read &r, bool same)
{
    const bool again = m_company.inForce && m_company.json == r.json;
    const bool fresh = m_company.json != r.json;
    m_company.key = r.key;
    m_company.json = r.json;
    m_company.sig = r.sig;
    m_company.file = r.file;
    m_company.inForce = true;
    if (fresh || m_company.since == 0) m_company.since = timeNow();
    m_companySeen.insert(remoterules::keyPrint(r.key), QJsonObject{{"serial", r.file.serial}, {"sha256", QString::fromLatin1(r.sha256.toHex())}});
    if (fresh || !same) {
        QStringList sets;
        for (const QString &n : r.file.set) sets << ruleWords(n, r.file.rules);
        QString line = QStringLiteral("Zirah Remote took %1’s rules, serial %2: %3").arg(r.file.company).arg(r.file.serial)
                           .arg(sets.isEmpty() ? QStringLiteral("they set no rules") : sets.join(QStringLiteral("; ")));
        if (!r.file.forget.isEmpty()) line += QStringLiteral("; %1 app keys to forget").arg(r.file.forget.size());
        if (!r.file.unknown.isEmpty()) line += QStringLiteral("; ignored what this Zirah doesn’t know: %1").arg(r.file.unknown.join(QStringLiteral(", ")));
        work(QStringLiteral("company"), line);
    }
    forgetListed();
    emit changed();
    if (!again) emit rulesChanged();
}

void RemoteAccess::companyGone(const QString &why)
{
    const bool was = m_company.inForce;
    m_company.inForce = false;
    // (taken away: at the next start too; the serials taken stay, so an older
    // file can't come back with the same key)
    m_company.json.clear();
    m_company.sig.clear();
    m_company.key.clear();
    m_company.file = {};
    m_company.since = 0;
    if (was)
        work(QStringLiteral("company"), why == QLatin1String("no-key") ? QStringLiteral("Zirah Remote: your company’s key was taken away, so its rules no longer apply")
                                                                       : QStringLiteral("Zirah Remote: your company’s rules file was taken away, so its rules no longer apply"));
    emit changed();
    if (was) emit rulesChanged();
}

void RemoteAccess::forgetListed()
{
    if (!m_company.inForce || m_company.file.forget.isEmpty()) return;
    QStringList keys;
    for (auto it = m_apps.constBegin(); it != m_apps.constEnd(); ++it)
        for (const QJsonValue &v : it.value().toArray()) {
            const QString ed = v.toObject().value(QLatin1String("ed25519")).toString();
            if (forgotten(ed)) keys << ed;
        }
    // (each says "Forgot …"; the shell ends its sessions as the list of apps changes)
    for (const QString &k : std::as_const(keys)) forgetApp(k);
}

QString RemoteAccess::setCompanyKey(const QString &text, uint uid)
{
    const QString path = companyDir + QStringLiteral("/company.pub");
    if (text.trimmed().isEmpty()) {
        if (!QFile::exists(path)) return {};
        if (!QFile::remove(path)) return QStringLiteral("The company’s key couldn’t be taken away.");
        work(QStringLiteral("company"), QStringLiteral("Zirah Remote: the company’s key was taken away by %1").arg(nameOf(uid)));
        readCompany();
        return {};
    }
    const QByteArray raw = remoterules::publicKeyOf(text.toLatin1());
    if (raw.isEmpty()) return QStringLiteral("That isn’t a company’s key: it’s 64 digits and letters a to f, as zirah-remote-rules new-key prints it.");
    // (the folder and the key anyone may read: it isn't a secret)
    if (!QDir().mkpath(companyDir)) return QStringLiteral("The company’s key couldn’t be kept.");
    ::chmod(QFile::encodeName(companyDir).constData(), 0755);
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return QStringLiteral("The company’s key couldn’t be kept.");
    f.write(raw.toHex() + '\n');
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    if (!f.commit()) return QStringLiteral("The company’s key couldn’t be kept.");
    work(QStringLiteral("company"), QStringLiteral("Zirah Remote: a company key was set by %1 (%2)").arg(nameOf(uid), remoterules::keyPrint(raw)));
    readCompany();
    return {};
}
