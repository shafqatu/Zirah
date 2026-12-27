// SPDX-License-Identifier: GPL-3.0-or-later
#include "giveapp.h"

#include "friendpicture.h"
#include "instead.h"
#include "opener.h"
#include "pictures.h"
#include "settings.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJSEngine>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QFileInfo>
#include <QPainter>
#include <QPointer>
#include <QRandomGenerator>
#include <QUrl>

#include <algorithm>

QString GiveApp::s_sample;
static QPointer<GiveApp> s_give;

GiveApp *GiveApp::instance() { return s_give; }
GiveApp *GiveApp::create(QQmlEngine *, QJSEngine *)
{
    if (!s_give) s_give = new GiveApp(nullptr);
    QJSEngine::setObjectOwnership(s_give, QJSEngine::CppOwnership);
    return s_give;
}

GiveApp::GiveApp(QObject *parent) : QObject(parent)
{
    s_give = this;
    m_me = friendhelp::load().name;
    m_tick.setInterval(500);
    connect(&m_tick, &QTimer::timeout, this, [this] {
        const int now = qMax(0, m_useLength - int(m_useSince.elapsed() / 1000));
        if (now != m_useLeft) {
            m_useLeft = now;
            emit useLeftChanged();
        }
        if (now == 0) m_tick.stop();
    });
    // A file goes as fast as the line takes it
    m_feed.setInterval(20);
    connect(&m_feed, &QTimer::timeout, this, &GiveApp::feed);
    if (!s_sample.isEmpty()) QTimer::singleShot(0, this, &GiveApp::sample);
}

void GiveApp::setPage(const QString &page)
{
    m_page = page;
    emit changed();
}

void GiveApp::setMe(const QString &name)
{
    const QString n = name.simplified();
    if (n == m_me || !friendwire::goodName(n)) return;
    m_me = n;
    emit changed();
}

void GiveApp::setNumber(const QString &number)
{
    QString n;
    for (const QChar c : number)
        if (c.digitValue() >= 0 && n.size() < 4) n += QChar(u'0' + c.digitValue());
    if (n == m_number) return;
    m_number = n;
    emit codeChanged();
}

void GiveApp::addPicture(const QString &id)
{
    if (m_pictures.size() >= 3 || !friendpictures::known(id)) return;
    m_pictures << id;
    emit codeChanged();
}

void GiveApp::dropPicture(int at)
{
    if (at < 0 || at >= m_pictures.size()) return;
    m_pictures.removeAt(at);
    emit codeChanged();
}

void GiveApp::back()
{
    if (m_leaving || m_line) return;
    m_leaving = friendwindow::openInstead({QStringLiteral("zirah-friend")}, this, [this] { if (m_leaving) close(); });
}

bool GiveApp::typed(const QString &words)
{
    const QStringList code = friendpictures::code(words);
    if (code.size() != 4) return false;
    m_number = code[0];
    m_pictures = code.mid(1);
    emit codeChanged();
    return true;
}

void GiveApp::setTool(const QString &tool)
{
    if (tool == m_tool || (tool != u"point" && tool != u"draw" && tool != u"note")) return;
    m_tool = tool;
    emit changed();
}

void GiveApp::askToComeIn()
{
    if (!whole() || m_line) return;
    m_leaving = false;   // (Back, but the other window never came: they go on here)
    const friendhelp::Settings s = friendhelp::load();
    m_name.clear();
    m_why.clear();
    m_may = QStringLiteral("see");
    m_in = m_asking = m_paused = m_shaky = false;
    m_covered.clear();
    m_marks.clear();
    m_sending.clear();
    m_line = new FriendLine(friendwire::From::Helped, this);
    connect(m_line, &FriendLine::told, this, &GiveApp::told);
    connect(m_line, &FriendLine::said, this, &GiveApp::said);
    connect(m_line, &FriendLine::pictureCame, this, [this](quint32, const QByteArray &vp8) {
        if (m_in && m_item) m_item->unpack(vp8);
    });
    connect(m_line, &FriendLine::over, this, &GiveApp::over);
    const QJsonObject how{{"do", "help"}, {"code", m_number + u'-' + m_pictures.join(u'-')}, {"name", m_me}, {"meeting", s.apart ? s.meeting : QString()}, {"finder", s.apart ? s.finder : QString()}};
    // The meeting point's door turns an address away that knocks more than four times in ten
    // seconds (src/friend/meeting/README.md): three lines at most in any ten seconds, each knocks
    // once. One that waits its turn is there already, only not started (Leave ends it as it is)
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    while (!m_lineStarts.isEmpty() && m_lineStarts.first() <= now - kLinesMs) m_lineStarts.removeFirst();
    const qint64 wait = m_lineStarts.size() >= kLines ? m_lineStarts.at(m_lineStarts.size() - kLines) + kLinesMs - now : 0;
    m_lineStarts << now + std::max<qint64>(wait, 0);
    if (wait > 0) QTimer::singleShot(int(wait), m_line, [l = m_line, how] { l->start(how); });
    else m_line->start(how);
    setPage(QStringLiteral("looking"));
}

void GiveApp::told(const QJsonObject &o)
{
    const QString is = o[u"is"].toString();
    if (is == u"proved") {
        m_name = o[u"name"].toString();
        setPage(m_page);
    } else if (is == u"linked") setPage(QStringLiteral("door"));
    else if (is == u"shaky" || is == u"steady") {
        m_shaky = is == u"shaky";
        emit changed();
    }
}

void GiveApp::said(const QJsonObject &m)
{
    const QString t = m[u"t"].toString();
    if (t == u"hello") {
        m_in = true;
        m_name = m[u"s"].toString();
        m_may = m[u"may"].toString();
        setPage(QStringLiteral("screen"));
        say({{"t", "look"}});
    } else if (!m_in) return;
    else if (t == u"may") {
        const QString may = m[u"may"].toString();
        m_asking = false;
        if (may == u"no") emit toast(tr("%1 would rather you keep pointing.").arg(m_name));
        else {
            if (m_may == u"use" && may != u"use") emit toast(tr("The mouse is %1’s again.").arg(m_name));
            m_may = may;
            if (may == u"see" && m_tool != u"point") m_tool = QStringLiteral("point");
            m_useLength = may == u"use" ? m[u"len"].toInt(600) : 0;
            m_useSince.start();
            m_useLeft = m_useLength;
            if (m_useLength > 0) m_tick.start();
            emit useLeftChanged();
        }
        emit changed();
    } else if (t == u"paused") {
        m_paused = m[u"on"].toBool();
        emit changed();
    } else if (t == u"covered") {
        const QJsonArray r = m[u"r"].toArray();
        m_covered.clear();
        for (qsizetype i = 0; i + 3 < r.size(); i += 4)
            m_covered << QVariantMap{{"x", r[i].toDouble()}, {"y", r[i + 1].toDouble()}, {"w", r[i + 2].toDouble()}, {"h", r[i + 3].toDouble()}};
        emit changed();
    } else if (t == u"clear") {
        m_marks.clear();
        emit marksChanged();
    } else if (t == u"file-yes" && m[u"id"].toInt() == m_fileId && m_file.isOpen()) {
        m_sending.insert(QStringLiteral("state"), QStringLiteral("going"));
        m_feed.start();
        emit sendingChanged();
    } else if (t == u"file-no" && m[u"id"].toInt() == m_fileId) {
        m_feed.stop();
        m_file.close();
        m_sending.insert(QStringLiteral("state"), QStringLiteral("no"));
        emit sendingChanged();
    } else if (t == u"file-done" && m[u"id"].toInt() == m_fileId) {
        m_sending.insert(QStringLiteral("state"), QStringLiteral("done"));
        m_sending.insert(QStringLiteral("part"), 1.0);
        emit sendingChanged();
    }
}

void GiveApp::over(const QString &why)
{
    if (m_line) m_line->deleteLater();
    m_line = nullptr;
    m_feed.stop();
    m_tick.stop();
    m_file.close();
    // "bye" before being let in: they said no
    m_why = why == u"bye" && !m_in ? QStringLiteral("sent-away") : why;
    if (m_page != u"type") setPage(QStringLiteral("over"));
}

void GiveApp::tryAgain()
{
    m_number.clear();
    m_pictures.clear();
    m_why.clear();
    emit codeChanged();
    setPage(QStringLiteral("type"));
}

void GiveApp::say(const QJsonObject &message)
{
    if (m_line && m_in && friendwire::right(message, friendwire::From::Friend)) m_line->say(message);
}

void GiveApp::askToUse()
{
    if (m_asking || m_may == u"use") return;
    m_asking = true;
    say({{"t", "ask"}});
    emit changed();
}

void GiveApp::giveBack() { say({{"t", "give"}}); }

void GiveApp::note(double x, double y, const QString &text)
{
    const QString s = text.trimmed().left(friendwire::kMaxText);
    if (m_may == u"see" || !friendwire::plainWords(s, friendwire::kMaxText, true)) return;
    const int id = nextId();
    say({{"t", "note"}, {"id", id}, {"x", x}, {"y", y}, {"s", s}});
    addMark({{"id", id}, {"kind", "note"}, {"x", x}, {"y", y}, {"text", s}});
}

void GiveApp::addMark(const QVariantMap &mark)
{
    for (QVariant &v : m_marks)
        if (v.toMap().value(QStringLiteral("id")) == mark.value(QStringLiteral("id"))) {
            v = mark;
            emit marksChanged();
            return;
        }
    m_marks << mark;
    while (m_marks.size() > 24) m_marks.removeFirst();
    emit marksChanged();
}

void GiveApp::clearMarks()
{
    say({{"t", "clear"}});
    m_marks.clear();
    emit marksChanged();
}

void GiveApp::chooseFile()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || m_feed.isActive()) return;
    const QString token = QStringLiteral("zirahfriend%1").arg(QRandomGenerator::global()->bounded(1000000));
    const QString sender = bus.baseService().mid(1).replace(u'.', u'_');
    bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token),
                QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"), this, SLOT(onPortalResponse(uint, QVariantMap)));
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
                                                    QStringLiteral("org.freedesktop.portal.FileChooser"), QStringLiteral("OpenFile"));
    m << QString() << tr("Send a file to %1").arg(m_name) << QVariantMap{{QStringLiteral("handle_token"), token}, {QStringLiteral("modal"), true}};
    bus.asyncCall(m);
}

void GiveApp::onPortalResponse(uint response, const QVariantMap &results)
{
    const QStringList uris = results.value(QStringLiteral("uris")).toStringList();
    if (response == 0 && !uris.isEmpty()) sendFile(QUrl(uris.first()).toLocalFile());
}

void GiveApp::sendFile(const QString &path)
{
    if (!m_in || m_feed.isActive() || m_sending.value(QStringLiteral("state")).toString() == u"asking") return;
    const QFileInfo info(path);
    if (!info.isFile() || info.size() < 1) {
        emit toast(tr("Only single files can be sent, and not empty ones."));
        return;
    }
    if (info.size() > friendwire::kMaxFile) {
        emit toast(tr("“%1” is too large. 100 MB is the most.").arg(info.fileName()));
        return;
    }
    QString name = info.fileName();
    while (name.startsWith(u'.') || name.startsWith(u'-')) name.remove(0, 1);
    if (!friendwire::goodFileName(name)) name = tr("File from %1").arg(m_me);
    m_file.close();
    m_file.setFileName(path);
    if (!m_file.open(QIODevice::ReadOnly)) {
        emit toast(tr("“%1” can’t be read.").arg(name));
        return;
    }
    m_fileId = nextId();
    m_sending = {{"name", name}, {"state", "asking"}, {"part", 0.0}};
    say({{"t", "file"}, {"id", m_fileId}, {"s", name}, {"len", m_file.size()}});
    emit sendingChanged();
}

void GiveApp::feed()
{
    if (!m_line || !m_file.isOpen()) {
        m_feed.stop();
        return;
    }
    for (int i = 0; i < 8 && m_line->waiting() < 512 * 1024; ++i) {
        const QByteArray piece = m_file.read(friendwire::kMaxChunk);
        if (piece.isEmpty()) {
            m_feed.stop();
            m_file.close();
            say({{"t", "file-end"}, {"id", m_fileId}});
            break;
        }
        m_line->bytes(piece);
    }
    if (m_file.isOpen()) m_sending.insert(QStringLiteral("part"), double(m_file.pos()) / double(qMax<qint64>(1, m_file.size())));
    emit sendingChanged();
}

void GiveApp::stopFile()
{
    if (m_sending.isEmpty()) return;
    if (m_file.isOpen()) say({{"t", "file-off"}, {"id", m_fileId}});
    m_feed.stop();
    m_file.close();
    m_sending.clear();
    emit sendingChanged();
}

void GiveApp::leave()
{
    if (!m_line) return;
    say({{"t", "bye"}});
    m_line->end();
    over(QStringLiteral("left"));
}

void GiveApp::close()
{
    if (m_line) {
        say({{"t", "bye"}});
        delete m_line;   // (says goodbye, closes its mailbox)
        m_line = nullptr;
    }
    QCoreApplication::quit();
}

// Pictures of each page without a friend (ZIRAH_FRIEND_SAMPLE), for the looks
void GiveApp::sample()
{
    const QString kind = s_sample.section(u'-', 0, 0), more = s_sample.section(u'-', 1);
    m_me = QStringLiteral("Sam");
    m_name = QStringLiteral("Anna");
    m_number = QStringLiteral("42");
    m_pictures = kind == u"type" ? QStringList{"teapot", "lantern"} : QStringList{"teapot", "lantern", "anchor"};
    if (more == u"empty") {
        m_number.clear();
        m_pictures.clear();
    }
    emit codeChanged();
    m_why = more;
    if (kind == u"screen") {
        m_in = true;
        m_may = more == u"use" ? QStringLiteral("use") : QStringLiteral("point");
        m_paused = more == u"paused";
        if (more == u"use") m_useLeft = 560;
        if (more == u"covered") m_covered = {QVariantMap{{"x", 0.36}, {"y", 0.2}, {"w", 0.34}, {"h", 0.5}}};
        m_marks = {QVariantMap{{"id", 1}, {"kind", "ring"}, {"x", 0.3}, {"y", 0.55}}, QVariantMap{{"id", 2}, {"kind", "note"}, {"x", 0.34}, {"y", 0.6}, {"text", tr("Here it is. Your paper is A4, so pick A4.")}}};
        emit marksChanged();
        QImage p(1280, 800, QImage::Format_RGB32);
        if (const QString own = qEnvironmentVariable("ZIRAH_FRIEND_SAMPLE_PICTURE"); own.isEmpty() || !p.load(own)) {
            QPainter q(&p);
            QLinearGradient g(0, 0, 1280, 800);
            g.setColorAt(0, QColor("#8FB7DC"));
            g.setColorAt(1, QColor("#F3D9C2"));
            q.fillRect(p.rect(), g);
            q.fillRect(0, 0, 1280, 30, QColor(255, 255, 255, 150));
            q.fillRect(250, 110, 720, 540, QColor("#F8FAFC"));
        }
        QTimer::singleShot(200, this, [this, p] {
            if (m_item) m_item->show(p);
        });
    }
    setPage(kind);
}
