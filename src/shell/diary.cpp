#include "diary.h"

#include "apps.h"
#include "shell.h"
#include "warnings.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QQmlEngine>
#include <QSaveFile>

namespace
{
LockerDiary *s_instance = nullptr;
constexpr int kAfterClosing = 20 * 1000;   // an app opened again at once: no way back in between
const QString kTool = QStringLiteral("/usr/bin/zirah-diary");

bool sample() { return qEnvironmentVariableIntValue("ZIRAH_DIARY_SAMPLE") > 0; }

QString offersPath()
{
    return qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + QStringLiteral("/.local/state")) + QStringLiteral("/zirah/diary-offers.json");
}
QJsonObject offersMade()
{
    QFile f(offersPath());
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.read(1 << 20)).object() : QJsonObject();
}

// The locker an app lives in: several apps of one box share it
QString lockerOf(const QString &key) { return key.startsWith(QLatin1String("box:")) ? key.section(u':', 0, 1) : key; }
}

LockerDiary::LockerDiary(QObject *parent) : QObject(parent)
{
    s_instance = this;
    ShellController *shell = ShellController::instance();
    if (!shell) return;
    connect(shell, &ShellController::appsChanged, this, [this] { m_keys.clear(); });
    if (sample()) {
        if (picture() == QLatin1String("offer")) QTimer::singleShot(1500, this, [this] { lookForOffer(QStringLiteral("box:debian-apps:zirah-box-debian-apps-orbit"), QString()); });
        return;
    }
    connect(shell, &ShellController::windowsChanged, this, &LockerDiary::windowsMoved);
    QTimer::singleShot(2000, this, &LockerDiary::windowsMoved);
}

LockerDiary *LockerDiary::instance() { return s_instance; }

LockerDiary *LockerDiary::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance) new LockerDiary(ShellController::instance());
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

QString LockerDiary::picture() const { return sample() ? qEnvironmentVariable("ZIRAH_DIARY_SAMPLE_OPEN") : QString(); }

QString LockerDiary::keyFor(const QString &appId) const
{
    if (appId.isEmpty()) return {};
    if (picture() == QLatin1String("menu")) return QStringLiteral("windows:tinytasks-1a2b");
    if (const auto it = m_keys.constFind(appId); it != m_keys.constEnd()) return *it;
    ShellController *shell = ShellController::instance();
    const QVariantMap app = shell ? shell->app(appId) : QVariantMap();
    const QString id = app.value(QStringLiteral("id")).toString(), path = app.value(QStringLiteral("path")).toString();
    QString key;
    if (const QString w = app.value(QStringLiteral("windowsApp")).toString(); !w.isEmpty()) key = QStringLiteral("windows:") + w;
    else if (const QString box = app.value(QStringLiteral("box")).toString(); !box.isEmpty()) key = QStringLiteral("box:") + box + u':' + id;
    else if (path.contains(QLatin1String("/flatpak/exports/share/applications/"))) {
        // The app's id, not its entry's: one app can have several
        QFile f(path);
        if (f.open(QIODevice::ReadOnly))
            for (const QByteArray &line : f.read(256 << 10).split('\n'))
                if (line.startsWith("X-Flatpak=")) {
                    key = QStringLiteral("flatpak:") + QString::fromUtf8(line.mid(10)).trimmed();
                    break;
                }
    }
    m_keys.insert(appId, key);
    return key;
}

void LockerDiary::say(const QJsonObject &what) const
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Diary1"), QStringLiteral("/org/zirah/Diary"), QStringLiteral("org.zirah.Diary1"), QStringLiteral("Report"));
    m << QString::fromUtf8(QJsonDocument(what).toJson(QJsonDocument::Compact));
    QDBusConnection::systemBus().send(m);   // (a Zirah without the service: nobody to tell)
}

void LockerDiary::windowsMoved()
{
    ShellController *shell = ShellController::instance();
    QHash<QString, QString> now;
    for (const QVariant &v : shell->windows()) {
        const QString app = v.toMap().value(QStringLiteral("app")).toString(), key = keyFor(app);
        if (!key.isEmpty()) now.insert(key, app);
    }
    for (auto it = now.constBegin(); it != now.constEnd(); ++it)
        if (!m_open.contains(it.key())) {
            const QVariantMap app = shell->app(it.value());
            say({{"type", "open"}, {"key", it.key()}, {"name", app.value(QStringLiteral("name")).toString()}, {"icon", app.value(QStringLiteral("icon")).toString()}});
        }
    const QStringList before = m_open.keys();
    m_open = now;
    for (const QString &key : before)
        if (!now.contains(key)) {
            say({{"type", "closed"}, {"key", key}});
            settleSoon(key);
        }
}

// The day's way back, once its locker has been closed for a moment
void LockerDiary::settleSoon(const QString &key)
{
    const QString locker = lockerOf(key);
    if (m_waiting.contains(locker)) return;
    m_waiting.insert(locker);
    QTimer::singleShot(kAfterClosing, this, [this, key, locker] {
        m_waiting.remove(locker);
        for (auto it = m_open.constBegin(); it != m_open.constEnd(); ++it)
            if (lockerOf(it.key()) == locker) return;   // it will close again
        if (!ShellController::instance()->powerStage().isEmpty()) return;   // (the next sign-in makes it up)
        QProcess::startDetached(QStringLiteral("/usr/bin/systemd-run"), {QStringLiteral("--user"), QStringLiteral("--quiet"), QStringLiteral("--collect"), QStringLiteral("--slice=background.slice"),
                                                                         QStringLiteral("--property=Nice=15"), QStringLiteral("--property=IOSchedulingClass=idle"), kTool, QStringLiteral("settle"), key});
    });
}

void LockerDiary::used(const QString &what, const QString &appName, const QDateTime &from, const QDateTime &to)
{
    if ((what != QLatin1String("mic") && what != QLatin1String("camera")) || !from.isValid() || !to.isValid()) return;
    // By the name people know it by, which is all the sound system says. Two
    // apps by one name: the one that's open, or neither
    QString key, icon;
    int n = 0;
    for (const QVariant &v : ShellController::instance()->apps()) {
        const QVariantMap app = v.toMap();
        if (app.value(QStringLiteral("name")).toString() != appName) continue;
        const QString k = keyFor(app.value(QStringLiteral("id")).toString());
        if (++n > 1 && !m_open.contains(k)) continue;
        if (n > 1 && m_open.contains(key)) return;
        key = k;
        icon = app.value(QStringLiteral("icon")).toString();
    }
    if (key.isEmpty() || (n > 1 && !m_open.contains(key))) return;
    say({{"type", "device"}, {"key", key}, {"name", appName}, {"icon", icon}, {"what", what}, {"from", from.toSecsSinceEpoch()}, {"to", to.toSecsSinceEpoch()}});
}

// (whose process that is, the service finds out: it may be deep in a locker)
void LockerDiary::asked(qint64 pid, const QString &action, const QString &words, bool said)
{
    if (pid > 1) say({{"type", "password"}, {"pid", pid}, {"what", action}, {"words", words.left(400)}, {"said", said}});
}

// ---- Closed by itself -------------------------------------------------------------

void LockerDiary::stopped(const QString &appId)
{
    const QString key = keyFor(appId);
    if (key.isEmpty()) return;
    const QVariantMap app = ShellController::instance()->app(appId);
    say({{"type", "crash"}, {"key", key}, {"name", app.value(QStringLiteral("name")).toString()}, {"icon", app.value(QStringLiteral("icon")).toString()}});
    QTimer::singleShot(2500, this, [this, key, appId] { lookForOffer(key, appId); });
}

void LockerDiary::fellOver(const QString &key)
{
    if (!key.startsWith(QLatin1String("windows:")) || sample()) return;
    for (const QVariant &v : ShellController::instance()->apps()) {
        const QString appId = v.toMap().value(QStringLiteral("id")).toString();
        if (keyFor(appId) != key) continue;
        // One that falls over before it shows a window never "closes", and still gets its way back of the day
        if (!m_open.contains(key)) settleSoon(key);
        QTimer::singleShot(1500, this, [this, key, appId] { lookForOffer(key, appId); });
        return;
    }
}

void LockerDiary::askTool(const QStringList &args, std::function<void(const QJsonObject &)> then)
{
    auto *p = new QProcess(this);
    const auto over = [p, then] {
        then(QJsonDocument::fromJson(p->readAllStandardOutput().trimmed().split('\n').last()).object());
        p->deleteLater();
    };
    connect(p, &QProcess::finished, this, over);
    connect(p, &QProcess::errorOccurred, this, [p, then](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        then({});
        p->deleteLater();
    });
    p->start(kTool, args);
}

void LockerDiary::lookForOffer(const QString &key, const QString &appId)
{
    if (!m_offer.isEmpty()) return;
    askTool({QStringLiteral("week")}, [this, key, appId](const QJsonObject &week) {
        QJsonObject found;
        for (const QJsonValue &v : week.value(QLatin1String("unusual")).toArray())
            if (v[QLatin1String("kind")].toString() == QLatin1String("crashes") && v[QLatin1String("key")].toString() == key && v[QLatin1String("since")].toString() == QLatin1String("update")) found = v.toObject();
        if (found.isEmpty()) return;
        const QString updated = found.value(QLatin1String("update")).toString();
        QVariantList days;
        for (const QJsonValue &a : week.value(QLatin1String("apps")).toArray())
            if (a[QLatin1String("key")].toString() == key)
                for (const QJsonValue &d : a[QLatin1String("days")].toArray())
                    days << QVariantMap{{"day", d[QLatin1String("day")].toString()}, {"used", d[QLatin1String("minutes")].toInt() > 0}, {"crashes", d[QLatin1String("crashes")].toInt()}};
        // On the update's own day only what came after it counts, as in the number above them
        int rest = found.value(QLatin1String("n")).toInt(), at = -1;
        for (int i = 0; i < days.size(); ++i) {
            const QVariantMap d = days.at(i).toMap();
            if (d.value(QStringLiteral("day")).toString() == updated) at = i;
            else if (at >= 0) rest -= d.value(QStringLiteral("crashes")).toInt();
        }
        if (at >= 0) {
            QVariantMap d = days.at(at).toMap();
            d.insert(QStringLiteral("crashes"), std::max(0, rest));
            days[at] = d;
        }
        askTool({QStringLiteral("ways"), key}, [this, key, appId, found, days, updated](const QJsonObject &ways) {
            QJsonObject way;
            for (const QJsonValue &v : ways.value(QLatin1String("ways")).toArray())
                if (v[QLatin1String("why")].toString() == QLatin1String("update")) way = v.toObject();   // the last one
            const QString id = way.value(QLatin1String("id")).toString();
            if (id.isEmpty() || (!sample() && offersMade().value(key).toString() == id) || !m_offer.isEmpty()) return;
            m_offer = {{"key", key}, {"name", found.value(QLatin1String("name")).toString()}, {"icon", ways.value(QLatin1String("icon")).toString()}, {"appId", appId},
                       {"n", found.value(QLatin1String("n")).toInt()}, {"way", id}, {"day", updated.isEmpty() ? way.value(QLatin1String("day")).toString() : updated},
                       {"today", updated == QDate::currentDate().toString(Qt::ISODate)},
                       {"from", ways.value(QLatin1String("version")).toString()}, {"to", way.value(QLatin1String("version")).toString()}, {"days", days}};
            // It says the same and more than "X stopped. That's the third time"
            if (Warnings *w = Warnings::instance()) w->dismiss(QStringLiteral("stopped:") + appId);
            emit offerChanged();
        });
    });
}

void LockerDiary::answerOffer(bool yes)
{
    if (m_offer.isEmpty()) return;
    const QString key = m_offer.value(QStringLiteral("key")).toString(), way = m_offer.value(QStringLiteral("way")).toString();
    m_offer.clear();
    emit offerChanged();
    if (!sample()) {
        // Once: asked again only when there's another update to go back from
        QJsonObject made = offersMade();
        made.insert(key, way);
        QDir().mkpath(QFileInfo(offersPath()).path());
        QSaveFile f(offersPath());
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(made).toJson(QJsonDocument::Compact));
            f.commit();
        }
    }
    // With that day picked: what goes back, what stays, and the button
    if (yes) ShellController::instance()->openSettingsPage(QStringLiteral("security/diary/") + key + QStringLiteral("/back/") + way);
}

// ---- The dock's menu ------------------------------------------------------------------

void LockerDiary::look(const QString &appId)
{
    const QString key = keyFor(appId);
    m_looking = key;
    if (!m_today.isEmpty()) {
        m_today.clear();
        emit todayChanged();
    }
    if (key.isEmpty()) return;
    askTool({QStringLiteral("show"), key}, [this, key](const QJsonObject &o) {
        if (m_looking != key || o.value(QLatin1String("key")).toString() != key) return;
        const auto seconds = [&o](const char *what) {
            int n = 0;
            for (const QJsonValue &v : o.value(QLatin1String(what)).toArray()) n += v[1].toInt() - v[0].toInt();
            return n;
        };
        int sites = 0;
        for (const QJsonValue &v : o.value(QLatin1String("sites")).toArray()) sites += v[QLatin1String("n")].toInt() > v[QLatin1String("stopped")].toInt() ? 1 : 0;
        m_today = {{"key", key}, {"files", int(o.value(QLatin1String("files")).toArray().size()) + o.value(QLatin1String("moreFiles")).toInt()}, {"sites", sites}, {"mic", seconds("mic")}, {"camera", seconds("camera")},
                   {"passwords", int(o.value(QLatin1String("passwords")).toArray().size())}};
        emit todayChanged();
    });
}

void LockerDiary::openPage(const QString &appId, const QString &part)
{
    const QString key = keyFor(appId);
    if (!key.isEmpty()) ShellController::instance()->openSettingsPage(QStringLiteral("security/diary/") + key + (part.isEmpty() ? QString() : u'/' + part));
}

void LockerDiary::openMayUse(const QString &appId)
{
    const QString key = keyFor(appId);
    if (key.startsWith(QLatin1String("windows:"))) ShellController::instance()->openSettingsPage(QStringLiteral("software/windows/") + key.mid(8));
    else if (key.startsWith(QLatin1String("flatpak:"))) QProcess::startDetached(QStringLiteral("/usr/bin/zirah-store"), {QStringLiteral("--app"), key.mid(8)});
    else if (key.startsWith(QLatin1String("box:"))) QProcess::startDetached(QStringLiteral("/usr/bin/zirah-lockers"), {key.section(u':', 1, 1)});
}
