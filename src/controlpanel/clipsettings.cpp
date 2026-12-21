#include "clipsettings.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <algorithm>

namespace {
const char *kShell = "org.zirah.Shell";
const char *kPath = "/org/zirah/Shell/Clipboard";
const char *kIface = "org.zirah.Shell.Clipboard";
}

ClipSettings::ClipSettings(QObject *parent) : QObject(parent)
{
    QDBusConnection::sessionBus().connect(QString::fromLatin1(kShell), QString::fromLatin1(kPath), QString::fromLatin1(kIface),
                                          QStringLiteral("Changed"), this, SLOT(shellChanged()));
    refresh();
}

void ClipSettings::refresh()
{
    // Pictures of this page (ZIRAH_CLIP_SAMPLE=1): made-up counts
    if (!qEnvironmentVariableIsEmpty("ZIRAH_CLIP_SAMPLE")) {
        m_ready = true;
        m_count = 8;
        m_pinned = 3;
        m_today.clear();
        for (int m : {545, 560, 600, 640, 700, 735, 760, 800}) m_today.append(QVariantMap{{"minute", m}, {"gone", m < 560}});
        m_recent.clear();
        for (const char *e : {"👍", "❤️", "😂", "🎉", "🙏", "😊"}) m_recent.append(QVariantMap{{"e", QString::fromUtf8(e)}, {"n", QString()}});
        emit changed();
        return;
    }
    const QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kShell), QString::fromLatin1(kPath),
                                                          QString::fromLatin1(kIface), QStringLiteral("State"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, 3000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        QDBusPendingReply<QString> r = *w;
        m_ready = !r.isError();
        if (m_ready) {
            const QJsonObject o = QJsonDocument::fromJson(r.value().toUtf8()).object();
            m_count = o.value(QStringLiteral("count")).toInt();
            m_pinned = o.value(QStringLiteral("pinned")).toInt();
            m_today = o.value(QStringLiteral("today")).toArray().toVariantList();
            m_recent = o.value(QStringLiteral("recentEmoji")).toArray().toVariantList();
        }
        emit changed();
    });
}

void ClipSettings::call(const char *method)
{
    const QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kShell), QString::fromLatin1(kPath),
                                                          QString::fromLatin1(kIface), QString::fromLatin1(method));
    QDBusConnection::sessionBus().asyncCall(m, 3000);
}

void ClipSettings::clear() { call("Clear"); }
void ClipSettings::clearPins() { call("ClearPins"); }
void ClipSettings::clearRecentEmoji() { call("ClearRecentEmoji"); }

QVariantList ClipSettings::appChoices() const
{
    QVariantList out;
    QStringList seen;
    const QStringList dirs = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    for (const QString &dir : dirs) {
        for (const QString &file : QDir(dir).entryList({QStringLiteral("*.desktop")}, QDir::Files)) {
            const QString id = file.chopped(8);
            if (seen.contains(id)) continue;
            QSettings d(QDir(dir).filePath(file), QSettings::IniFormat);
            d.beginGroup(QStringLiteral("Desktop Entry"));
            if (d.value(QStringLiteral("NoDisplay")).toString() == QLatin1String("true") || d.value(QStringLiteral("Type")).toString() != QLatin1String("Application")) continue;
            const QString name = d.value(QStringLiteral("Name")).toString();
            if (name.isEmpty()) continue;
            seen.append(id);
            out.append(QVariantMap{{"value", id}, {"label", name}});
        }
    }
    std::sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(QStringLiteral("label")).toString().localeAwareCompare(b.toMap().value(QStringLiteral("label")).toString()) < 0;
    });
    return out;
}

QString ClipSettings::appName(const QString &id) const
{
    for (const QVariant &v : appChoices())
        if (v.toMap().value(QStringLiteral("value")).toString() == id) return v.toMap().value(QStringLiteral("label")).toString();
    return id;
}
