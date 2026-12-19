// SPDX-License-Identifier: GPL-3.0-or-later
#include "settings.h"

#include "friendwire.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

#include <pwd.h>
#include <unistd.h>

namespace friendhelp
{
QString settingsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/ferrix/friend.json");
}

bool goodMeeting(const QString &address)
{
    const QUrl u(address, QUrl::StrictMode);
    return address.size() <= 200 && u.isValid() && (u.scheme() == u"wss" || u.scheme() == u"ws") && !u.host().isEmpty() && u.userInfo().isEmpty() && !u.hasQuery()
           && !u.hasFragment();
}

bool goodFinder(const QString &address)
{
    if (address.isEmpty()) return true;   // (without one, only addresses a computer knows itself)
    const int colon = address.lastIndexOf(u':');
    bool ok = false;
    const int port = address.mid(colon + 1).toInt(&ok);
    if (colon < 1 || !ok || port < 1 || port > 65535 || address.size() > 200) return false;
    for (QChar c : address.left(colon))
        if (!(c.isLetterOrNumber() || c == u'.' || c == u'-' || c == u':' || c == u'[' || c == u']')) return false;
    return true;
}

bool goodPage(const QString &address)
{
    const QUrl u(address, QUrl::StrictMode);
    // (no digits: a whole link, pasted into "Help a friend", has the code's number behind it)
    static const QRegularExpression plain(QStringLiteral("^https?://[A-Za-z.:/_-]+$"));
    const bool here = u.scheme() == u"http" && u.host() == u"localhost";
    return address.isEmpty() || (address.size() <= 200 && u.isValid() && (u.scheme() == u"https" || here) && plain.match(address).hasMatch() && u.userInfo().isEmpty());
}

QString accountName()
{
    QString name;
    if (const passwd *p = getpwuid(getuid())) {
        name = QString::fromUtf8(p->pw_gecos).section(u',', 0, 0).simplified();
        if (name.isEmpty()) name = QString::fromUtf8(p->pw_name);
    }
    name = name.left(friendwire::kMaxName).trimmed();
    return friendwire::goodName(name) ? name : QStringLiteral("Ferrix");
}

Settings load()
{
    Settings s;
    QFile f(settingsPath());
    QJsonObject o;
    if (f.open(QIODevice::ReadOnly)) o = QJsonDocument::fromJson(f.read(64 * 1024)).object();
    s.apart = o[u"apart"].toBool(true);
    if (const QString m = o[u"meeting"].toString(); goodMeeting(m)) s.meeting = m;
    if (o[u"finder"].isString() && goodFinder(o[u"finder"].toString())) s.finder = o[u"finder"].toString();
    if (o[u"page"].isString() && goodPage(o[u"page"].toString())) s.page = o[u"page"].toString();
    s.name = o[u"name"].toString().simplified();
    if (!friendwire::goodName(s.name)) s.name = accountName();
    return s;
}

bool save(const Settings &s)
{
    if (!goodMeeting(s.meeting) || !goodFinder(s.finder) || !goodPage(s.page)) return false;
    QDir().mkpath(QFileInfo(settingsPath()).path());
    QJsonObject o{{"apart", s.apart}};
    if (s.meeting != kMeeting) o.insert(QStringLiteral("meeting"), s.meeting);
    if (s.finder != kFinder) o.insert(QStringLiteral("finder"), s.finder);
    if (s.page != kPage) o.insert(QStringLiteral("page"), s.page);
    if (friendwire::goodName(s.name) && s.name != accountName()) o.insert(QStringLiteral("name"), s.name);
    QSaveFile f(settingsPath());
    return f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(o).toJson()) > 0 && f.commit();
}
}
