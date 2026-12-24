#include "greeteralarm.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QStandardPaths>

#include <algorithm>

namespace
{
QString wakeSocket() { return qEnvironmentVariable("ZIRAH_WAKE_SOCKET", QStringLiteral("/run/zirah-wake.socket")); }
}

// Before the members go: a helper still running is killed as its QProcess is
// destroyed, and its "finished" would run our handler on members already freed
// (the fault that stopped Notes on quit, there through a socket; 25 Dec 2026)
GreeterAlarm::~GreeterAlarm()
{
    m_player.disconnect();
    if (m_player.state() != QProcess::NotRunning) {
        m_player.kill();
        m_player.waitForFinished(1000);
    }
}

GreeterAlarm::GreeterAlarm(QObject *parent) : QObject(parent)
{
    m_poll.setInterval(15 * 1000);
    connect(&m_poll, &QTimer::timeout, this, &GreeterAlarm::ask);
    m_poll.start();
    // The sound again while it rings, louder over the first half minute
    connect(&m_player, &QProcess::finished, this, [this] {
        if (!m_due.isEmpty()) QTimer::singleShot(300, this, &GreeterAlarm::play);
    });
    // Pictures: ZIRAH_GREETER_ALARM=1 shows a made-up alarm
    if (!qEnvironmentVariableIsEmpty("ZIRAH_GREETER_ALARM")) {
        m_due = {{"key", "1000:0"}, {"at", double(QDateTime(QDate::currentDate(), QTime(7, 0)).toSecsSinceEpoch())}, {"ring", 600}, {"sound", "harbour-bell"}};
        m_poll.stop();
        return;
    }
    QTimer::singleShot(2000, this, &GreeterAlarm::ask);
}

GreeterAlarm *GreeterAlarm::create(QQmlEngine *, QJSEngine *)
{
    static GreeterAlarm *s = new GreeterAlarm(qApp);
    QJSEngine::setObjectOwnership(s, QJSEngine::CppOwnership);
    return s;
}

void GreeterAlarm::ask() { send(R"({"op":"due"})" "\n", false); }

void GreeterAlarm::send(const QByteArray &line, bool thenAsk)
{
    auto *s = new QLocalSocket(this);
    auto *buf = new QByteArray;
    connect(s, &QObject::destroyed, this, [buf] { delete buf; });
    connect(s, &QLocalSocket::connected, s, [s, line] { s->write(line); });
    connect(s, &QLocalSocket::readyRead, this, [this, s, buf, thenAsk] {
        *buf += s->readAll();
        const int nl = buf->indexOf('\n');
        if (nl < 0) return;
        const QJsonObject a = QJsonDocument::fromJson(buf->left(nl)).object();
        s->disconnectFromServer();
        s->deleteLater();
        if (thenAsk) { ask(); return; }
        const QJsonArray due = a.value("due").toArray();
        const QVariantMap was = m_due;
        m_due = due.isEmpty() ? QVariantMap() : due.first().toObject().toVariantMap();
        if (m_due.value("key") != was.value("key")) {
            m_since = QDateTime::currentMSecsSinceEpoch();
            if (!m_due.isEmpty()) { m_poll.setInterval(5000); play(); }
            else { m_poll.setInterval(15000); m_player.terminate(); }
            emit changed();
        }
    });
    connect(s, &QLocalSocket::errorOccurred, s, [s](QLocalSocket::LocalSocketError) { s->deleteLater(); });
    s->connectToServer(wakeSocket());
}

void GreeterAlarm::play()
{
    if (m_due.isEmpty() || m_player.state() != QProcess::NotRunning) return;
    const QString player = QStandardPaths::findExecutable(QStringLiteral("pw-play"));
    QString file = QStringLiteral("/usr/share/sounds/zirah/alarms/%1.oga").arg(m_due.value("sound").toString());
    if (!QFileInfo::exists(file)) file = QStringLiteral("/usr/share/sounds/zirah/alarms/harbour-bell.oga");
    if (player.isEmpty() || !QFileInfo::exists(file)) return;
    const double t = (QDateTime::currentMSecsSinceEpoch() - m_since) / 1000.0;
    const double level = 0.8 * (0.25 + 0.75 * std::min(1.0, t / 30.0));
    m_player.start(player, {QStringLiteral("--media-role"), QStringLiteral("Alarm"), QStringLiteral("--volume"), QString::number(level * level, 'f', 3), file});
}

void GreeterAlarm::snooze()
{
    if (m_due.isEmpty()) return;
    const QByteArray line = QJsonDocument(QJsonObject{{"op", "snooze"}, {"key", m_due.value("key").toString()}, {"minutes", 9}}).toJson(QJsonDocument::Compact) + '\n';
    m_due.clear(); m_player.terminate(); emit changed();
    send(line, true);
}

void GreeterAlarm::stop()
{
    if (m_due.isEmpty()) return;
    const QByteArray line = QJsonDocument(QJsonObject{{"op", "stop"}, {"key", m_due.value("key").toString()}}).toJson(QJsonDocument::Compact) + '\n';
    m_due.clear(); m_player.terminate(); emit changed();
    send(line, true);
}
