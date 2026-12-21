#include "privacycenter.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

namespace {
const QString kCameraOff = QStringLiteral("/etc/modprobe.d/zirah-camera-off.conf");
QString stateDir() { return qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + QStringLiteral("/.local/state")) + QStringLiteral("/zirah"); }
QString logPath() { return stateDir() + QStringLiteral("/privacy-log.json"); }
QString recentPath() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/recently-used.xbel"); }
QString gtkSettings(int major) { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/gtk-%1.0/settings.ini").arg(major); }

QString whenWords(const QDateTime &t)
{
    const QDate d = t.date(), today = QDate::currentDate();
    const QString time = t.toString(QStringLiteral("HH:mm"));
    if (d == today) return QObject::tr("today %1").arg(time);
    if (d == today.addDays(-1)) return QObject::tr("yesterday %1").arg(time);
    return QLocale().toString(d, QStringLiteral("ddd d MMM")) + " " + time;
}
}

PrivacyCenter::PrivacyCenter(QObject *parent) : QObject(parent)
{
    QDir().mkpath(stateDir());
    m_watcher.addPath(stateDir());
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &PrivacyCenter::refresh);
    // "Still going" grows with the clock, while the page is open (watching)
    m_tick.setInterval(60000);
    connect(&m_tick, &QTimer::timeout, this, &PrivacyCenter::refresh);
    refresh();
}

void PrivacyCenter::setWatching(bool on)
{
    if (on == m_tick.isActive()) return;
    if (on) {
        if (m_stale) refresh();   // the clock has moved on since the page was last open
        m_tick.start();
    } else {
        m_tick.stop();
        m_stale = true;
    }
    emit watchingChanged();
}

bool PrivacyCenter::cameraOn() const { return !QFileInfo::exists(kCameraOff); }

void PrivacyCenter::setCamera(bool on)
{
    if (m_busy) return;
    m_busy = true;
    m_error.clear();
    emit changed();
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus st) {
        m_busy = false;
        const QString out = QString::fromUtf8(p->readAllStandardError()).trimmed();
        if (st != QProcess::NormalExit || code != 0) m_error = code == 126 || code == 127 ? tr("Not allowed to change the camera.") : (out.isEmpty() ? tr("The camera couldn’t be changed.") : out.section('\n', -1));
        else if (!out.isEmpty()) m_error = out.section('\n', -1);   // said why it waits (an app has it open)
        p->deleteLater();
        emit changed();
    });
    p->start(QStringLiteral("pkexec"), {QStringLiteral("/usr/libexec/zirah/zirah-settings-helper"), QStringLiteral("camera"), on ? QStringLiteral("on") : QStringLiteral("off")});
}

void PrivacyCenter::refresh()
{
    QFile f(logPath());
    QJsonArray log;
    if (f.open(QIODevice::ReadOnly)) log = QJsonDocument::fromJson(f.read(4 << 20)).array();
    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime dayStart(QDate::currentDate(), QTime(0, 0));
    const QDateTime weekStart = dayStart.addDays(-6);
    QVariantList today;
    QMap<QString, QVariantMap> week;              // "what|app"
    QMap<QString, QDateTime> lastBy;              // what → when
    QMap<QString, QString> lastApp;
    for (const auto &v : std::as_const(log)) {
        const QJsonObject o = v.toObject();
        const QString what = o.value(QLatin1String("what")).toString(), app = o.value(QLatin1String("app")).toString();
        const QDateTime from = QDateTime::fromString(o.value(QLatin1String("from")).toString(), Qt::ISODate);
        const QString toText = o.value(QLatin1String("to")).toString();
        const bool going = toText.isEmpty();
        const QDateTime to = going ? now : QDateTime::fromString(toText, Qt::ISODate);
        if (!from.isValid() || !to.isValid() || to < weekStart) continue;
        const int minutes = qMax(1, int(from.secsTo(to) / 60));
        if (to >= dayStart) {
            const QDateTime a = qMax(from, dayStart);
            today << QVariantMap{{"what", what}, {"app", app}, {"from", dayStart.secsTo(a) / 86400.0}, {"to", dayStart.secsTo(to) / 86400.0},
                                 {"minutes", minutes}, {"now", going}, {"start", a.toString(QStringLiteral("HH:mm"))}};
        }
        QVariantMap &w = week[what + "|" + app];
        w["what"] = what; w["app"] = app;
        w["minutes"] = w.value("minutes").toInt() + minutes;
        w["times"] = w.value("times").toInt() + 1;
        if (!w.contains("lastAt") || w.value("lastAt").toDateTime() < from) { w["lastAt"] = from; w["last"] = whenWords(from); }
        if (!lastBy.contains(what) || lastBy.value(what) < from) { lastBy[what] = from; lastApp[what] = app; }
    }
    QVariantList weekList;
    for (const QVariantMap &w : std::as_const(week)) weekList << w;
    std::sort(weekList.begin(), weekList.end(), [](const QVariant &a, const QVariant &b) { return a.toMap().value("lastAt").toDateTime() > b.toMap().value("lastAt").toDateTime(); });
    m_today = today;
    m_week = weekList;
    m_last.clear();
    for (auto it = lastBy.cbegin(); it != lastBy.cend(); ++it) m_last.insert(it.key(), lastApp.value(it.key()) + ", " + whenWords(it.value()));
    emit changed();
}

bool PrivacyCenter::rememberRecent() const
{
    QSettings gtk(gtkSettings(3), QSettings::IniFormat);
    return gtk.value(QStringLiteral("Settings/gtk-recent-files-enabled"), true).toBool();
}

int PrivacyCenter::recentCount() const
{
    QFile f(recentPath());
    if (!f.open(QIODevice::ReadOnly)) return 0;
    return int(f.readAll().count("<bookmark "));
}

void PrivacyCenter::setRememberRecent(bool on)
{
    // GTK's own settings, which the apps that keep the list follow; kept for
    // 30 days when on
    for (int major : {3, 4}) {
        QDir().mkpath(QFileInfo(gtkSettings(major)).path());
        QSettings gtk(gtkSettings(major), QSettings::IniFormat);
        gtk.setValue(QStringLiteral("Settings/gtk-recent-files-enabled"), on);
        if (major == 3) gtk.setValue(QStringLiteral("Settings/gtk-recent-files-max-age"), on ? 30 : 0);
        gtk.sync();
    }
    if (!on) clearRecent();
    emit changed();
}

void PrivacyCenter::clearRecent()
{
    QFile::remove(recentPath());
    emit changed();
}
