#include "cameraguard.h"
#include "pwwatch.h"
#include "security.h"
#include "wifiagent.h"
#include "netcontrol.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>

#include <algorithm>
#include <csignal>
#include <memory>
#include <sys/prctl.h>
#include <sys/types.h>
#include <unistd.h>

namespace
{
CameraGuard *s_instance = nullptr;

QString rulesPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/camera-access.json");
}

QString readAll(const QString &path, int max = 4096)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.read(max));
}

// WIFI:S:…;T:…;P:…;H:…;; with \ escapes
QMap<QString, QString> wifiFields(const QString &code)
{
    QMap<QString, QString> out;
    QString key, value;
    bool inValue = false, escaped = false;
    for (const QChar c : code.mid(5)) {
        if (escaped) { (inValue ? value : key) += c; escaped = false; }
        else if (c == u'\\') escaped = true;
        else if (!inValue && c == u':') inValue = true;
        else if (c == u';') {
            if (!key.isEmpty()) out.insert(key.trimmed().toUpper(), value);
            key.clear(); value.clear(); inValue = false;
        } else (inValue ? value : key) += c;
    }
    return out;
}
}

CameraGuard::CameraGuard(QObject *parent) : QObject(parent)
{
    s_instance = this;
    reloadRules();
    // Control Panel › Privacy › Camera changes answers in the same file
    auto *files = new QFileSystemWatcher(this);
    QDir().mkpath(QFileInfo(rulesPath()).path());
    files->addPath(QFileInfo(rulesPath()).path());
    if (QFileInfo::exists(rulesPath())) files->addPath(rulesPath());
    connect(files, &QFileSystemWatcher::directoryChanged, this, [this, files] {
        if (QFileInfo::exists(rulesPath()) && !files->files().contains(rulesPath())) files->addPath(rulesPath());
        reloadRules();
    });
    connect(files, &QFileSystemWatcher::fileChanged, this, [this, files] {
        if (QFileInfo::exists(rulesPath()) && !files->files().contains(rulesPath())) files->addPath(rulesPath());
        reloadRules();
    });
    // The Security Center's level (its agent starts with the shell's windows)
    QTimer::singleShot(2000, this, [this] {
        if (SecurityAgent *s = SecurityAgent::instance()) {
            auto follow = [this, s] { setLevel(s->status().value(QStringLiteral("level")).toString().toLower()); };
            connect(s, &SecurityAgent::statusChanged, this, follow);
            follow();
        }
        watch();
    });
}

CameraGuard *CameraGuard::instance() { return s_instance; }

CameraGuard *CameraGuard::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance) new CameraGuard(nullptr);
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

void CameraGuard::reloadRules()
{
    QVariantMap rules = QJsonDocument::fromJson(readAll(rulesPath(), 1 << 16).toUtf8()).object().toVariantMap();
    // What was published but is gone now (forgotten in Control Panel)
    for (auto it = m_rules.cbegin(); it != m_rules.cend(); ++it)
        if (!rules.contains(it.key())) QProcess::startDetached(QStringLiteral("pw-metadata"), {"-n", "zirah-camera", "-d", "0", "rule." + it.key()});
    m_rules = rules;
    for (auto it = m_rules.cbegin(); it != m_rules.cend(); ++it) publish("rule." + it.key(), it.value().toString());
    emit rulesChanged();
}

void CameraGuard::saveRules()
{
    QDir().mkpath(QFileInfo(rulesPath()).path());
    QSaveFile f(rulesPath());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(QJsonObject::fromVariantMap(m_rules)).toJson());
        f.commit();
    }
    emit rulesChanged();
}

void CameraGuard::setLevel(const QString &level)
{
    const QString l = level == QLatin1String("strict") ? level : QStringLiteral("standard");
    if (l == m_level && m_monitor) return;
    m_level = l;
    publish(QStringLiteral("level"), l);
}

void CameraGuard::publish(const QString &key, const QString &value)
{
    // At Strict only root writes the metadata (answers go through the security service)
    if (m_level == QLatin1String("strict")) return;
    QProcess::startDetached(QStringLiteral("pw-metadata"), {"-n", "zirah-camera", "0", key, value});
}

// ---- the questions WirePlumber's hook asks ------------------------------------------

void CameraGuard::watch()
{
    if (m_monitor) return;
    m_monitor = new QProcess(this);
    m_monitor->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_monitor, &QProcess::readyRead, this, [this] {
        m_buffer += m_monitor->readAll();
        int nl;
        while ((nl = m_buffer.indexOf('\n')) >= 0) {
            onLine(m_buffer.left(nl));
            m_buffer.remove(0, nl + 1);
        }
    });
    connect(m_monitor, &QProcess::finished, this, [this] {
        // PipeWire or WirePlumber restarted (or the metadata isn't there yet): look again
        m_monitor->deleteLater();
        m_monitor = nullptr;
        QTimer::singleShot(5000, this, &CameraGuard::watch);
    });
    // Line by line (pw-metadata's output to a pipe is otherwise held in its buffer)
    // Goes when the shell goes, even when the shell is killed (no orphan watchers)
    m_monitor->setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGTERM); });
    m_monitor->start(QStringLiteral("stdbuf"), {"-oL", "pw-metadata", "-n", "zirah-camera", "-m"});
    // pw-metadata -m keeps following an object that's gone when WirePlumber restarts:
    // see which object is the current one and start again on a change. When
    // PipeWire's metadata changes (the shell's PipeWire watch, pwwatch.h), or
    // every 10 s while that can't be followed.
    if (!m_check) {
        PipeWireWatch *pw = PipeWireWatch::instance();
        connect(pw, &PipeWireWatch::changed, this, [this] {
            PipeWireWatch *pw = PipeWireWatch::instance();
            if (!pw->live()) return;
            const QJsonObject meta = pw->metadata(QStringLiteral("zirah-camera"));
            const QString id = meta.isEmpty() ? QString() : QString::number(meta.value(QLatin1String("id")).toInt());
            if (!id.isEmpty() && !m_metaId.isEmpty() && id != m_metaId && m_monitor) m_monitor->kill();
        });
        connect(pw, &PipeWireWatch::liveChanged, this, [this] {
            if (PipeWireWatch::instance()->live()) m_check->stop();
            else m_check->start();
        });
        m_check = new QTimer(this);
        m_check->setInterval(10000);
        connect(m_check, &QTimer::timeout, this, [this] {
            auto *p = new QProcess(this);
            connect(p, &QProcess::finished, this, [this, p] {
                const QString out = QString::fromUtf8(p->readAllStandardOutput());
                p->deleteLater();
                const QString id = out.section(u'\n', 0, 0).section(u' ', -1).trimmed();
                if (!id.isEmpty() && !m_metaId.isEmpty() && id != m_metaId && m_monitor) m_monitor->kill();
            });
            p->start(QStringLiteral("timeout"), {QStringLiteral("3"), QStringLiteral("pw-metadata"), QStringLiteral("-n"), QStringLiteral("zirah-camera")});
        });
        if (!pw->live()) m_check->start();
    }
    // What the hook needs to know, once the metadata is there
    QTimer::singleShot(1500, this, [this] {
        publish(QStringLiteral("level"), m_level);
        for (auto it = m_rules.cbegin(); it != m_rules.cend(); ++it) publish("rule." + it.key(), it.value().toString());
    });
}

void CameraGuard::onLine(const QByteArray &raw)
{
    // The metadata (re)appeared (WirePlumber started): what its hook needs to know
    if (raw.startsWith("Found ")) {
        m_metaId = QString::fromUtf8(raw).section(u' ', -1).trimmed();
        // A new metadata object: the questions still open follow in its list; cards
        // for questions of the WirePlumber before it would never get an answer
        for (int i = m_cards.size() - 1; i >= 0; --i)
            if (m_cards.at(i).toMap().value("kind").toString() == QLatin1String("camera")) {
                m_cards.removeAt(i);
                emit cardsChanged();
            }
        publish(QStringLiteral("level"), m_level);
        for (auto it = m_rules.cbegin(); it != m_rules.cend(); ++it) publish("rule." + it.key(), it.value().toString());
        return;
    }
    static const QRegularExpression re(QStringLiteral("key:'([^']*)' value:'(.*)' type:'([^']*)'"));
    const auto m = re.match(QString::fromUtf8(raw));
    if (!m.hasMatch()) return;
    const QString key = m.captured(1), value = m.captured(2);
    if (!key.startsWith(QLatin1String("ask."))) return;
    const QString node = key.mid(4);
    const QString id = QStringLiteral("cam-") + node;
    const QJsonObject q = QJsonDocument::fromJson(value.toUtf8()).object();
    if (q.isEmpty()) {   // the question went away (answered, or the stream quit)
        removeCard(id);
        return;
    }
    const QString who = q.value("who").toString();
    const int pid = q.value("pid").toVariant().toInt();
    // PipeWire gives a gone stream's number to the next one: the same card only
    // when it's the same program asking
    for (const QVariant &c : std::as_const(m_cards))
        if (c.toMap().value("id").toString() == id) {
            if (c.toMap().value("pid").toInt() == pid) return;
            removeCard(id);
            break;
        }
    // A program that has already quit isn't asked about
    if (pid > 0 && !QFileInfo::exists(QStringLiteral("/proc/%1").arg(pid))) return;
    // The program as the kernel knows it (its file and folder), and who started it
    QString program, parent;
    if (pid > 0) {
        program = QFileInfo(QStringLiteral("/proc/%1/exe").arg(pid)).symLinkTarget();
        const QString stat = readAll(QStringLiteral("/proc/%1/stat").arg(pid));
        const int ppid = stat.section(u')', -1).trimmed().section(u' ', 1, 1).toInt();
        if (ppid > 1) parent = readAll(QStringLiteral("/proc/%1/comm").arg(ppid)).trimmed();
    }
    const bool firefox = who.contains(QLatin1String("firefox"));
    const bool own = who.startsWith(QLatin1String("zirah-"));
    QString app = q.value("app").toString();
    if (firefox) app = QStringLiteral("Firefox");
    else if (who == QLatin1String("zirah-camera")) app = tr("Zirah Camera");
    QVariantMap card{{"kind", "camera"}, {"id", id}, {"node", node}, {"who", who}, {"app", app.isEmpty() ? who : app},
                     {"program", program.isEmpty() ? who : program}, {"parent", parent}, {"camera", q.value("camera").toString()},
                     {"firefox", firefox}, {"own", own}, {"strict", q.value("level").toString() == QLatin1String("strict")},
                     {"always", firefox && q.value("level").toString() != QLatin1String("strict")},
                     {"wait", firefox ? 30 : 18}, {"since", QDateTime::currentSecsSinceEpoch()}, {"pid", pid}};
    m_cards.prepend(card);
    emit cardsChanged();
    // Nobody answers: not this time
    QTimer::singleShot((firefox ? 30 : 18) * 1000, this, [this, id] {
        for (const QVariant &c : std::as_const(m_cards))
            if (c.toMap().value("id").toString() == id) { answer(id, false, false); return; }
    });
}

void CameraGuard::answer(const QString &id, bool allow, bool always)
{
    QVariantMap card;
    for (const QVariant &c : std::as_const(m_cards))
        if (c.toMap().value("id").toString() == id) card = c.toMap();
    if (card.isEmpty()) return;
    removeCard(id);
    if (card.value("kind") != QLatin1String("camera")) return;
    const QString who = card.value("who").toString();
    // Kept: "Always allow" (never at Strict, which asks every time)
    if (always && allow && !card.value("strict").toBool() && m_level != QLatin1String("strict") && !who.isEmpty()) {
        m_rules.insert(who, QStringLiteral("allow"));
        saveRules();
        publish("rule." + who, QStringLiteral("allow"));
    }
    sendAnswer(card.value("node").toString(), allow);
}

// Standard: straight into the metadata. Strict: no program of the person's may write
// it (so none can answer itself), so the security service writes it, as root
void CameraGuard::sendAnswer(const QString &node, bool allow)
{
    if (m_level != QLatin1String("strict")) {
        publish("answer." + node, allow ? QStringLiteral("allow") : QStringLiteral("deny"));
        return;
    }
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security"),
                                                    QStringLiteral("org.zirah.Security1"), QStringLiteral("AnswerCamera"));
    m << node << allow;
    QDBusConnection::systemBus().asyncCall(m, 20000);
}

void CameraGuard::removeCard(const QString &id)
{
    for (int i = 0; i < m_cards.size(); ++i)
        if (m_cards.at(i).toMap().value("id").toString() == id) {
            m_cards.removeAt(i);
            m_wifiPass.remove(id);
            emit cardsChanged();
            return;
        }
}

// ---- Wi-Fi codes ----------------------------------------------------------------------

QString CameraGuard::askWifi(const QString &code)
{
    if (!code.startsWith(QLatin1String("WIFI:"), Qt::CaseInsensitive) || code.size() > 1024) return tr("That isn't a Wi-Fi code.");
    const QMap<QString, QString> f = wifiFields(code);
    const QString ssid = f.value(QStringLiteral("S"));
    if (ssid.isEmpty() || ssid.size() > 32) return tr("The code doesn't name a network.");
    const QString type = f.value(QStringLiteral("T")).toUpper();
    const bool open = type.isEmpty() || type == QLatin1String("NOPASS");
    // The same code read again (the camera keeps seeing it): one card, not a stack
    for (const QVariant &c : std::as_const(m_cards)) {
        const QVariantMap m = c.toMap();
        if (m.value("kind").toString() == QLatin1String("wifi") && m.value("ssid").toString() == ssid) {
            m_wifiPass.insert(m.value("id").toString(), f.value(QStringLiteral("P")));
            return {};
        }
    }
    const QString id = QStringLiteral("wifi-%1").arg(m_next++);
    m_wifiPass.insert(id, f.value(QStringLiteral("P")));
    m_cards.prepend(QVariantMap{{"kind", "wifi"}, {"id", id}, {"ssid", ssid}, {"open", open},
                                {"security", open ? tr("None: anyone nearby can see what's sent") : type == QLatin1String("WEP") ? tr("WEP: old and easily broken")
                                                  : tr("%1 · the password stays hidden").arg(type == QLatin1String("SAE") ? QStringLiteral("WPA3") : QStringLiteral("WPA2"))},
                                {"hidden", f.value(QStringLiteral("H")).compare(QLatin1String("true"), Qt::CaseInsensitive) == 0}});
    emit cardsChanged();
    return {};
}

void CameraGuard::answerWifi(const QString &id, bool join, bool homeOrWork)
{
    QVariantMap card;
    for (const QVariant &c : std::as_const(m_cards))
        if (c.toMap().value("id").toString() == id) card = c.toMap();
    const QString pass = m_wifiPass.value(id);
    removeCard(id);
    if (!join || card.isEmpty()) return;
    const QString ssid = card.value("ssid").toString();
    static NetControl *net = new NetControl(this);
    if (!pass.isEmpty())
        if (WifiAgent *a = WifiAgent::instance()) a->presetPassphrase(ssid, pass);
    auto tryJoin = [ssid, hidden = card.value("hidden").toBool()]() -> bool {
        for (const QVariant &v : net->networks())
            if (v.toMap().value("name").toString() == ssid) {
                net->join(v.toMap().value("path").toString());
                return true;
            }
        if (hidden) { net->joinHidden(ssid); return true; }
        return false;
    };
    if (!tryJoin()) {
        net->scan();
        QTimer::singleShot(5000, this, [tryJoin, ssid] {
            if (!tryJoin()) qWarning("zirah-shell: the Wi-Fi network %s from a code isn't in range", qPrintable(ssid));
        });
    }
    // Home or work: once joined, the Security Center counts it as trusted (asks for the password);
    // otherwise it stays a public network, as every new one is
    if (homeOrWork) {
        auto *poll = new QTimer(this);
        auto tries = std::make_shared<int>(0);
        connect(poll, &QTimer::timeout, this, [poll, tries, ssid] {
            if (++*tries > 30) { poll->deleteLater(); return; }
            if (net->current().value("name").toString() != ssid) return;
            poll->deleteLater();
            QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security"),
                                                            QStringLiteral("org.zirah.Security1"), QStringLiteral("SetTrusted"));
            m << true;
            m.setInteractiveAuthorizationAllowed(true);
            QDBusConnection::systemBus().asyncCall(m, 120000);
        });
        poll->start(1000);
    }
}

// ---- Stop -----------------------------------------------------------------------------

void CameraGuard::stopCamera()
{
    auto *dump = new QProcess(this);
    connect(dump, &QProcess::finished, this, [this, dump] {
        const QJsonArray objects = QJsonDocument::fromJson(dump->readAllStandardOutput()).array();
        dump->deleteLater();
        QHash<int, QString> cls;
        QSet<int> cameras;   // a device's video source: not a picture an app makes (a screen share)
        for (const QJsonValue &v : objects) {
            const QJsonObject o = v.toObject();
            if (o.value("type").toString() != QLatin1String("PipeWire:Interface:Node")) continue;
            const QJsonObject props = o.value("info").toObject().value("props").toObject();
            const QString c = props.value("media.class").toString();
            cls.insert(o.value("id").toInt(), c);
            if (c == QLatin1String("Video/Source") && props.value("media.role").toString() != QLatin1String("Screen")
                && (props.contains("device.id") || !(props.contains("application.name") || props.contains("application.process.binary"))))
                cameras.insert(o.value("id").toInt());
        }
        for (const QJsonValue &v : objects) {
            const QJsonObject o = v.toObject();
            if (o.value("type").toString() != QLatin1String("PipeWire:Interface:Link")) continue;
            const QJsonObject info = o.value("info").toObject();
            const int out = info.value("output-node-id").toInt(), in = info.value("input-node-id").toInt();
            if (!cameras.contains(out) || cls.value(in) != QLatin1String("Stream/Input/Video")) continue;
            // WirePlumber's hook takes the link away and won't link the stream again…
            sendAnswer(QString::number(in), false);
            // …and links an app made itself go at once
            QProcess::startDetached(QStringLiteral("pw-cli"), {"destroy", QString::number(o.value("id").toInt())});
        }
    });
    dump->start(QStringLiteral("pw-dump"), {"-N"});
}

void CameraGuard::quitProgram(const QString &name)
{
    if (name.isEmpty()) return;
    const uid_t me = getuid();
    for (const QString &pid : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!pid.at(0).isDigit() || QFileInfo(QStringLiteral("/proc/") + pid).ownerId() != me) continue;
        if (readAll(QStringLiteral("/proc/%1/comm").arg(pid)).trimmed() != name) continue;
        const QDir fds(QStringLiteral("/proc/%1/fd").arg(pid));
        for (const QFileInfo &fd : fds.entryInfoList(QDir::System | QDir::NoDotAndDotDot))
            if (fd.symLinkTarget().startsWith(QLatin1String("/dev/video"))) {
                ::kill(pid.toInt(), SIGTERM);
                break;
            }
    }
}

QStringList CameraGuard::directUsers() const
{
    QStringList out;
    const uid_t me = getuid();
    for (const QString &pid : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!pid.at(0).isDigit() || QFileInfo(QStringLiteral("/proc/") + pid).ownerId() != me) continue;
        const QDir fds(QStringLiteral("/proc/%1/fd").arg(pid));
        for (const QFileInfo &fd : fds.entryInfoList(QDir::System | QDir::NoDotAndDotDot))
            if (fd.symLinkTarget().startsWith(QLatin1String("/dev/video"))) {
                const QString comm = readAll(QStringLiteral("/proc/%1/comm").arg(pid)).trimmed();
                if (!comm.isEmpty() && comm != QLatin1String("pipewire") && comm != QLatin1String("wireplumber") && !out.contains(comm)) out << comm;
                break;
            }
    }
    return out;
}

QVariantList CameraGuard::todayUses() const
{
    const QString path = qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + QStringLiteral("/.local/state")) + QStringLiteral("/zirah/privacy-log.json");
    const QJsonArray log = QJsonDocument::fromJson(readAll(path, 4 << 20).toUtf8()).array();
    const QDateTime now = QDateTime::currentDateTime();
    QDateTime start = QDateTime(now.date(), QTime(6, 0));
    if (start > now) start = QDateTime(now.date(), QTime(0, 0));
    const double span = std::max<qint64>(60, start.secsTo(now));
    QVariantList out;
    for (int i = log.size() - 1; i >= 0 && out.size() < 8; --i) {
        const QJsonObject o = log.at(i).toObject();
        const QString what = o.value("what").toString();
        if (what != QLatin1String("camera") && what != QLatin1String("mic")) continue;
        const QDateTime from = QDateTime::fromString(o.value("from").toString(), Qt::ISODate);
        const QDateTime to = o.value("to").toString().isEmpty() ? now : QDateTime::fromString(o.value("to").toString(), Qt::ISODate);
        if (!from.isValid() || to < start) continue;
        out << QVariantMap{{"what", what}, {"whatLabel", what == QLatin1String("camera") ? tr("camera") : tr("microphone")}, {"app", o.value("app").toString()},
                           {"from", std::clamp(start.secsTo(from) / span, 0.0, 1.0)}, {"to", std::clamp(start.secsTo(to) / span, 0.0, 1.0)},
                           {"span", from.toString(QStringLiteral("HH:mm")) + QStringLiteral("–") + (o.value("to").toString().isEmpty() ? tr("now") : to.toString(QStringLiteral("HH:mm")))}};
    }
    return out;
}

void CameraGuard::muteMicrophones()
{
    QProcess::startDetached(QStringLiteral("wpctl"), {QStringLiteral("set-mute"), QStringLiteral("@DEFAULT_AUDIO_SOURCE@"), QStringLiteral("1")});
}
