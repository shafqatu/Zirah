#include "castlink.h"

#include "player.h"
#include "queue.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace Audio
{
namespace
{
const QString kService = QStringLiteral("org.zirah.Cast");
const QString kPath = QStringLiteral("/org/zirah/Cast");
const QString kIface = QStringLiteral("org.zirah.Cast");
}

CastLink::CastLink(Player *player, QueueModel *queue, QObject *parent) : QObject(parent), m_player(player), m_queue(queue)
{
    m_poll.setInterval(1000);
    connect(&m_poll, &QTimer::timeout, this, &CastLink::refresh);
    connect(m_queue, &QueueModel::songChanged, this, &CastLink::songChanged);
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.interface()) {
        const QStringList activatable = bus.interface()->activatableServiceNames().value();
        m_available = activatable.contains(kService) || bus.interface()->isServiceRegistered(kService).value();
    }
}

void CastLink::callAsync(const QString &method, const QVariantList &args, std::function<void(const QDBusMessage &)> then)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kIface, method);
    m.setArguments(args);
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(m, 60000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, then] {
        watcher->deleteLater();
        if (then) then(watcher->reply());
    });
}

QVariantList CastLink::soundDevices(const QString &screensJson)
{
    QVariantList out;
    for (const QJsonValue &v : QJsonDocument::fromJson(screensJson.toUtf8()).array()) {
        const QJsonObject s = v.toObject();
        // Google Cast devices all play sound (speakers and groups have no picture); Miracast shows the screen
        if (s.value("kind").toString() != QLatin1String("googlecast")) continue;
        out << QVariantMap{{"id", s.value("id").toString()}, {"name", s.value("name").toString()}, {"model", s.value("model").toString()},
                           {"group", s.value("group").toBool()}, {"speaker", !s.value("video").toBool(true)},
                           {"casting", s.value("casting").toBool()}, {"genuine", s.value("genuine").toString()}};
    }
    return out;
}

QVariantMap CastLink::sessionIn(const QString &statusJson, const QString &session)
{
    for (const QJsonValue &v : QJsonDocument::fromJson(statusJson.toUtf8()).object().value("sessions").toArray())
        if (v.toObject().value("id").toString() == session) return v.toObject().toVariantMap();
    return {};
}

void CastLink::look(bool on)
{
    if (!m_available || on == m_looking) return;
    m_looking = on;
    if (!m_connected) {
        m_connected = QDBusConnection::sessionBus().connect(kService, kPath, kIface, QStringLiteral("Changed"), this, SLOT(onChanged()));
    }
    callAsync(QStringLiteral("Look"), {on});
    if (on) refresh();
}

void CastLink::onChanged() { refresh(); }

void CastLink::refresh()
{
    if (m_looking)
        callAsync(QStringLiteral("Screens"), {}, [this](const QDBusMessage &r) {
            if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return;
            const QVariantList list = soundDevices(r.arguments().first().toString());
            if (list != m_devices) {
                m_devices = list;
                emit devicesChanged();
            }
        });
    if (!m_session.isEmpty())
        callAsync(QStringLiteral("Status"), {}, [this](const QDBusMessage &r) {
            if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) readStatus(r.arguments().first().toString());
        });
}

void CastLink::castTo(const QString &deviceId, bool trust)
{
    if (!m_available || deviceId.isEmpty() || m_queue->currentPath().isEmpty()) return;
    for (const QVariant &v : std::as_const(m_devices))
        if (v.toMap().value("id").toString() == deviceId) m_deviceName = v.toMap().value("name").toString();
    if (!m_session.isEmpty() && m_deviceId != deviceId) callAsync(QStringLiteral("Stop"), {m_session});
    m_deviceId = deviceId;
    m_trust = trust;
    m_session.clear();
    dismissProblem();
    if (!m_connected)
        m_connected = QDBusConnection::sessionBus().connect(kService, kPath, kIface, QStringLiteral("Changed"), this, SLOT(onChanged()));
    // The music here pauses; the device carries on from the same place
    const double at = m_player->position();
    m_player->setPaused(true);
    castPath(m_queue->currentPath(), at);
}

void CastLink::castPath(const QString &path, double at)
{
    if (path.isEmpty()) {
        end({});
        return;
    }
    m_castPath = path;
    m_phase = QStringLiteral("connecting");
    m_position = at;
    m_positionAt = 0;
    m_duration = m_queue->song(path).length;
    m_paused = false;
    m_sending = true;
    emit stateChanged();
    emit positionChanged();
    callAsync(QStringLiteral("CastFile"), {m_deviceId, path, QVariantMap{{"position", at}, {"autoplay", true}, {"trust", m_trust}}},
              [this, path](const QDBusMessage &r) {
                  m_sending = false;
                  if (path != m_castPath || m_deviceId.isEmpty()) return;   // another song was sent since
                  if (r.type() == QDBusMessage::ErrorMessage) {
                      const bool notProven = r.errorName() == QLatin1String("org.zirah.Cast.Error.NotProven");
                      m_problem = {{"device", m_deviceName}, {"deviceId", m_deviceId}, {"text", r.errorMessage()}, {"notProven", notProven}};
                      emit problemChanged();
                      end({});
                      return;
                  }
                  m_session = r.arguments().value(0).toString();
                  m_poll.start();
                  emit stateChanged();
              });
}

void CastLink::readStatus(const QString &json)
{
    if (m_session.isEmpty() || m_sending) return;
    const QVariantMap s = sessionIn(json, m_session);
    const QString phase = s.value("phase").toString();
    if (s.isEmpty() || phase == QLatin1String("ended")) {
        // Played to its end there: the queue moves on, and the next song goes there too
        const QString why = s.value("why").toString();
        const bool finished = why.contains(QLatin1String("finished")) || (m_duration > 0 && position() >= m_duration - 3);
        m_session.clear();
        if (finished) {
            if (m_queue->repeat() == QLatin1String("one")) {
                castPath(m_castPath, 0);
                return;
            }
            if (m_queue->canGoNext()) {
                m_queue->next();   // songChanged sends it
                return;
            }
        }
        end(finished ? QString() : why);
        return;
    }
    m_phase = phase;
    const QString state = s.value("state").toString();
    m_paused = state == QLatin1String("PAUSED");
    m_position = s.value("position").toDouble();
    m_positionAt = state == QLatin1String("PLAYING") ? QDateTime::currentMSecsSinceEpoch() : 0;
    if (s.value("duration").toDouble() > 0) m_duration = s.value("duration").toDouble();
    m_volume = s.value("volume").toDouble();
    if (s.contains("screenName")) m_deviceName = s.value("screenName").toString();
    emit stateChanged();
    emit positionChanged();
}

double CastLink::position() const
{
    if (m_positionAt <= 0) return m_position;
    return m_position + (QDateTime::currentMSecsSinceEpoch() - m_positionAt) / 1000.0;
}

void CastLink::songChanged()
{
    // Another song while casting (skipped here, or the last one ended there): it goes there
    if (!active() || m_queue->currentPath() == m_castPath) return;
    m_player->setPaused(true);
    if (!m_session.isEmpty()) callAsync(QStringLiteral("Stop"), {m_session});
    m_session.clear();
    castPath(m_queue->currentPath(), 0);
}

void CastLink::end(const QString &why)
{
    const double at = position();
    m_poll.stop();
    m_deviceId.clear();
    m_session.clear();
    m_phase.clear();
    m_castPath.clear();
    if (!why.isEmpty()) {
        m_problem = {{"device", m_deviceName}, {"text", why}, {"notProven", false}};
        emit problemChanged();
    }
    // Here, paused where the device was
    if (at > 0 && m_player->loaded()) m_player->seekTo(at);
    emit stateChanged();
}

void CastLink::stop()
{
    if (!active()) return;
    if (!m_session.isEmpty()) callAsync(QStringLiteral("Stop"), {m_session});
    end({});
}

void CastLink::setPaused(bool on)
{
    if (m_session.isEmpty()) return;
    m_position = position();
    m_positionAt = on ? 0 : QDateTime::currentMSecsSinceEpoch();
    m_paused = on;
    callAsync(on ? QStringLiteral("Pause") : QStringLiteral("Play"), {m_session});
    emit stateChanged();
}

void CastLink::seek(double seconds)
{
    if (m_session.isEmpty()) return;
    m_position = std::max(0.0, seconds);
    if (m_positionAt) m_positionAt = QDateTime::currentMSecsSinceEpoch();
    callAsync(QStringLiteral("Seek"), {m_session, m_position});
    emit positionChanged();
}

void CastLink::setVolume(double level)
{
    if (m_session.isEmpty()) return;
    m_volume = std::clamp(level, 0.0, 1.0);
    callAsync(QStringLiteral("SetVolume"), {m_session, m_volume});
    emit stateChanged();
}

void CastLink::dismissProblem()
{
    if (m_problem.isEmpty()) return;
    m_problem.clear();
    emit problemChanged();
}
}
