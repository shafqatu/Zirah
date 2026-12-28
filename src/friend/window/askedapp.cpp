// SPDX-License-Identifier: GPL-3.0-or-later
#include "askedapp.h"

#include "instead.h"
#include "opener.h"
#include "pictures.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>

#include <cerrno>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

int AskedApp::s_fd = -1;
QString AskedApp::s_sample;

bool AskedApp::takeSocket()
{
    bool ok = false;
    const int fd = qEnvironmentVariableIntValue("ZIRAH_FRIEND_FD", &ok);
    qunsetenv("ZIRAH_FRIEND_FD");
    int type = 0;
    socklen_t n = sizeof type;
    if (!ok || fd < 3 || ::getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &n) != 0 || type != SOCK_STREAM) return false;
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);   // (what this window starts doesn't get it)
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
    s_fd = fd;
    return true;
}

AskedApp::AskedApp(QObject *parent) : QObject(parent)
{
    m_tick.setInterval(250);
    connect(&m_tick, &QTimer::timeout, this, [this] {
        const int now = int(qMax<qint64>(0, m_leftAtStart - m_since.elapsed() / 1000));
        if (now == m_left) return;
        m_left = now;
        emit leftChanged();
    });
    m_state.insert(QStringLiteral("page"), QStringLiteral("ask"));
    if (s_fd >= 0) {
        m_heard = new QSocketNotifier(s_fd, QSocketNotifier::Read, this);
        connect(m_heard, &QSocketNotifier::activated, this, &AskedApp::read);
    } else if (!s_sample.isEmpty()) sample();
}

AskedApp::~AskedApp() = default;

void AskedApp::read()
{
    char buffer[16384];
    for (;;) {
        const ssize_t n = ::read(s_fd, buffer, sizeof buffer);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) break;
        if (n == 0) {   // the desktop is gone, or done with us
            m_heard->setEnabled(false);
            QCoreApplication::quit();
            return;
        }
        m_in.append(buffer, n);
    }
    for (qsizetype end; (end = m_in.indexOf('\n')) >= 0;) {
        const QVariantMap o = QJsonDocument::fromJson(m_in.left(end)).object().toVariantMap();
        m_in.remove(0, end + 1);
        if (o.contains(QStringLiteral("raise"))) {
            emit changed();
            continue;
        }
        if (!o.contains(QStringLiteral("page"))) continue;
        const QString before = m_state.value(QStringLiteral("page")).toString();
        m_state = o;
        const QString now = o.value(QStringLiteral("page")).toString();
        if (before != now) m_page.clear();
        if (now != u"ask") m_asking = true;
        m_leftAtStart = o.value(QStringLiteral("left")).toLongLong();
        m_since.start();
        m_left = int(m_leftAtStart);
        if (m_leftAtStart > 0) m_tick.start();
        else m_tick.stop();
        emit leftChanged();
        emit changed();
    }
}

void AskedApp::send(const QVariantMap &what)
{
    if (s_fd < 0) return;
    const QByteArray line = QJsonDocument(QJsonObject::fromVariantMap(what)).toJson(QJsonDocument::Compact) + '\n';
    [[maybe_unused]] const ssize_t n = ::send(s_fd, line.constData(), size_t(line.size()), MSG_NOSIGNAL);
}

QString AskedApp::page() const
{
    if (!m_page.isEmpty()) return m_page;
    const QString p = m_state.value(QStringLiteral("page")).toString();
    return p == u"ask" && !m_asking ? QStringLiteral("start") : p;
}

void AskedApp::show(const QString &page)
{
    m_page.clear();
    if (page == u"start" || page == u"ask") m_asking = page == u"ask";
    else m_page = page;
    emit changed();
}

void AskedApp::makeCode(bool risky)
{
    m_leaving = false;   // (they went on here instead)
    // (the page stays until the desktop says "making": no flash of the question before it)
    send({{"do", "make"}, {"risky", risky}});
}
void AskedApp::newCode() { m_page.clear(); send({{"do", "new"}}); }

void AskedApp::copyWords()
{
    if (number().isEmpty()) return;
    QGuiApplication::clipboard()->setText(friendpictures::words(number(), pictures()));
    emit toast(tr("The code is copied, as words. Send it only to the friend you asked."));
}

void AskedApp::copyLink()
{
    const QString site = m_state.value(QStringLiteral("site")).toString();
    if (site.isEmpty() || number().isEmpty()) return;
    // (behind the "#", which a browser doesn't send to the website)
    QGuiApplication::clipboard()->setText(site + u'#' + number() + u'-' + pictures().join(u'-'));
    emit toast(tr("The link is copied. Send it only to the friend you asked."));
}

void AskedApp::letIn(const QString &may, bool oneWindow, int window)
{
    send({{"do", "let-in"}, {"may", may}, {"window", oneWindow ? window : 0}});
}

void AskedApp::sendAway() { send({{"do", "send-away"}}); }
void AskedApp::lookForWindows() { send({{"do", "windows"}}); }
void AskedApp::putBack(int row) { send({{"do", "put-back"}, {"n", row}}); }
void AskedApp::openSecurity() { zirah::launchDetached({QStringLiteral("zirah-control-panel"), QStringLiteral("--page"), QStringLiteral("security/visits")}, QStringLiteral("zirah-control-panel")); }
void AskedApp::openSharing() { zirah::launchDetached({QStringLiteral("zirah-control-panel"), QStringLiteral("--page"), QStringLiteral("sharing/help")}, QStringLiteral("zirah-control-panel")); }
void AskedApp::openNetwork() { zirah::launchDetached({QStringLiteral("zirah-control-panel"), QStringLiteral("--page"), QStringLiteral("network")}, QStringLiteral("zirah-control-panel")); }

void AskedApp::helpAFriend()
{
    if (m_leaving) return;
    m_leaving = friendwindow::openInstead({QStringLiteral("zirah-friend"), QStringLiteral("--give")}, this, [this] { if (m_leaving) close(); });
}

void AskedApp::cancel()
{
    send({{"do", "cancel"}});
    close();
}

void AskedApp::close()
{
    send({{"do", "close"}});
    QCoreApplication::quit();
}

// Pictures of each page without a friend (ZIRAH_FRIEND_SAMPLE), for the looks
void AskedApp::sample()
{
    const QString kind = s_sample.section(u'-', 0, 0);
    const bool own = kind == u"start" || kind == u"known" || kind == u"stop" || kind == u"sure" || kind == u"how";
    if (own && kind != u"start") m_page = kind;
    m_asking = kind != u"start";
    m_state = {{"page", own ? QStringLiteral("ask") : kind}, {"me", "Anna"}, {"friend", "Sam"}, {"number", "42"},
               {"pictures", QStringList{"teapot", "lantern", "anchor"}}, {"total", 600}, {"far", !s_sample.endsWith(u"-near")}, {"near", true},
               {"farWhy", s_sample.endsWith(u"-near") ? "unreachable" : ""}, {"trouble", s_sample.section(u'-', 1)},
               {"site", s_sample.endsWith(u"-site") ? "https://zirah.example/help" : ""}, {"renewed", s_sample.contains(u"-renewed")},
               {"risky", s_sample.contains(u"-risky")}};
    m_left = 564;
    if (s_sample.endsWith(u"-words"))   // the "Who's responsible" sheet open over the page
        QTimer::singleShot(800, this, [this] { emit wordsWanted(); });
    if (kind == u"door")
        m_state.insert(QStringLiteral("windows"), QVariantList{QVariantMap{{"id", 1}, {"title", tr("Printers")}, {"app", tr("Control Panel")}, {"icon", "zirah-control-panel"}, {"thumb", ""}},
                                                               QVariantMap{{"id", 2}, {"title", QStringLiteral("Letter to the school")}, {"app", tr("Zirah Office")}, {"icon", "zirah-office"}, {"thumb", ""}}});
    if (kind == u"after") {
        const qint64 end = QDateTime(QDate(2026, 12, 18), QTime(15, 29)).toSecsSinceEpoch();
        const auto span = [](const char *k, double from, double to) { return QVariantMap{{"kind", k}, {"from", from}, {"to", to}}; };
        const auto row = [](int n, const QString &at, const char *who, const QString &text, const QString &note, bool changed) {
            return QVariantMap{{"n", n}, {"at", at}, {"who", who}, {"text", text}, {"note", note}, {"changed", changed}, {"back", changed}, {"wasBack", false}};
        };
        m_state.insert(QStringLiteral("after"), QVariantMap{
            {"id", "1"}, {"name", "Sam"}, {"start", end - 1500}, {"end", end}, {"minutes", 25}, {"used", 6}, {"changes", 1}, {"files", 0},
            {"spans", QVariantList{span("point", 0, 0.36), span("use", 0.36, 0.6), span("pause", 0.6, 0.72), span("point", 0.72, 1)}},
            {"marks", QVariantList{QVariantMap{{"at", 0}, {"text", tr("%1 you let %2 in").arg(QStringLiteral("15:04"), QStringLiteral("Sam"))}},
                                   QVariantMap{{"at", 0.36}, {"text", tr("%1 you let %2 use it").arg(QStringLiteral("15:13"), QStringLiteral("Sam"))}},
                                   QVariantMap{{"at", 0.6}, {"text", tr("%1 you paused").arg(QStringLiteral("15:19"))}},
                                   QVariantMap{{"at", 1}, {"text", tr("%1 you pressed Stop").arg(QStringLiteral("15:29"))}}}},
            {"rows", QVariantList{row(0, "15:06", "me", tr("You opened %1").arg(tr("Control Panel")), {}, false),
                                  row(1, "15:15", "friend", tr("%1 changed the paper of “%2” from %3 to %4").arg("Sam", "HP LaserJet", "A5", "A4"), {}, true),
                                  row(2, "15:17", "friend", tr("%1 printed a test page").arg("Sam"), {}, false),
                                  row(3, "15:24", "me", tr("You opened %1").arg(tr("Passwords")), tr("It was covered"), false)}}});
    }
}
