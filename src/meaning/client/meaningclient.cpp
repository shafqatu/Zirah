// SPDX-License-Identifier: GPL-3.0-or-later
#include "meaningclient.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QJsonDocument>
#include <QProcess>

namespace
{
const QString kSearch = QStringLiteral("org.zirah.Search"), kSearchPath = QStringLiteral("/org/zirah/Search");
const QString kAi = QStringLiteral("org.zirah.AI"), kAiPath = QStringLiteral("/org/zirah/AI/Meaning"), kAiFace = QStringLiteral("org.zirah.AI.Meaning1");
QVariantMap map(const QString &json) { return QJsonDocument::fromJson(json.toUtf8()).object().toVariantMap(); }
QString text(const QVariantMap &o) { return QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(o)).toJson(QJsonDocument::Compact)); }
}

MeaningClient::MeaningClient(QObject *parent) : QObject(parent)
{
    m_pause.setSingleShot(true);
    connect(&m_pause, &QTimer::timeout, this, [this] { if (m_next) m_next(); });
    m_soon.setSingleShot(true);
    m_soon.setInterval(300);
    connect(&m_soon, &QTimer::timeout, this, &MeaningClient::refresh);
    QDBusConnection::sessionBus().connect(kSearch, kSearchPath, kSearch, QStringLiteral("Changed"), this, SLOT(somethingChanged()));
    refresh();
}

void MeaningClient::somethingChanged() { if (!m_soon.isActive()) m_soon.start(); }

void MeaningClient::say(const QString &error)
{
    if (error == m_error) return;
    m_error = error;
    emit statusChanged();
}

void MeaningClient::search(const QString &method, const QVariantList &args, const std::function<void(const QString &)> &then, int ms)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kSearch, kSearchPath, kSearch, method);
    m.setArguments(args);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, ms), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [w, then] {
        const QDBusMessage r = w->reply();
        w->deleteLater();
        if (then) then(r.type() == QDBusMessage::ReplyMessage ? r.arguments().value(0).toString() : QString());
    });
}

void MeaningClient::ai(const QString &method, const QVariantList &args, int ms)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kAi, kAiPath, kAiFace, method);
    m.setArguments(args);
    // The administrator may be asked: zirah-aid asks who wants it (org.zirah.ai.admin)
    m.setInteractiveAuthorizationAllowed(true);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ms), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        const QDBusMessage r = w->reply();
        w->deleteLater();
        if (r.type() == QDBusMessage::ErrorMessage && !r.errorName().endsWith(QLatin1String("AccessDenied"))) say(tr("That didn’t work just now. Try again in a moment."));
        refresh();
    });
}

void MeaningClient::refresh()
{
    if (m_asking) { m_again = true; return; }
    m_asking = true;
    search(QStringLiteral("Status"), {}, [this](const QString &answer) {
        m_asking = false;
        if (!answer.isEmpty()) {
            m_known = true;
            m_status = map(answer).value(QStringLiteral("meaning")).toMap();
            emit statusChanged();
        }
        if (std::exchange(m_again, false)) somethingChanged();
    });
}

void MeaningClient::ask(const QString &words, const QVariantMap &options)
{
    if (!on() || words.trimmed().size() < 3) { forget(); return; }
    const quint64 serial = ++m_serial;
    if (!m_busy) { m_busy = true; emit answerChanged(); }
    m_next = [this, serial, words, options] {
        search(QStringLiteral("Meaning"), {words, text(options)}, [this, serial](const QString &answer) {
            if (serial != m_serial) return;
            m_busy = false;
            m_answer = map(answer);
            emit answerChanged();
        }, 60 * 1000);
    };
    m_pause.start(350);
}

void MeaningClient::forget()
{
    ++m_serial;
    m_pause.stop();
    if (m_answer.isEmpty() && !m_busy) return;
    m_answer.clear();
    m_busy = false;
    emit answerChanged();
}

void MeaningClient::findSimilar(const QString &path)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"), QStringLiteral("org.zirah.Shell"), QStringLiteral("FindSimilar"));
    m << path;
    QDBusConnection::sessionBus().call(m, QDBus::NoBlock);
}

void MeaningClient::set(const QString &key, bool on)
{
    search(QStringLiteral("SetSetting"), {QStringLiteral("meaning.") + key, on ? QStringLiteral("true") : QStringLiteral("false")}, [this](const QString &error) {
        say(error);
        refresh();
    });
}

void MeaningClient::turnOn(bool pictures)
{
    set(QStringLiteral("pictures"), pictures);
    set(QStringLiteral("paused"), false);
    set(QStringLiteral("words"), true);
}

void MeaningClient::turnOff(bool removeModel)
{
    set(QStringLiteral("words"), false);
    if (removeModel) ai(QStringLiteral("Remove"), {QStringLiteral("all")});
}

void MeaningClient::stop()
{
    cancelDownload();
    turnOff(false);
}

void MeaningClient::openFile(const QString &path)
{
    if (path.startsWith(QLatin1Char('/'))) QProcess::startDetached(QStringLiteral("/usr/libexec/zirah-open"), {QStringLiteral("file"), path});
}

void MeaningClient::pause(int minutes) { search(QStringLiteral("Pause"), {minutes}, [this](const QString &) { refresh(); }); }
void MeaningClient::readNow() { search(QStringLiteral("ReadNow"), {}, [this](const QString &) { refresh(); }); }
void MeaningClient::cancelDownload() { ai(QStringLiteral("Cancel"), {}); }
void MeaningClient::retryDownload() { ai(QStringLiteral("Get"), {pictures()}); }

void MeaningClient::topic(const QString &id, int limit)
{
    search(QStringLiteral("Topic"), {id, false, limit}, [this, id](const QString &answer) { emit topicReady(id, map(answer)); });
}
