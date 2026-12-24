// SPDX-License-Identifier: GPL-3.0-or-later
#include "speechlink.h"

#include <QProcess>
#include <QStandardPaths>
#ifdef ZIRAH_UI_DBUS
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusInterface>
#endif

namespace {
const char *kService = "org.zirah.Shell";
const char *kPath = "/org/zirah/Shell/ReadAloud";
const char *kInterface = "org.zirah.Shell.ReadAloud";
constexpr int kMaxText = 200000;

void open(const QString &what)
{
    const QString dev = qEnvironmentVariable("ZIRAH_OPEN");
    QProcess::startDetached(dev.isEmpty() ? QStringLiteral("/usr/libexec/zirah-open") : dev, {what});
}
}   // namespace

SpeechLink::SpeechLink(QObject *parent) : QObject(parent)
{
#ifdef ZIRAH_UI_DBUS
    // (Qt asks the bus for the signal once, however many text boxes listen)
    QDBusConnection::sessionBus().connect(QString::fromLatin1(kService), QString::fromLatin1(kPath), QString::fromLatin1(kInterface),
                                          QStringLiteral("Wanted"), this, SLOT(onWanted()));
#endif
}

SpeechLink::~SpeechLink()
{
    // A window that closes while it reads stops the reading
    if (m_id) stop();
    listen(false);
#ifdef ZIRAH_UI_DBUS
    QDBusConnection::sessionBus().disconnect(QString::fromLatin1(kService), QString::fromLatin1(kPath), QString::fromLatin1(kInterface),
                                             QStringLiteral("Wanted"), this, SLOT(onWanted()));
#endif
}

void SpeechLink::onWanted() { emit wanted(); }

void SpeechLink::listen(bool on)
{
#ifdef ZIRAH_UI_DBUS
    if (on == m_listening) return;
    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString s = QString::fromLatin1(kService), p = QString::fromLatin1(kPath), i = QString::fromLatin1(kInterface);
    if (on) {
        bus.connect(s, p, i, QStringLiteral("Reached"), this, SLOT(onReached(uint,int,int,int,int)));
        bus.connect(s, p, i, QStringLiteral("Ended"), this, SLOT(onEnded(uint)));
    } else {
        bus.disconnect(s, p, i, QStringLiteral("Reached"), this, SLOT(onReached(uint,int,int,int,int)));
        bus.disconnect(s, p, i, QStringLiteral("Ended"), this, SLOT(onEnded(uint)));
    }
    m_listening = on;
#else
    Q_UNUSED(on)
#endif
}

bool SpeechLink::read(const QString &text, int from)
{
#ifdef ZIRAH_UI_DBUS
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || text.trimmed().isEmpty()) return false;
    listen(true);
    QDBusMessage call = QDBusMessage::createMethodCall(QString::fromLatin1(kService), QString::fromLatin1(kPath),
                                                       QString::fromLatin1(kInterface), QStringLiteral("Read"));
    call << text.left(kMaxText) << from;
    const QDBusReply<uint> reply = bus.call(call, QDBus::Block, 3000);
    if (!reply.isValid()) { listen(false); return false; }
    // 0: the shell had nothing to read, or no voice (its card says so)
    m_id = reply.value();
    emit readingChanged();
    return true;
#else
    Q_UNUSED(text)
    Q_UNUSED(from)
    return false;
#endif
}

void SpeechLink::stop()
{
#ifdef ZIRAH_UI_DBUS
    if (!m_id) return;
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.call(QDBusMessage::createMethodCall(QString::fromLatin1(kService), QString::fromLatin1(kPath),
                                            QString::fromLatin1(kInterface), QStringLiteral("Stop")), QDBus::NoBlock);
#endif
    onEnded(m_id);
}

void SpeechLink::readSelection() { open(QStringLiteral("read-aloud")); }

void SpeechLink::startVoiceTyping() { open(QStringLiteral("voice-typing")); }

void SpeechLink::onReached(uint id, int start, int end, int wordStart, int wordEnd)
{
    if (!m_id || id != m_id) return;
    emit reached(start, end, wordStart, wordEnd);
}

void SpeechLink::onEnded(uint id)
{
    if (!m_id || id != m_id) return;
    m_id = 0;
    listen(false);
    emit readingChanged();
    emit ended();
}
