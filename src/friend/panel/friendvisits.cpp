// SPDX-License-Identifier: GPL-3.0-or-later
#include "friendvisits.h"
#include "friendwire.h"
#include "settings.h"
#include "visits.h"

#include "language.h"
#include "opener.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>

using friendhelp::VisitBook;

FriendVisits::FriendVisits(QObject *parent) : QObject(parent)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(120);
    connect(&m_soon, &QTimer::timeout, this, &FriendVisits::refresh);
    // (written anew each time: the folders are watched, not the files)
    for (const QString &file : {VisitBook::path(), friendhelp::settingsPath()}) {
        const QString dir = QFileInfo(file).path();
        if (QDir(dir).exists()) m_watch.addPath(dir);
    }
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, &m_soon, qOverload<>(&QTimer::start));
    refresh();
}

void FriendVisits::refresh()
{
    const QDate today = QDate::currentDate();
    QVariantList all;
    for (const friendhelp::Visit &v : VisitBook::load(QDateTime::currentSecsSinceEpoch())) {
        QVariantMap m = v.view();
        const QDateTime at = QDateTime::fromSecsSinceEpoch(v.start);
        const qint64 ago = at.date().daysTo(today);
        m.insert(QStringLiteral("day"), ago == 0 ? tr("Today") : ago == 1 ? tr("Yesterday") : zirah::language::date(at, QStringLiteral("d MMMM")));
        m.insert(QStringLiteral("clock"), zirah::language::date(at, QStringLiteral("HH:mm")));
        all << m;
    }
    if (all != m_visits) {
        m_visits = all;
        emit visitsChanged();
    }
    const friendhelp::Settings s = friendhelp::load();
    if (s.apart == m_apart && s.meeting == m_meeting && s.finder == m_finder && s.name == m_name) return;
    m_apart = s.apart;
    m_meeting = s.meeting;
    m_finder = s.finder;
    m_name = s.name;
    emit settingsChanged();
}

bool FriendVisits::ownMeeting() const { return m_meeting != friendhelp::kMeeting; }
bool FriendVisits::ownFinder() const { return m_finder != friendhelp::kFinder; }

QString FriendVisits::save()
{
    friendhelp::Settings s;
    s.apart = m_apart;
    s.meeting = m_meeting;
    s.finder = m_finder;
    s.name = m_name;
    const bool ok = friendhelp::save(s);
    const friendhelp::Settings now = friendhelp::load();
    m_apart = now.apart;
    m_meeting = now.meeting;
    m_finder = now.finder;
    m_name = now.name;
    emit settingsChanged();
    return ok ? QString() : tr("That wasn’t saved.");
}

void FriendVisits::setApart(bool on)
{
    m_apart = on;
    if (const QString why = save(); !why.isEmpty()) emit said(why);
}

QString FriendVisits::setMeeting(const QString &address)
{
    const QString a = address.trimmed();
    if (!a.isEmpty() && !friendhelp::goodMeeting(a)) return tr("An address begins with wss:// or ws://, such as wss://meet.example.org/v1.");
    m_meeting = a.isEmpty() ? friendhelp::kMeeting : a;
    return save();
}

QString FriendVisits::setFinder(const QString &address)
{
    const QString a = address.trimmed();
    if (!a.isEmpty() && !friendhelp::goodFinder(a)) return tr("Write a name and a number, such as stun.example.org:3478.");
    m_finder = a.isEmpty() ? friendhelp::kFinder : a;
    return save();
}

QString FriendVisits::setName(const QString &name)
{
    const QString n = name.simplified();
    if (!n.isEmpty() && !friendwire::goodName(n)) return tr("That name can’t be used. Keep it under 40 letters.");
    m_name = n.isEmpty() ? friendhelp::accountName() : n;
    return save();
}

void FriendVisits::putBack(const QString &visit, int row)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"), QStringLiteral("org.zirah.Shell"), QStringLiteral("HelpPutBack"));
    m << visit << row;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QString> r = *w;
        emit said(r.isError() ? tr("That can’t be changed back.") : r.value());
        refresh();
    });
}

void FriendVisits::getHelp() { zirah::launchDetached({QStringLiteral("zirah-friend")}, QStringLiteral("zirah-friend")); }
void FriendVisits::giveHelp() { zirah::launchDetached({QStringLiteral("zirah-friend"), QStringLiteral("--give")}, QStringLiteral("zirah-friend")); }
