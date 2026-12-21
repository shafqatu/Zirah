// SPDX-License-Identifier: GPL-3.0-or-later
#include "line.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSet>
#include <QTimer>
#include <QtEndian>

namespace
{
constexpr int kMaxJson = 64 * 1024, kMaxPicture = 4 << 20, kMaxBytes = 64 * 1024;
const QString kSeal = QStringLiteral("/usr/libexec/zirah-seal");
}

FriendLine::FriendLine(friendwire::From other, QObject *parent) : QObject(parent), m_other(other)
{
    prepare(m_process);
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &FriendLine::read);
    connect(&m_process, &QProcess::finished, this, [this] {
        read();
        // It went without a word: its mailbox on the meeting point isn't left open
        if (!m_over && !m_mailbox.isEmpty()) {
            auto *tidy = new QProcess;
            prepare(*tidy);
            connect(tidy, &QProcess::finished, tidy, &QObject::deleteLater);
            connect(tidy, &QProcess::errorOccurred, tidy, &QObject::deleteLater);
            tidy->start();
            QJsonObject how = m_mailbox;
            how.insert(QStringLiteral("do"), QStringLiteral("tidy"));
            how.insert(QStringLiteral("meeting"), m_meeting);
            const QByteArray body = QJsonDocument(how).toJson(QJsonDocument::Compact);
            QByteArray head(5, 'j');
            qToLittleEndian<quint32>(quint32(body.size() + 1), head.data());
            tidy->write(head + body);
        }
        finish(QStringLiteral("crashed"));
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) finish(QStringLiteral("crashed"));
    });
}

FriendLine::~FriendLine()
{
    m_process.disconnect(this);
    m_over = true;
    if (m_process.state() == QProcess::NotRunning) return;
    // With its input closed it closes its mailbox and goes
    end();
    m_process.closeWriteChannel();
    if (!m_process.waitForFinished(1500)) m_process.kill();
}

void FriendLine::prepare(QProcess &p)
{
    // Only what it needs: it reads a stranger's network
    QProcessEnvironment env;
    const QProcessEnvironment mine = QProcessEnvironment::systemEnvironment();
    for (const char *keep : {"PATH", "HOME", "LANG", "XDG_RUNTIME_DIR"})
        if (mine.contains(QLatin1String(keep))) env.insert(QLatin1String(keep), mine.value(QLatin1String(keep)));
    p.setProcessEnvironment(env);
    p.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    // (a build folder's, for development; the installed programs take only the installed one)
    const QString own = qEnvironmentVariable("ZIRAH_FRIEND_LINE");
    if (!own.isEmpty() && !QCoreApplication::applicationDirPath().startsWith(u"/usr/")) {
        p.setProgram(own);
        return;
    }
    p.setProgram(kSeal);
    p.setArguments({QStringLiteral("friend-line"), QStringLiteral("--")});
}

void FriendLine::start(const QJsonObject &how)
{
    m_meeting = how[u"meeting"].toString();
    m_process.start();
    write('j', QJsonDocument(how).toJson(QJsonDocument::Compact));
}

void FriendLine::write(char kind, const QByteArray &body)
{
    if (m_process.state() == QProcess::NotRunning) return;
    QByteArray head(5, kind);
    qToLittleEndian<quint32>(quint32(body.size() + 1), head.data());
    m_process.write(head);
    m_process.write(body);
}

void FriendLine::say(const QJsonObject &message)
{
    write('j', QJsonDocument(QJsonObject{{"do", "say"}, {"m", message}}).toJson(QJsonDocument::Compact));
}

void FriendLine::fileYes(int id, qint64 length)
{
    write('j', QJsonDocument(QJsonObject{{"do", "file-yes"}, {"id", id}, {"len", length}}).toJson(QJsonDocument::Compact));
}

bool FriendLine::picture(quint32 msecs, const QByteArray &vp8)
{
    if (vp8.isEmpty() || vp8.size() > kMaxPicture - 4 || m_process.bytesToWrite() > (3 << 20)) return false;
    QByteArray body(4, 0);
    qToLittleEndian<quint32>(msecs, body.data());
    write('v', body + vp8);
    return true;
}

void FriendLine::bytes(const QByteArray &piece) { write('f', piece); }

void FriendLine::end()
{
    write('j', QByteArrayLiteral("{\"do\":\"end\"}"));
    QTimer::singleShot(8000, this, [this] {
        if (running()) m_process.kill();
    });
}

void FriendLine::read()
{
    m_in += m_process.readAllStandardOutput();
    qsizetype at = 0;
    while (m_in.size() - at >= 5) {
        const quint32 n = qFromLittleEndian<quint32>(m_in.constData() + at);
        const char kind = m_in[at + 4];
        const quint32 most = kind == 'j' ? kMaxJson : kind == 'v' ? kMaxPicture : kind == 'f' ? kMaxBytes : 0;
        if (n < 1 || n - 1 > most) {
            qWarning("zirah-friend-line doesn't speak as it should: stopped");
            m_process.kill();
            m_in.clear();
            return;
        }
        if (quint32(m_in.size() - at - 4) < n) break;
        const QByteArray body = m_in.mid(at + 5, n - 1);
        at += 4 + n;
        if (m_over) continue;
        if (kind == 'j') heard(body);
        else if (kind == 'v' && body.size() > 4 && m_other == friendwire::From::Helped)
            emit pictureCame(qFromLittleEndian<quint32>(body.constData()), body.mid(4));
        else if (kind == 'f' && !body.isEmpty() && m_other == friendwire::From::Friend) emit bytesCame(body);
    }
    m_in.remove(0, at);
}

void FriendLine::heard(const QByteArray &json)
{
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    const QString is = o[u"is"].toString();
    if (is == u"said") {
        const QJsonObject m = o[u"m"].toObject();
        if (friendwire::right(m, m_other)) emit said(m);
        else qWarning("a message that isn't one of ours was dropped");
    } else if (is == u"over") {
        static const QSet<QString> known{"wrong", "expired", "blocked", "lost", "bye", "nobody", "used", "refused", "unreachable", "off", "rubbish", "setup", "end"};
        const QString why = o[u"why"].toString();
        finish(known.contains(why) ? why : QStringLiteral("lost"));
    } else if (is == u"mailbox") {
        m_mailbox = QJsonObject{{"side", o[u"side"]}, {"number", o[u"number"]}, {"mailbox", o[u"mailbox"]}};
    } else if (is == u"proved") {
        if (friendwire::goodName(o[u"name"].toString())) emit told(o);
        else end();
    } else {
        if (is == u"linked") m_mailbox = {};
        if (is == u"code") {
            const QString n = o[u"number"].toString();
            bool ok = n.size() >= 1 && n.size() <= 6;
            for (QChar c : n) ok = ok && c >= u'0' && c <= u'9';
            if (!ok) {
                end();
                return;
            }
        }
        emit told(o);
    }
}

void FriendLine::finish(const QString &why)
{
    if (m_over) return;
    m_over = true;
    emit over(why);
}
