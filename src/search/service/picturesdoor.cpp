// SPDX-License-Identifier: GPL-3.0-or-later
#include "picturesdoor.h"

#include "index.h"
#include "kinds.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QPointer>
#include <QStandardPaths>
#include <QTimer>

#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
constexpr int kMostAtOnce = 6;          // connections
constexpr qint64 kMostAsked = 8192;     // bytes of a question
constexpr int kMostPictures = 300;

// Names and places of pictures, and nothing else about them
QJsonArray pictures(const QJsonArray &found)
{
    QJsonArray out;
    for (const QJsonValue &v : found) {
        const QJsonObject o = v.toObject();
        QJsonObject p{{"path", o.value(QLatin1String("path"))}, {"name", o.value(QLatin1String("name"))}};
        if (o.contains(QLatin1String("thumb"))) p["thumb"] = o.value(QLatin1String("thumb"));
        if (o.contains(QLatin1String("closeness"))) p["closeness"] = o.value(QLatin1String("closeness"));
        out.append(p);
    }
    return out;
}
}

PicturesDoor::PicturesDoor(zirah::meaning::Meaning *meaning, std::function<QJsonObject(QJsonObject)> shown, QObject *parent)
    : QObject(parent), m_meaning(meaning), m_shown(std::move(shown))
{
    connect(&m_server, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket *s = m_server.nextPendingConnection()) {
            connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
            ucred who{};
            socklen_t size = sizeof who;
            if (m_open >= kMostAtOnce || ::getsockopt(int(s->socketDescriptor()), SOL_SOCKET, SO_PEERCRED, &who, &size) != 0 || who.uid != ::getuid()) {
                s->abort();
                continue;
            }
            ++m_open;
            connect(s, &QObject::destroyed, this, [this] { --m_open; });
            // A question that never comes doesn't hold a place for long
            QTimer::singleShot(70 * 1000, s, [s] { s->abort(); });
            connect(s, &QLocalSocket::readyRead, this, [this, s] {
                if (s->property("asked").toBool()) return;
                if (!s->canReadLine()) {
                    if (s->bytesAvailable() > kMostAsked) s->abort();
                    return;
                }
                s->setProperty("asked", true);
                serve(s, QJsonDocument::fromJson(s->readLine(kMostAsked)).object());
            });
        }
    });
}

bool PicturesDoor::listen(const QString &folder)
{
    QString at = folder;
    if (at.isEmpty()) {
        const QString run = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        if (run.isEmpty()) return false;
        at = run + QStringLiteral("/zirah-search-pictures");
    }
    // The person's own folder, for no one else: /run/user/<uid> is theirs already
    if (::mkdir(QFile::encodeName(at).constData(), 0700) != 0 && !QFileInfo(at).isDir()) return false;
    const QString socket = at + QStringLiteral("/socket");
    QLocalServer::removeServer(socket);
    if (m_server.listen(socket)) return true;
    qWarning("zirah-search: Pictures can't ask: %s", qPrintable(m_server.errorString()));
    return false;
}

void PicturesDoor::serve(QLocalSocket *s, const QJsonObject &question)
{
    auto answer = [s = QPointer<QLocalSocket>(s)](const QJsonObject &o) {
        if (!s) return;
        s->write(QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n');
        s->disconnectFromServer();
    };
    const QString what = question.value(QLatin1String("do")).toString();
    const bool on = m_meaning->on() && m_meaning->pictures();
    if (what == QLatin1String("albums")) {
        QJsonObject o = m_meaning->albums();   // (covers: small picture and path)
        o["state"] = !m_meaning->on() ? "off" : !on ? "pictures" : !o.value(QLatin1String("here")).toBool() ? "model" : "ready";
        answer(o);
        return;
    }
    if (what == QLatin1String("album") && on) {
        const QJsonObject o = m_shown(m_meaning->topic(question.value(QLatin1String("id")).toString().left(40), true, kMostPictures));
        answer({{"id", o.value(QLatin1String("id"))}, {"label", o.value(QLatin1String("label"))}, {"total", o.value(QLatin1String("total"))},
                {"photos", pictures(o.value(QLatin1String("files")).toArray())}});
        return;
    }
    if (what == QLatin1String("photos") && on) {
        Query q;
        q.text = question.value(QLatin1String("words")).toString().simplified().left(300);
        q.words = q.text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        m_meaning->find(q, {{"only", "photos"}, {"limit", 60}, {"withExact", true}}, [this, answer](const QJsonObject &found) {
            const QJsonObject o = m_shown(found);
            QJsonObject out{{"state", o.value(QLatin1String("state"))}, {"query", o.value(QLatin1String("query"))}, {"total", o.value(QLatin1String("photosTotal"))},
                            {"askedName", o.value(QLatin1String("askedName"))}, {"photos", pictures(o.value(QLatin1String("photos")).toArray())}};
            if (o.contains(QLatin1String("trouble"))) out["trouble"] = o.value(QLatin1String("trouble"));
            if (o.contains(QLatin1String("time"))) out["time"] = o.value(QLatin1String("time"));
            answer(out);
        });
        return;
    }
    if (what == QLatin1String("similar")) {
        // The box opens on the desktop, as if the person had right-clicked the picture in Files
        const QString path = QDir::cleanPath(question.value(QLatin1String("path")).toString());
        if (path.startsWith(QLatin1Char('/')) && path.size() < 4096 && QFileInfo(path).isFile()
            && qstrcmp(kinds::of(QFileInfo(path).fileName()).reader, "photo") == 0) {
            QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"),
                                                            QStringLiteral("org.zirah.Shell"), QStringLiteral("FindSimilar"));
            m << path;
            QDBusConnection::sessionBus().call(m, QDBus::NoBlock);
            answer({{"state", "ready"}});
            return;
        }
    }
    answer({{"state", on ? "nothing" : m_meaning->on() ? "pictures" : "off"}});
}
