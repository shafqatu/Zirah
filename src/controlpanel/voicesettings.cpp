// SPDX-License-Identifier: GPL-3.0-or-later
#include "voicesettings.h"
#include "passwordwait.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThread>

namespace {

const char *kList = "/usr/share/zirah/read/voices.json";
const char *kVoices = "/var/lib/zirah-read";
const char *kSystemd = "org.freedesktop.systemd1";
const char *kSystemdPath = "/org/freedesktop/systemd1";
const char *kManager = "org.freedesktop.systemd1.Manager";

QString choicesPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/read-voices.json");
}

QJsonObject choices()
{
    QFile f(choicesPath());
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

QString unitFor(const char *kind, const QString &id)
{
    return QStringLiteral("zirah-read-%1@%2.service").arg(QLatin1String(kind), id);
}

QVariant unitProperty(const QString &path, const char *iface, const char *name)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kSystemd), path, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                    QStringLiteral("Get"));
    m.setArguments({QString::fromLatin1(iface), QString::fromLatin1(name)});
    const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 2000);
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return {};
    return r.arguments().first().value<QDBusVariant>().variant();
}

QString unitPath(const QString &unit)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kSystemd), QString::fromLatin1(kSystemdPath),
                                                    QString::fromLatin1(kManager), QStringLiteral("GetUnit"));
    m.setArguments({unit});
    const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 1000);
    return r.type() == QDBusMessage::ReplyMessage ? r.arguments().value(0).value<QDBusObjectPath>().path() : QString();
}

bool here(const QVariantMap &v)
{
    const QString base = QString::fromLatin1(kVoices) + QLatin1Char('/') + v.value(QStringLiteral("id")).toString() + QStringLiteral(".onnx");
    return QFileInfo(base).size() == qint64(v.value(QStringLiteral("bytes")).toDouble())
           && QFileInfo(base + QStringLiteral(".json")).size() == qint64(v.value(QStringLiteral("configBytes")).toDouble());
}

QString nameOf(const QString &code)
{
    const QLocale l(code == QLatin1String("fil") ? QStringLiteral("fil_PH") : code);
    QString n = l.nativeLanguageName();
    if (code == QLatin1String("pt_BR")) n += QStringLiteral(" (") + l.nativeTerritoryName() + QLatin1Char(')');
    // (Qt names "en" after its first country, "American English": every English is English here)
    if (code == QLatin1String("en")) n = QStringLiteral("English");
    if (n.isEmpty()) n = code;
    return n.left(1).toUpper() + n.mid(1);
}

// Zirah's language for a locale, as the shell's read aloud has it
QString zirahCode(const QString &code)
{
    if (code == QLatin1String("pt_BR") || code == QLatin1String("zh_CN")) return code;
    QString first = code.section(QLatin1Char('_'), 0, 0).section(QLatin1Char('.'), 0, 0);
    if (first == QLatin1String("no") || first == QLatin1String("nn")) first = QStringLiteral("nb");
    if (first == QLatin1String("zh")) return QStringLiteral("zh_CN");
    if (first == QLatin1String("tl")) first = QStringLiteral("fil");
    return first;
}

void shellCall(const QString &path, const QString &iface, const QString &method, const QVariantList &args)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), path, iface, method);
    m.setArguments(args);
    QDBusConnection::sessionBus().asyncCall(m);
}

}   // namespace

VoiceSettings::VoiceSettings(QObject *parent) : QObject(parent)
{
    QFile f(QString::fromLatin1(kList));
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        m_voices = o.value(QLatin1String("voices")).toArray().toVariantList();
        m_espeak = o.value(QLatin1String("espeak")).toObject().toVariantMap();
        m_samples = o.value(QLatin1String("samples")).toObject().toVariantMap();
        for (const QJsonValue &v : o.value(QLatin1String("soon")).toArray()) m_soon << v.toString();
    }
    m_poll.setInterval(700);
    connect(&m_poll, &QTimer::timeout, this, &VoiceSettings::poll);
    // A download that was going before Control Panel opened
    for (const QVariant &v : std::as_const(m_voices)) {
        const QString id = v.toMap().value(QStringLiteral("id")).toString();
        const QString path = unitPath(unitFor("fetch", id));
        if (!path.isEmpty() && unitProperty(path, "org.freedesktop.systemd1.Unit", "ActiveState").toString() == QLatin1String("activating"))
            m_fetching.insert(id);
    }
    if (!m_fetching.isEmpty()) m_poll.start();
}

int VoiceSettings::cores() const { return QThread::idealThreadCount(); }

double VoiceSettings::memoryGB() const
{
    QFile f(QStringLiteral("/proc/meminfo"));
    if (!f.open(QIODevice::ReadOnly)) return 0;
    for (const QByteArray &line : f.readAll().split('\n'))
        if (line.startsWith("MemTotal:")) return line.mid(9).trimmed().split(' ').value(0).toDouble() / 1048576.0;
    return 0;
}

QVariantList VoiceSettings::rows(const QStringList &languages) const
{
    QVariantList out;
    QStringList seen;
    const QJsonObject chosen = choices();
    for (const QString &raw : languages) {
        const QString lang = zirahCode(raw);
        if (lang.isEmpty() || seen.contains(lang)) continue;
        seen << lang;
        QVariantList voices;
        QString first;
        for (const QVariant &x : m_voices) {
            QVariantMap v = x.toMap();
            if (v.value(QStringLiteral("language")).toString() != lang) continue;
            const QString id = v.value(QStringLiteral("id")).toString();
            const qint64 bytes = qint64(v.value(QStringLiteral("bytes")).toDouble() + v.value(QStringLiteral("configBytes")).toDouble());
            const bool present = here(v);
            if (present && first.isEmpty()) first = id;
            voices << QVariantMap{{"id", id}, {"name", v.value(QStringLiteral("name"))}, {"gender", v.value(QStringLiteral("gender"))},
                                  {"region", v.value(QStringLiteral("region"))}, {"mb", int((bytes + 999999) / 1000000)},
                                  {"licence", v.value(QStringLiteral("licence"))}, {"data", v.value(QStringLiteral("data"))},
                                  {"base", v.value(QStringLiteral("base"))}, {"present", present},
                                  {"fetching", m_fetching.contains(id)}, {"progress", m_progress.value(id, 0)},
                                  {"waiting", m_waiting.contains(id)}, {"error", m_errors.value(id)}};
        }
        const QString robotic = m_espeak.value(lang).toString();
        // The one it reads with: the person's pick if it's here, else the first natural one here, else eSpeak NG's
        QString use = chosen.value(lang).toString();
        bool ok = false;
        for (const QVariant &v : std::as_const(voices))
            if (v.toMap().value(QStringLiteral("id")).toString() == use && v.toMap().value(QStringLiteral("present")).toBool()) ok = true;
        if (use == QStringLiteral("espeak:") + robotic && !robotic.isEmpty()) ok = true;
        if (!ok) use = !first.isEmpty() ? first : robotic.isEmpty() ? QString() : QStringLiteral("espeak:") + robotic;
        out << QVariantMap{{"language", lang}, {"name", nameOf(lang)}, {"sample", m_samples.value(lang)},
                           {"voices", voices}, {"chosen", use}, {"robotic", robotic}, {"soon", m_soon.contains(lang)}};
    }
    return out;
}

void VoiceSettings::refresh() { bump(); }

void VoiceSettings::fetch(const QString &id)
{
    if (m_fetching.contains(id)) return;
    m_errors.remove(id);
    m_progress[id] = 0;
    m_fetching.insert(id);
    bump();
    QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kSystemd), QString::fromLatin1(kSystemdPath), QString::fromLatin1(kManager),
                                                    QStringLiteral("StartUnit"));
    m.setArguments({unitFor("fetch", id), QStringLiteral("replace")});
    m.setInteractiveAuthorizationAllowed(true);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, id] {
        w->deleteLater();
        QDBusPendingReply<QDBusObjectPath> r = *w;
        if (r.isError()) {
            m_fetching.remove(id);
            m_errors[id] = r.error().name() == QLatin1String("org.freedesktop.DBus.Error.AccessDenied")
                               ? tr("Downloading a voice needs someone at this computer.") : r.error().message();
            bump();
            return;
        }
        m_poll.start();
    });
}

void VoiceSettings::cancel(const QString &id)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kSystemd), QString::fromLatin1(kSystemdPath), QString::fromLatin1(kManager),
                                                    QStringLiteral("StopUnit"));
    m.setArguments({unitFor("fetch", id), QStringLiteral("replace")});
    m.setInteractiveAuthorizationAllowed(true);
    QDBusConnection::systemBus().asyncCall(m);
}

void VoiceSettings::remove(const QString &id)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kSystemd), QString::fromLatin1(kSystemdPath), QString::fromLatin1(kManager),
                                                    QStringLiteral("StartUnit"));
    m.setArguments({unitFor("remove", id), QStringLiteral("replace")});
    m.setInteractiveAuthorizationAllowed(true);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        QDBusPendingReply<QDBusObjectPath> r = *w;
        if (r.isError()) {
            emit message(r.error().name() == QLatin1String("org.freedesktop.DBus.Error.AccessDenied") || r.error().message().contains(QLatin1String("uthoriz"))
                             ? tr("Removing a voice needs an administrator’s password.") : r.error().message());
            return;
        }
        QTimer::singleShot(800, this, [this] { bump(); });
    });
}

void VoiceSettings::choose(const QString &language, const QString &id)
{
    QJsonObject c = choices();
    c.insert(language, id);
    QDir().mkpath(QFileInfo(choicesPath()).absolutePath());
    QSaveFile f(choicesPath());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(c).toJson(QJsonDocument::Indented));
        f.commit();
    }
    bump();
}

void VoiceSettings::sample(const QString &id, const QString &language)
{
    shellCall(QStringLiteral("/org/zirah/Shell/ReadAloud"), QStringLiteral("org.zirah.Shell.ReadAloud"), QStringLiteral("Sample"), {id, language});
}

void VoiceSettings::startVoiceTyping()
{
    shellCall(QStringLiteral("/org/zirah/Shell"), QStringLiteral("org.zirah.Shell"), QStringLiteral("InputAction"), {QStringLiteral("voice-typing")});
}

void VoiceSettings::readBack(const QString &text)
{
    if (text.trimmed().isEmpty()) return;
    shellCall(QStringLiteral("/org/zirah/Shell/ReadAloud"), QStringLiteral("org.zirah.Shell.ReadAloud"), QStringLiteral("Read"), {text.left(20000), 0});
}

// How each download is going: the unit's status while it runs; once it has
// gone, the files say whether it worked
void VoiceSettings::poll()
{
    const QSet<QString> fetching = m_fetching;
    for (const QString &id : fetching) {
        QString state, status;
        if (const QString path = unitPath(unitFor("fetch", id)); !path.isEmpty()) {
            state = unitProperty(path, "org.freedesktop.systemd1.Unit", "ActiveState").toString();
            status = unitProperty(path, "org.freedesktop.systemd1.Service", "StatusText").toString();
        }
        bool ok = false;
        const int pct = status.toInt(&ok);
        if (ok) m_progress[id] = pct;
        if (status == QLatin1String("waiting")) m_waiting.insert(id); else m_waiting.remove(id);
        if (state == QLatin1String("activating") || state == QLatin1String("deactivating")) continue;
        m_fetching.remove(id);
        m_waiting.remove(id);
        bool present = false;
        for (const QVariant &v : std::as_const(m_voices))
            if (v.toMap().value(QStringLiteral("id")).toString() == id) present = here(v.toMap());
        if (!present)
            m_errors[id] = status.startsWith(QLatin1String("failed: ")) ? tr("The download didn’t finish: %1.").arg(status.mid(8))
                                                                      : tr("The download didn’t finish. Check the network and try again.");
    }
    if (m_fetching.isEmpty()) m_poll.stop();
    bump();
}
