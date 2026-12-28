// SPDX-License-Identifier: GPL-3.0-or-later
#include "friendhelp.h"

#include "friendwire.h"
#include "launchtoken.h"
#include "line.h"
#include "notifications.h"
#include "pictures.h"
#include "professoracts.h"
#include "settings.h"
#include "shell.h"
#include "wayfire.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QQmlEngine>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QScreen>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <csignal>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/xattr.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{
FriendHelp *s_instance = nullptr;
constexpr int kCodeSeconds = 600, kUseSeconds = 600, kMaxMarks = 60, kMaxLine = 3000;
// A code that somebody tried wrongly is made again by itself, a moment later; the third one tried
// wrongly in a row isn't: then somebody keeps guessing
constexpr int kSpoiledMost = 3, kRenewMs = 4000;
// The meeting point's door (src/friend/meeting/README.md) lets one address knock more than four
// times in ten seconds no more: three lines at most in any ten seconds, each knocks once
constexpr int kLines = 3, kLinesMs = 10500;
constexpr quint32 kMaxFrame = 4 << 20;

// Black in the friend's picture as long as they are there: security questions and
// notifications, what was copied, a phone's reply box, and the Travel window (the trip
// password in plain letters, and the names of all passwords), and the on-screen keyboard
// (a password can be typed with it). The top bar's panels are too,
// but for the ones that say nothing about the person (the clock's has the notifications).
const QStringList kCovered{u"zirah-security"_s, u"zirah-clipboard"_s, u"zirah-phone-reply"_s, u"zirah-keyboard"_s, u"org.zirah.Travel"_s};
const QString kPanels = u"zirah-panel"_s;
const QSet<QString> kOpenPanels{u"quick"_s, u"look"_s, u"appmenu"_s, u"capture"_s, u"cast"_s, u"casting"_s, u"media"_s, u"typing"_s, u"timers"_s};
// Always black: what capture/plugin.cpp keeps out by itself
const QSet<QString> kSecretApps{u"org.zirah.Passwords"_s, u"zirah-keyring"_s, u"zirah-keyring-prompt"_s, u"org.zirah.KeyringPrompt"_s, u"org.zirah.Travel"_s};

QString program(const char *own, const QString &installed)
{
    // (a build folder's, for development)
    const QString path = qEnvironmentVariable(own);
    return !path.isEmpty() && !QCoreApplication::applicationDirPath().startsWith(u"/usr/") ? path : installed;
}

QString lpoptions() { return QDir::homePath() + u"/.cups/lpoptions"_s; }

// The printer this person chose as the first one ("Default NAME", as lpoptions -d writes it)
QString defaultPrinter()
{
    QFile f(lpoptions());
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    for (const QString &line : QString::fromUtf8(f.read(256 * 1024)).split(u'\n')) {
        const QStringList w = line.simplified().split(u' ');
        if (w.size() >= 2 && w[0].compare(u"Default", Qt::CaseInsensitive) == 0) return w[1].section(u'/', 0, 0);
    }
    return {};
}

bool setDefaultPrinter(const QString &name)
{
    QFile f(lpoptions());
    QStringList lines;
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) lines = QString::fromUtf8(f.read(256 * 1024)).split(u'\n', Qt::SkipEmptyParts);
    f.close();
    bool there = name.isEmpty();
    for (QString &line : lines) {
        const QString t = line.trimmed(), first = t.section(u' ', 0, 0);
        const bool isDefault = first.compare(u"Default", Qt::CaseInsensitive) == 0;
        if (!isDefault && first.compare(u"Dest", Qt::CaseInsensitive) != 0) continue;
        const QString rest = t.mid(first.size());
        const bool it = !there && rest.simplified().section(u' ', 0, 0) == name;
        if (it) there = true;
        if (it || isDefault) line = (it ? u"Default"_s : u"Dest"_s) + rest;
    }
    if (!there) lines << u"Default "_s + name;
    QDir().mkpath(QFileInfo(lpoptions()).path());
    QSaveFile out(lpoptions());
    return out.open(QIODevice::WriteOnly | QIODevice::Text) && out.write((lines.join(u'\n') + u'\n').toUtf8()) >= 0 && out.commit();
}

QString freeName(const QString &dir, const QString &name)
{
    const QFileInfo fi(name);
    const QString base = fi.completeBaseName(), suffix = fi.suffix().isEmpty() ? QString() : u'.' + fi.suffix();
    QString path = dir + u'/' + name;
    for (int i = 2; i < 1000 && QFileInfo::exists(path); ++i) path = dir + u'/' + base + u" (%1)"_s.arg(i) + suffix;
    return path;
}

constexpr char kArriving[] = "user.zirah.arriving";   // on a file that isn't whole yet
void note(const QString &path, const char *key, const QString &value)
{
    const QByteArray v = value.toUtf8();
    ::setxattr(QFile::encodeName(path).constData(), key, v.constData(), size_t(v.size()), 0);
}
}

FriendHelp::FriendHelp(QObject *parent) : QObject(parent), m_ipc(new WayfireIpc(this))
{
    s_instance = this;
    connect(m_ipc, &WayfireIpc::connectedChanged, this, [this] {
        if (!m_ipc->connected()) {
            if (m_may == u"use") endUse(u"mine"_s);   // (the compositor took the mouse back itself)
            m_bindingId = 0;
            return;
        }
        m_ipc->call(u"zirah-friend/watch"_s);
        cover(live());   // (a desktop that crashed during a visit leaves nothing covered)
        bindKey(m_wantKey);
    });
    connect(m_ipc, &WayfireIpc::event, this, [this](const QString &name, const QJsonObject &data) {
        if (name == u"zirah-friend/over") endUse(data[u"why"].toString());
        else if (name == u"command-binding" && m_bindingId && qint64(data[u"binding-id"].toDouble()) == m_bindingId) stop();
    });
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, [this] {
        lookForChanges();
        emit tick();
    });
    m_area.setInterval(300);
    connect(&m_area, &QTimer::timeout, this, &FriendHelp::askArea);
    m_askTimer.setSingleShot(true);
    connect(&m_askTimer, &QTimer::timeout, this, [this] { answer(false); });
    m_marksTimer.setSingleShot(true);
    m_marksTimer.setInterval(60000);
    connect(&m_marksTimer, &QTimer::timeout, this, [this] { clearMarks(true); });
    m_backTimer.setSingleShot(true);
    m_backTimer.setInterval(6000);
    connect(&m_backTimer, &QTimer::timeout, this, [this] {
        m_backNow = false;
        emit changed();
    });
    m_saveTimer.setInterval(10000);
    connect(&m_saveTimer, &QTimer::timeout, this, &FriendHelp::writeDown);
    m_later.setSingleShot(true);
    connect(&m_later, &QTimer::timeout, this, &FriendHelp::startLine);
    // After a desktop that went down during a visit: its record says so, and what had
    // arrived of a file goes
    friendhelp::VisitBook::finish(now());
    const QDir downloads(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    for (const QFileInfo &f : downloads.entryInfoList({u"*.part"_s}, QDir::Files | QDir::NoSymLinks)) {
        if (::getxattr(QFile::encodeName(f.filePath()).constData(), kArriving, nullptr, 0) > 0) QFile::remove(f.filePath());
    }
}

FriendHelp::~FriendHelp()
{
    stopMirror();
    delete m_line;
    if (m_fd >= 0) ::close(m_fd);
    if (s_instance == this) s_instance = nullptr;
}

FriendHelp *FriendHelp::instance() { return s_instance; }

FriendHelp *FriendHelp::create(QQmlEngine *, QJSEngine *)
{
    // The program's child, so its destructor still stops the mirror and closes the line at the end
    if (!s_instance) new FriendHelp(QCoreApplication::instance());
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

qint64 FriendHelp::now() const { return QDateTime::currentSecsSinceEpoch(); }
int FriendHelp::minutes() const { return m_visit.start ? int((now() - m_visit.start) / 60) : 0; }
int FriendHelp::useLeft() const { return m_may == u"use" && m_useSince.isValid() ? int(std::max<qint64>(0, kUseSeconds - m_useSince.elapsed() / 1000)) : 0; }
//: The key that stops a friend's visit
QString FriendHelp::stopKeys() const { return tr("Super + Esc"); }

void FriendHelp::setState(const QString &s)
{
    // (a new start: how this one started is asked again)
    if (s.isEmpty() || s == u"ask") m_risky = false;
    m_state = s;
    emit changed();
    pushState();
}

// ---- the window ------------------------------------------------------------------

void FriendHelp::open()
{
    if (m_state.isEmpty()) setState(u"ask"_s);
    if (live()) return;   // (its bar is on the screen)
    showWindow();
}

void FriendHelp::showWindow()
{
    if (m_window && m_window->state() != QProcess::NotRunning) {
        // Already there: it comes forward
        const qint64 pid = m_window->processId();
        if (ShellController *c = ShellController::instance())
            for (const QVariant &v : c->windows())
                if (v.toMap().value(u"pid"_s).toLongLong() == pid) c->focusWindow(v.toMap().value(u"id"_s).toInt());
        toWindow({{"raise", true}});
        return;
    }
    closeWindow();
    int fds[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) != 0) return;
    m_fd = fds[0];
    ::fcntl(m_fd, F_SETFL, ::fcntl(m_fd, F_GETFL) | O_NONBLOCK);
    const int theirs = fds[1];
    auto *p = new QProcess(this);
    m_window = p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(u"ZIRAH_FRIEND_FD"_s, QString::number(theirs));
    env.remove(u"XDG_ACTIVATION_TOKEN"_s);
    // (what the desktop set for itself, main.cpp: its surfaces are layers, and drawn without a graphics card; this is a window)
    for (const char *own : {"QT_WAYLAND_SHELL_INTEGRATION", "QT_QUICK_BACKEND"}) env.remove(QString::fromLatin1(own));
    if (const QString token = zirah::launchToken(); !token.isEmpty()) env.insert(u"XDG_ACTIVATION_TOKEN"_s, token);
    p->setProcessEnvironment(env);
    p->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    p->setStandardOutputFile(QProcess::nullDevice());
    p->setChildProcessModifier([theirs] { ::fcntl(theirs, F_SETFD, 0); });
    connect(p, &QProcess::finished, this, [this, p] {
        p->deleteLater();
        if (m_window != p) return;
        closeWindow();
        // Gone without a word (it crashed, or somebody ended it): a code or a question
        // nobody can see isn't left alive. A visit goes on: its bar is the desktop's.
        if (!live()) {
            dropLine();
            setState(QString());
        }
    });
    p->start(program("ZIRAH_FRIEND_WINDOW", u"/usr/bin/zirah-friend"_s), {u"--asked"_s});
    ::close(theirs);
    m_heard = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
    connect(m_heard, &QSocketNotifier::activated, this, &FriendHelp::readWindow);
    pushState();
}

void FriendHelp::closeWindow()
{
    delete m_heard;
    m_heard = nullptr;
    if (m_fd >= 0) ::close(m_fd);   // (it quits at that)
    m_fd = -1;
    m_windowIn.clear();
    m_window = nullptr;
}

void FriendHelp::readWindow()
{
    char buffer[4096];
    for (;;) {
        const ssize_t n = ::read(m_fd, buffer, sizeof buffer);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            if (n == 0) m_heard->setEnabled(false);
            break;
        }
        m_windowIn.append(buffer, n);
        if (m_windowIn.size() > 64 * 1024) m_windowIn.clear();
    }
    for (qsizetype end; (end = m_windowIn.indexOf('\n')) >= 0;) {
        const QVariantMap o = QJsonDocument::fromJson(m_windowIn.left(end)).object().toVariantMap();
        m_windowIn.remove(0, end + 1);
        fromWindow(o);
    }
}

void FriendHelp::toWindow(const QVariantMap &o)
{
    if (m_fd < 0) return;
    QByteArray line = QJsonDocument(QJsonObject::fromVariantMap(o)).toJson(QJsonDocument::Compact) + '\n';
    while (!line.isEmpty()) {
        const ssize_t n = ::send(m_fd, line.constData(), size_t(line.size()), MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;   // (full or gone: the next whole state says it all again)
        line.remove(0, n);
    }
}

void FriendHelp::pushState()
{
    if (m_fd < 0 || m_state.isEmpty()) return;
    const friendhelp::Settings s = friendhelp::load();
    QVariantMap o{{"page", m_state}, {"me", s.name}, {"friend", m_visit.name}, {"trouble", m_trouble}, {"total", kCodeSeconds}};
    if (m_state == u"making" || m_state == u"code") o.insert(u"renewed"_s, m_renewed);
    if (m_risky) o.insert(u"risky"_s, true);
    if (m_state == u"code") {
        o.insert(u"number"_s, m_number);
        o.insert(u"pictures"_s, m_pictures);
        o.insert(u"left"_s, std::max<qint64>(0, kCodeSeconds - m_codeAge.elapsed() / 1000));
        o.insert(u"far"_s, m_far);
        o.insert(u"near"_s, m_near);
        o.insert(u"farWhy"_s, m_farWhy);
        // A friend without Zirah helps in a browser, when the code works from another home
        if (m_far && !s.page.isEmpty()) o.insert(u"site"_s, s.page);
    }
    if (m_state == u"door") o.insert(u"windows"_s, m_windowsList);
    if (m_state == u"after") o.insert(u"after"_s, m_visit.view());
    toWindow(o);
}

void FriendHelp::fromWindow(const QVariantMap &o)
{
    const QString what = o.value(u"do"_s).toString();
    if (what == u"make" || what == u"new") {
        if (live()) return;
        // How it started, as the person answered: after a call or a message, the slow way,
        // and the friend may see and point only. A new code keeps what the first one was
        if (what == u"make") m_risky = o.value(u"risky"_s).toBool();
        makeCode(false);
    } else if (what == u"let-in") {
        if (m_state == u"door") letIn(o.value(u"may"_s).toString(), o.value(u"window"_s).toInt());
    } else if (what == u"windows") {
        sendWindows(true);
    } else if (what == u"put-back") {
        if (m_state == u"after") putBack(m_visit.id, o.value(u"n"_s).toInt());
    } else if (what == u"send-away" || what == u"cancel" || what == u"close") {
        if (live()) return;
        dropLine();
        setState(what == u"send-away" ? u"ask"_s : QString());
        if (what == u"send-away") return;
        QDir(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + u"/zirah-friend-windows"_s).removeRecursively();
        closeWindow();
    }
}

// What could be shown instead of the whole screen. Pictures of them come after the list,
// from the program that may take them (what's covered comes out black).
void FriendHelp::sendWindows(bool withPictures)
{
    ShellController *c = ShellController::instance();
    if (!c) return;
    QVariantList list;
    QStringList ids;
    for (const QVariant &v : c->windows()) {
        const QVariantMap w = v.toMap();
        const QString app = w.value(u"appId"_s).toString();
        if (app == u"org.zirah.Friend" || kSecretApps.contains(app) || w.value(u"minimized"_s).toBool() || list.size() >= 24) continue;
        list << QVariantMap{{"id", w.value(u"id"_s)}, {"title", w.value(u"title"_s)}, {"app", w.value(u"name"_s)}, {"icon", w.value(u"icon"_s)}, {"thumb", QString()}};
        ids << w.value(u"id"_s).toString();
    }
    m_windowsList = list;
    pushState();
    if (!withPictures || ids.isEmpty()) return;
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + u"/zirah-friend-windows"_s;
    QDir().mkpath(dir);
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    auto *p = new QProcess(this);
    p->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    connect(p, &QProcess::errorOccurred, p, &QObject::deleteLater);
    connect(p, &QProcess::finished, this, [this, p, dir] {
        p->deleteLater();
        if (m_state != u"door") return;
        const QString round = QString::number(QDateTime::currentMSecsSinceEpoch());
        for (QVariant &v : m_windowsList) {
            QVariantMap w = v.toMap();
            const QString f = dir + u'/' + w.value(u"id"_s).toString() + u".png"_s;
            if (QFileInfo::exists(f)) w.insert(u"thumb"_s, QUrl::fromLocalFile(f).toString() + u'?' + round);
            v = w;
        }
        pushState();
    });
    p->start(program("ZIRAH_CAST_MIRROR", u"/usr/libexec/zirah-cast-mirror"_s), {u"--thumbnails"_s, ids.join(u','), u"--dir"_s, dir});
}

// ---- the code and the line ----------------------------------------------------------

void FriendHelp::makeCode(bool byItself)
{
    dropLine();
    m_visit = {};
    m_trouble.clear();
    m_number.clear();
    m_pictures.clear();
    m_linked = false;
    if (!byItself) m_spoiled = 0;   // (the person makes one: they start again)
    m_renewed = byItself;
    setState(u"making"_s);
    m_codeAge.start();
    // Its turn: after a wrong try a moment first, and never more than three lines in ten seconds
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    while (!m_lineStarts.isEmpty() && m_lineStarts.first() <= now - kLinesMs) m_lineStarts.removeFirst();
    qint64 wait = m_lineStarts.size() >= kLines ? m_lineStarts.at(m_lineStarts.size() - kLines) + kLinesMs - now : 0;
    if (byItself) wait = std::max<qint64>(wait, kRenewMs);
    if (wait > 0) m_later.start(int(wait));
    else startLine();
}

void FriendHelp::startLine()
{
    if (m_state != u"making" || m_line) return;
    m_lineStarts << QDateTime::currentMSecsSinceEpoch();
    const friendhelp::Settings s = friendhelp::load();
    m_pictures = friendpictures::three();
    m_line = new FriendLine(friendwire::From::Friend, this);
    connect(m_line, &FriendLine::told, this, &FriendHelp::told);
    connect(m_line, &FriendLine::said, this, &FriendHelp::said);
    connect(m_line, &FriendLine::bytesCame, this, &FriendHelp::fileBytes);
    connect(m_line, &FriendLine::over, this, &FriendHelp::over);
    m_codeAge.start();
    m_line->start(QJsonObject{{"do", "host"}, {"pictures", m_pictures.join(u'-')}, {"name", s.name}, {"meeting", s.apart ? s.meeting : QString()},
                              {"finder", s.apart ? s.finder : QString()}, {"lan", true}, {"port", friendhelp::kPort}, {"seconds", kCodeSeconds}});
    m_farWhy = s.apart ? QString() : u"off"_s;
}

void FriendHelp::dropLine()
{
    m_later.stop();
    if (!m_line) return;
    FriendLine *l = m_line;
    m_line = nullptr;
    l->disconnect(this);
    l->end();
    // (it closes its mailbox first; after 8 seconds it's ended, whatever it does)
    QTimer::singleShot(10000, l, &QObject::deleteLater);
}

void FriendHelp::told(const QJsonObject &o)
{
    const QString is = o[u"is"].toString();
    if (is == u"code" && m_state == u"making") {
        m_number = o[u"number"].toString();
        m_far = o[u"far"].toBool();
        m_near = o[u"near"].toBool(true);
        if (!m_far && m_farWhy.isEmpty()) m_farWhy = o[u"why"].toString() == u"refused" ? u"refused"_s : u"unreachable"_s;
        m_codeAge.start();
        setState(u"code"_s);
    } else if (is == u"far") {
        m_far = o[u"far"].toBool();
        if (!m_far) m_farWhy = u"unreachable"_s;
        pushState();
    } else if (is == u"proved") {
        m_visit.name = o[u"name"].toString();
        m_visit.near = o[u"near"].toBool();
    } else if (is == u"linked" && (m_state == u"code" || m_state == u"making") && !m_visit.name.isEmpty()) {
        m_linked = true;
        m_spoiled = 0;
        m_renewed = false;
        m_pictures.clear();   // used up
        m_number.clear();
        sendWindows(false);
        setState(u"door"_s);
        showWindow();
    } else if (is == u"key") {
        if (m_mirror) m_mirror->write("key\n");
    } else if (is == u"rate") {
        if (m_mirror) m_mirror->write("rate " + QByteArray::number(std::clamp(o[u"kbps"].toInt(), 100, 8000)) + '\n');
    } else if (is == u"shaky" || is == u"steady") {
        m_shaky = is == u"shaky";
        emit changed();
    }
}

void FriendHelp::over(const QString &why)
{
    FriendLine *l = m_line;
    m_line = nullptr;
    if (l) QTimer::singleShot(3000, l, &QObject::deleteLater);
    if (live()) {
        endVisit(why == u"bye" ? u"left"_s : u"lost"_s);
        return;
    }
    static const QSet<QString> known{u"wrong"_s, u"expired"_s, u"blocked"_s, u"refused"_s, u"unreachable"_s, u"rubbish"_s, u"setup"_s, u"crashed"_s};
    m_trouble = known.contains(why) ? why : why == u"nobody" || why == u"used" ? u"wrong"_s : u"lost"_s;
    m_pictures.clear();
    m_number.clear();
    if (m_state.isEmpty() || m_state == u"after") return;
    // Somebody tried the code that was out with a wrong one (a stranger, or a word heard wrongly):
    // here's a new one by itself, which the window says. The third in a row: somebody keeps trying
    if (m_trouble == u"wrong" && m_state == u"code") {
        if (++m_spoiled < kSpoiledMost) {
            makeCode(true);
            showWindow();   // (to be read out again)
            return;
        }
        m_trouble = u"guessing"_s;
    }
    setState(u"trouble"_s);
    showWindow();
}

void FriendHelp::letIn(const QString &wanted, int view)
{
    if (!m_line || !m_linked || (wanted != u"see" && wanted != u"point" && wanted != u"use")) return;
    const QString may = m_risky && wanted == u"use" ? u"point"_s : wanted;   // (the window doesn't offer it then)
    m_base = may == u"see" ? may : u"point"_s;
    m_may = m_base;
    m_view = view;
    m_visit.window.clear();
    if (view) {
        for (const QVariant &v : std::as_const(m_windowsList))
            if (v.toMap().value(u"id"_s).toInt() == view) m_visit.window = v.toMap().value(u"title"_s).toString().simplified().left(80);
        if (m_visit.window.isEmpty()) return;   // (it isn't there any more: never the whole screen instead)
    }
    m_visit.id = QDateTime::currentDateTime().toString(u"yyyyMMdd-hhmmss-"_s) + QString::number(QRandomGenerator::system()->generate() & 0xffffff, 16);
    m_visit.start = m_visit.end = now();
    m_visit.mark(u"in"_s, now());
    m_visit.part(m_base, now());
    m_paused = m_gone = m_backNow = m_shaky = false;
    m_asks.clear();
    m_covered.clear();
    m_size.clear();
    m_mirrorFails = 0;
    m_lastAsked.invalidate();
    setState(u"live"_s);
    m_tick.start();
    m_saveTimer.start();
    watchChanges(true);
    bindKey(true);
    // Nothing is shown before everything that's never shown is covered
    FriendLine *line = m_line;
    cover(true, [this, line, may](bool done) {
        if (!live() || m_line != line) return;
        if (!done) {
            qWarning("zirah-shell: the private windows can't be covered: the friend isn't let in");
            endVisit(u"setup"_s);
            return;
        }
        writeDown();   // (before they see anything)
        m_line->say({{"t", "hello"}, {"s", friendhelp::load().name}, {"may", m_base}});
        startMirror();
        askArea();
        m_area.start();
        if (may == u"use") lendMouse();
    });
}

// The visit so far, so that it's on record even when the desktop goes down in the middle
void FriendHelp::writeDown()
{
    if (!live()) return;
    friendhelp::Visit v = m_visit;
    v.end = now();
    friendhelp::VisitBook::save(v, now());
}

void FriendHelp::stop()
{
    if (!live()) return;
    endVisit(u"stop"_s);   // (the line says goodbye)
}

void FriendHelp::endVisit(const QString &how)
{
    if (!live()) return;
    endUse(how);
    dropLine();
    stopMirror();
    m_tick.stop();
    m_area.stop();
    m_saveTimer.stop();
    m_askTimer.stop();
    m_asks.clear();
    fileEnded(false);
    clearMarks(false);
    lookForChanges();
    watchChanges(false);
    bindKey(false);
    m_visit.end = now();
    m_visit.mark(how, now());
    const bool never = how == u"setup";   // (they weren't let in after all: there was no visit)
    if (!never) friendhelp::VisitBook::save(m_visit, now());
    // (a moment later: the last picture is surely gone by then)
    QTimer::singleShot(1000, this, [this] { if (!live()) cover(false); });
    m_trouble = never ? how : QString();
    setState(never ? u"trouble"_s : u"after"_s);
    showWindow();
}

// ---- what the friend says --------------------------------------------------------------

void FriendHelp::said(const QJsonObject &m)
{
    const QString t = m[u"t"].toString();
    if (!live()) return;   // ("bye" comes as the line's end)
    if (t == u"ask") return askFor(u"use"_s);
    if (t == u"give") return endUse(u"given"_s);
    if (t == u"file") return fileAsked(m);
    if (t == u"file-end" || t == u"file-off") {
        if (m[u"id"].toInt() != m_file.id) return;
        if (m_asks == u"file") {
            m_asks.clear();
            m_fileView.clear();
            m_file = {};
            m_askTimer.stop();
            emit changed();
            return;
        }
        fileEnded(t == u"file-end");
        return;
    }
    if (m_may == u"see" || m_paused || m_gone) return;
    const QPointF at(m[u"x"].toDouble(), m[u"y"].toDouble());
    if (t == u"at") {
        m_pointing = true;
        m_pointer = at;
        emit pointerMoved();
    } else if (t == u"away") {
        m_pointing = false;
        emit pointerMoved();
    } else if (t == u"draw") {
        Mark k{u"line"_s, m[u"id"].toInt(), {}, {}};
        const QJsonArray p = m[u"p"].toArray();
        for (qsizetype i = 0; i + 1 < p.size(); i += 2) k.points << QPointF(p[i].toDouble(), p[i + 1].toDouble());
        addMark(k, true);
    } else if (t == u"ring") {
        addMark({u"ring"_s, m[u"id"].toInt(), {at}, {}}, false);
    } else if (t == u"note") {
        addMark({u"note"_s, m[u"id"].toInt(), {at}, m[u"s"].toString()}, false);
    } else if (t == u"clear") {
        clearMarks(false);
    } else if (m_may == u"use" && (t == u"move" || t == u"button" || t == u"wheel" || t == u"key")) {
        if (t == u"button" || t == u"key") m_lastInput.start();
        if (m_pointing) {   // (their own pointer is the real one now)
            m_pointing = false;
            emit pointerMoved();
        }
        m_ipc->call(u"zirah-friend/input"_s, m);
    }
}

void FriendHelp::askFor(const QString &what)
{
    if (m_may == u"use" || m_asks == what) return;
    // While something else is asked, the screen is paused, or just after a "no": no.
    // After a call or a message, never: the person isn't even asked
    if (m_risky || !m_asks.isEmpty() || m_paused || m_gone || (m_lastAsked.isValid() && m_lastAsked.elapsed() < 20000)) {
        m_line->say({{"t", "may"}, {"may", "no"}});
        return;
    }
    m_asks = what;
    m_askTimer.start(90000);
    emit changed();
}

void FriendHelp::answer(bool yes)
{
    const QString what = m_asks;
    if (!live() || what.isEmpty()) return;
    m_asks.clear();
    m_askTimer.stop();
    if (what == u"use") {
        if (yes) lendMouse();
        else {
            m_lastAsked.start();
            if (m_line) m_line->say({{"t", "may"}, {"may", "no"}});
        }
    } else {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
        bool ok = yes && QDir().mkpath(dir) && QStorageInfo(dir).bytesAvailable() > m_file.size + (64 << 20);
        if (ok) {
            m_file.path = freeName(dir, m_file.name) + u".part"_s;
            m_file.to = std::make_unique<QFile>(m_file.path);
            ok = m_file.to->open(QIODevice::WriteOnly | QIODevice::NewOnly);
            if (ok) note(m_file.path, kArriving, u"friend"_s);
        }
        if (ok) {
            m_fileView = {{"name", m_file.name}, {"size", m_file.size}, {"percent", 0}};
            if (m_line) m_line->fileYes(m_file.id, m_file.size);
        } else {
            if (m_line) m_line->say({{"t", "file-no"}, {"id", m_file.id}});
            m_file = {};
            m_fileView.clear();
        }
    }
    emit changed();
}

void FriendHelp::fileAsked(const QJsonObject &m)
{
    const int id = m[u"id"].toInt();
    // (after a call or a message, no files either: a program sent then is how they come back)
    if (m_risky || m_file.id >= 0 || !m_asks.isEmpty() || m_paused || m_gone) {
        m_line->say({{"t", "file-no"}, {"id", id}});
        return;
    }
    m_file = {};
    m_file.id = id;
    m_file.name = m[u"s"].toString();
    m_file.size = m[u"len"].toInteger();
    m_fileView = {{"name", m_file.name}, {"size", m_file.size}};
    m_asks = u"file"_s;
    m_askTimer.start(90000);
    emit changed();
}

void FriendHelp::fileBytes(const QByteArray &piece)
{
    if (!m_file.to) return;
    if (m_file.got + piece.size() > m_file.size || m_file.to->write(piece) != piece.size()) {
        if (m_line) m_line->say({{"t", "file-no"}, {"id", m_file.id}});
        fileEnded(false);
        return;
    }
    m_file.got += piece.size();
    const int percent = m_file.size ? int(m_file.got * 100 / m_file.size) : 100;
    if (percent != m_fileView.value(u"percent"_s).toInt()) {
        m_fileView.insert(u"percent"_s, percent);
        emit changed();
    }
}

void FriendHelp::fileEnded(bool whole)
{
    if (m_file.id < 0) return;
    Incoming f = std::move(m_file);
    m_file = {};
    m_fileView.clear();
    if (f.to) {
        const bool written = f.to->flush();
        f.to->close();
        const QString path = freeName(QFileInfo(f.path).path(), f.name);
        if (whole && written && f.got == f.size) {
            // Where it came from, as Files, Office and "Open it just this once" read it
            // (before it has its name: nobody sees it without)
            note(f.path, "user.zirah.via", u"friend"_s);
            note(f.path, "user.zirah.from", m_visit.name);
            note(f.path, "user.zirah.saved-by", u"Help from a friend"_s);
            ::removexattr(QFile::encodeName(f.path).constData(), kArriving);
            note(f.path, "user.zirah.downloaded", QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        }
        if (whole && written && f.got == f.size && QFile::rename(f.path, path)) {
            if (m_line) m_line->say({{"t", "file-done"}, {"id", f.id}});
            m_visit.row({now(), true, u"file"_s, {QFileInfo(path).fileName()}, {}, false, false});
            writeDown();
        } else {
            QFile::remove(f.path);
            if (whole && m_line) m_line->say({{"t", "file-no"}, {"id", f.id}});
        }
    }
    emit changed();
}

// ---- pointing -----------------------------------------------------------------------------

void FriendHelp::addMark(const Mark &m, bool more)
{
    if (m.points.isEmpty()) return;
    const auto it = std::find_if(m_marks.begin(), m_marks.end(), [&](const Mark &x) { return x.id == m.id && x.kind == m.kind; });
    if (it == m_marks.end()) {
        if (m_marks.size() >= kMaxMarks) m_marks.removeFirst();
        m_marks << m;
    } else if (more) {
        if (it->points.size() < kMaxLine) it->points << m.points;
    } else *it = m;
    m_marksTimer.start();
    emit marksChanged();
}

void FriendHelp::clearMarks(bool tell)
{
    m_marksTimer.stop();
    if (m_pointing && !tell) {
        m_pointing = false;
        emit pointerMoved();
    }
    if (m_marks.isEmpty()) return;
    m_marks.clear();
    emit marksChanged();
    if (tell && m_line) m_line->say({{"t", "clear"}});
}

// On the main screen, in its own points
QVariantList FriendHelp::marks() const
{
    QVariantList out;
    const auto place = [this](QPointF p) { return QPointF(m_box.x() + p.x() * m_box.width(), m_box.y() + p.y() * m_box.height()); };
    for (const Mark &m : m_marks) {
        QVariantMap o{{"kind", m.kind}, {"text", m.text}};
        const QPointF at = place(m.points.first());
        o.insert(u"x"_s, at.x());
        o.insert(u"y"_s, at.y());
        if (m.kind == u"line") {
            QVariantList p;
            for (const QPointF &q : m.points) {
                const QPointF a = place(q);
                p << a.x() << a.y();
            }
            o.insert(u"points"_s, p);
        } else if (m.kind == u"ring") {
            o.insert(u"w"_s, m_box.width() * 0.17);
        }
        out << o;
    }
    return out;
}

// ---- the picture ----------------------------------------------------------------------------

void FriendHelp::startMirror()
{
    ShellController *c = ShellController::instance();
    if (!live() || m_mirror || !c) return;
    auto *p = new QProcess(this);
    m_mirror = p;
    m_mirrorIn.clear();
    m_mirrorPaused = false;
    p->setProcessChannelMode(QProcess::SeparateChannels);
    p->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    connect(p, &QProcess::readyReadStandardOutput, this, &FriendHelp::readMirror);
    connect(p, &QProcess::finished, this, [this, p] {
        p->deleteLater();
        if (m_mirror != p) return;
        m_mirror = nullptr;
        if (!live() || m_gone) return;
        if (++m_mirrorFails > 4) endVisit(u"lost"_s);
        else QTimer::singleShot(500 * m_mirrorFails, this, &FriendHelp::startMirror);   // (a screen that changed its size, a window that closed: askArea says)
    });
    QStringList args{u"--format"_s, u"vp8"_s, u"--fps"_s, u"15"_s, u"--label"_s, m_visit.name};
    if (m_view) args << u"--view"_s << QString::number(m_view);
    else args << u"--output"_s << c->mainScreen();
    p->start(program("ZIRAH_CAST_MIRROR", u"/usr/libexec/zirah-cast-mirror"_s), args);
    applyPause();
}

void FriendHelp::stopMirror()
{
    if (!m_mirror) return;
    QProcess *p = m_mirror;
    m_mirror = nullptr;
    p->disconnect(this);
    connect(p, &QProcess::finished, p, &QObject::deleteLater);
    p->terminate();
    QTimer::singleShot(2000, p, [p] { p->kill(); });
}

void FriendHelp::applyPause()
{
    const bool want = m_paused || m_gone;
    if (!m_mirror || m_mirrorPaused == want) return;
    if (m_mirror->state() != QProcess::Running) {
        connect(m_mirror, &QProcess::started, this, &FriendHelp::applyPause, Qt::SingleShotConnection);
        return;
    }
    m_mirrorPaused = want;
    ::kill(pid_t(m_mirror->processId()), SIGUSR1);
    if (!want) m_mirror->write("key\n");
}

void FriendHelp::readMirror()
{
    if (!m_mirror) return;
    m_mirrorIn += m_mirror->readAllStandardOutput();
    qsizetype at = 0;
    while (m_mirrorIn.size() - at >= 8) {
        const quint32 n = qFromLittleEndian<quint32>(m_mirrorIn.constData() + at), ms = qFromLittleEndian<quint32>(m_mirrorIn.constData() + at + 4);
        if (n == 0 || n > kMaxFrame) {
            m_mirrorIn.clear();
            m_mirror->kill();
            return;
        }
        if (m_mirrorIn.size() - at - 8 < qsizetype(n)) break;
        const QByteArray vp8 = m_mirrorIn.mid(at + 8, n);
        at += 8 + n;
        if (!live() || m_paused || m_gone || !m_line) continue;   // (one that was on its way)
        m_mirrorFails = 0;
        // A whole picture begins with its size (RFC 6386, 9.1)
        const auto *b = reinterpret_cast<const uchar *>(vp8.constData());
        if (vp8.size() > 10 && !(b[0] & 1) && b[3] == 0x9d && b[4] == 0x01 && b[5] == 0x2a) {
            const int w = (b[6] | b[7] << 8) & 0x3fff, h = (b[8] | b[9] << 8) & 0x3fff;
            const QString size = u"%1x%2"_s.arg(w).arg(h);
            if (size != m_size && w > 0 && h > 0) {
                m_size = size;
                m_line->say({{"t", "size"}, {"x", w}, {"y", h}});
            }
        }
        if (!m_line->picture(ms, vp8) && (!m_lastKeyFrame.isValid() || m_lastKeyFrame.elapsed() > 1500)) {
            // The line is behind: pictures were left out, so the next one has to be whole
            m_lastKeyFrame.start();
            m_mirror->write("key\n");
        }
    }
    m_mirrorIn.remove(0, at);
}

void FriendHelp::askArea()
{
    ShellController *c = ShellController::instance();
    if (!live() || m_areaAsked || !c || !m_ipc->connected()) return;
    m_areaAsked = true;
    m_ipc->call(u"zirah-friend/area"_s, m_view ? QJsonObject{{"view", m_view}} : QJsonObject{{"output", c->mainScreen()}}, [this](const QJsonObject &r) {
        m_areaAsked = false;
        if (live()) readArea(r[u"result"].toObject());
    });
}

void FriendHelp::readArea(const QJsonObject &r)
{
    ShellController *c = ShellController::instance();
    if (r.contains(u"error") || !c) return;
    if (r[u"gone"].toBool()) {
        // The one window was closed. The friend sees nothing; the whole screen is never shown instead
        if (m_view && !m_gone) {
            m_gone = true;
            endUse(u"mine"_s);
            applyPause();
            clearMarks(true);
            if (m_line) m_line->say({{"t", "paused"}, {"on", true}});
            emit changed();
        }
        return;
    }
    QRectF box(r[u"x"].toDouble(), r[u"y"].toDouble(), r[u"w"].toDouble(), r[u"h"].toDouble());
    for (QScreen *s : QGuiApplication::screens())
        if (s->name() == c->mainScreen()) box.translate(-s->geometry().topLeft());
    if (box != m_box) {
        m_box = box;
        emit marksChanged();
        emit pointerMoved();
    }
    QJsonArray flat;
    for (const QJsonValue &v : r[u"covered"].toArray())
        for (const QJsonValue &n : v.toArray()) flat << std::round(std::clamp(n.toDouble(), 0.0, 1.0) * 10000) / 10000;
    if (r[u"locked"].toBool()) flat = QJsonArray{0, 0, 1, 1};
    const QString said = QString::fromUtf8(QJsonDocument(flat).toJson(QJsonDocument::Compact));
    if (said != m_covered && m_line && !(m_covered.isEmpty() && flat.isEmpty())) {
        m_covered = said;
        m_line->say({{"t", "covered"}, {"r", flat}});
    }
}

// ---- what they may --------------------------------------------------------------------------

void FriendHelp::pause(bool on)
{
    if (!live() || m_gone || on == m_paused) return;
    if (on) {
        endUse(u"pause"_s);
        clearMarks(true);
    }
    m_paused = on;
    applyPause();
    if (m_line) m_line->say({{"t", "paused"}, {"on", on}});
    m_visit.mark(on ? u"pause"_s : u"on"_s, now());
    m_visit.part(on ? u"pause"_s : m_may, now());
    emit changed();
}

void FriendHelp::letPoint()
{
    if (!live() || m_may != u"see" || m_paused) return;
    m_base = u"point"_s;
    setMay(m_base);
}

void FriendHelp::setMay(const QString &may, int seconds)
{
    m_may = may;
    QJsonObject m{{"t", "may"}, {"may", may}};
    if (seconds) m.insert(u"len"_s, seconds);
    if (m_line) m_line->say(m);
    if (!m_paused) m_visit.part(may, now());
    emit changed();
    emit tick();
}

void FriendHelp::lendMouse()
{
    if (!live() || m_risky || m_may == u"use" || m_paused || m_gone) return;
    if (m_asks == u"use") {
        m_asks.clear();
        m_askTimer.stop();
    }
    m_backNow = false;
    m_ipc->call(u"zirah-friend/use"_s, {{"seconds", kUseSeconds}}, [this](const QJsonObject &r) {
        if (!live()) return;
        if (r.contains(u"error") || m_paused || m_gone) {
            if (m_line) m_line->say({{"t", "may"}, {"may", "no"}});
            m_ipc->call(u"zirah-friend/use"_s, {{"seconds", 0}});
            return;
        }
        m_useSince.start();
        m_visit.mark(u"use"_s, now());
        writeDown();
        setMay(u"use"_s, kUseSeconds);
    });
}

void FriendHelp::takeBack() { endUse(u"button"_s); }

void FriendHelp::endUse(const QString &why)
{
    if (m_may != u"use") return;
    m_ipc->call(u"zirah-friend/use"_s, {{"seconds", 0}});
    m_useSince.invalidate();
    m_visit.mark(u"mine"_s, now());
    if (why == u"mine") {
        m_backNow = true;
        m_backTimer.start();
    }
    setMay(m_base.isEmpty() ? u"point"_s : m_base);
}

// ---- covering, the key ------------------------------------------------------------------------

void FriendHelp::protect(const QString &appId, bool on, const std::function<void(bool)> &then)
{
    m_ipc->call(u"zirah-capture/protect"_s, {{"app-id", appId}, {"on", on}}, [then](const QJsonObject &r) { if (then) then(!r.contains(u"error")); });
}

void FriendHelp::cover(bool on, const std::function<void(bool)> &then)
{
    m_covering = on;
    if (!m_ipc->connected()) {
        if (then) then(false);
        return;
    }
    auto fine = std::make_shared<bool>(true);
    for (const QString &id : kCovered) protect(id, on, [fine](bool ok) { *fine = *fine && ok; });
    const QString open = ShellController::instance() ? ShellController::instance()->openPanel() : QString();
    m_panelsCovered = on && !kOpenPanels.contains(open);
    protect(kPanels, m_panelsCovered, [fine, then](bool ok) { if (then) then(*fine && ok); });   // (answers come in order)
}

void FriendHelp::coverPanels()
{
    if (!m_covering || !m_ipc->connected()) return;
    const bool want = !kOpenPanels.contains(ShellController::instance()->openPanel());
    if (want == m_panelsCovered) return;
    m_panelsCovered = want;
    protect(kPanels, want);
}

void FriendHelp::bindKey(bool on)
{
    m_wantKey = on;
    if (!m_ipc->connected()) return;
    if (!on) {
        if (m_bindingId) m_ipc->call(u"command/unregister-binding"_s, {{"binding-id", double(m_bindingId)}});
        m_bindingId = 0;
        return;
    }
    if (m_bindingId) return;
    m_ipc->call(u"command/register-binding"_s, {{"binding", "<super> KEY_ESC"}, {"exec-always", false}}, [this](const QJsonObject &r) {
        const QJsonObject res = r[u"result"].toObject();
        if (!res.contains(u"binding-id")) {
            qWarning("zirah-shell: the key that stops a friend's visit isn't there");
            return;
        }
        m_bindingId = qint64(res[u"binding-id"].toDouble());
        if (!m_wantKey) bindKey(false);
    });
}

// ---- what happened -------------------------------------------------------------------------------

bool FriendHelp::friendActive() const { return m_may == u"use" && m_lastInput.isValid() && m_lastInput.elapsed() < 4000; }

QMap<QString, QString> FriendHelp::settingsNow() const
{
    QMap<QString, QString> s;
    const auto flag = [](bool on) { return on ? u"on"_s : u"off"_s; };
    if (ShellController *c = ShellController::instance()) {
        const QVariant solid = c->prefs().value(u"a11y.solid"_s);
        QString bar = c->topBar().value(u"size"_s).toString();
        bar = bar.isEmpty() ? u"Standard"_s : bar.left(1).toUpper() + bar.mid(1);
        s = {{u"theme"_s, c->themeName()}, {u"dark"_s, flag(c->dark())}, {u"nightLight"_s, flag(c->nightLight())}, {u"reduceMotion"_s, flag(c->reduceMotion())},
             {u"reduceTransparency"_s, flag(solid.toString() == u"true")}, {u"dockPosition"_s, c->dockPosition()}, {u"topBarSize"_s, bar}, {u"textSize"_s, c->textSize()}};
    }
    if (NotificationServer *n = NotificationServer::instance()) s.insert(u"doNotDisturb"_s, flag(n->doNotDisturb()));
    s.insert(u"printer"_s, defaultPrinter());
    return s;
}

void FriendHelp::watchChanges(bool on)
{
    ShellController *c = ShellController::instance();
    if (!c) return;
    disconnect(c, nullptr, this, nullptr);
    if (!on) return;
    m_settings = settingsNow();
    m_seenWindows.clear();
    for (const QVariant &v : c->windows()) m_seenWindows << v.toMap().value(u"id"_s).toInt();
    connect(c, &ShellController::settingsChanged, this, &FriendHelp::lookForChanges);
    connect(c, &ShellController::windowsChanged, this, &FriendHelp::lookForWindows);
    connect(c, &ShellController::openPanelChanged, this, &FriendHelp::coverPanels);
}

void FriendHelp::lookForChanges()
{
    if (!live()) return;
    const QMap<QString, QString> s = settingsNow();
    for (auto it = s.begin(); it != s.end(); ++it) {
        const QString before = m_settings.value(it.key());
        if (before == it.value()) continue;
        friendhelp::VisitRow r{now(), friendActive(), u"set"_s, {it.key(), before, it.value()}, {}, false, false};
        r.back = QJsonObject{{"key", it.key()}, {"value", before}};
        m_visit.row(r);
    }
    m_settings = s;
}

void FriendHelp::lookForWindows()
{
    for (const QVariant &v : ShellController::instance()->windows()) {
        const QVariantMap w = v.toMap();
        const int id = w.value(u"id"_s).toInt();
        if (m_seenWindows.contains(id)) continue;
        m_seenWindows << id;
        const QString app = w.value(u"appId"_s).toString(), name = w.value(u"name"_s).toString().simplified().left(60);
        if (app == u"org.zirah.Friend" || name.isEmpty()) continue;
        const bool again = std::any_of(m_visit.rows.begin(), m_visit.rows.end(), [&](const friendhelp::VisitRow &r) {
            return r.what == u"opened" && r.words.value(0) == name && now() - r.at < 120;
        });
        if (!again) m_visit.row({now(), friendActive(), u"opened"_s, {name}, {}, kSecretApps.contains(app), false});
    }
}

void FriendHelp::prints(const QVariantList &jobs)
{
    for (const QVariant &v : jobs) {
        const QVariantMap j = v.toMap();
        const int id = j.value(u"job"_s).toInt();
        if (m_seenPrints.contains(id)) continue;
        m_seenPrints << id;
        const QString title = j.value(u"title"_s).toString().simplified().left(100);
        if (live() && !title.isEmpty()) m_visit.row({now(), friendActive(), u"printed"_s, {title}, {}, false, false});
    }
}

QString FriendHelp::putBack(const QString &visit, int row)
{
    const bool shown = visit == m_visit.id && m_state == u"after";
    friendhelp::Visit v;
    if (shown) v = m_visit;
    else
        for (const friendhelp::Visit &x : friendhelp::VisitBook::load(now()))
            if (x.id == visit) v = x;
    if (v.id.isEmpty() || live() || row < 0 || row >= v.rows.size() || v.rows[row].back.isEmpty() || v.rows[row].wasBack) return tr("That can’t be changed back.");
    const QString key = v.rows[row].back[u"key"].toString(), value = v.rows[row].back[u"value"].toString();
    QString why;
    if (key == u"printer") {
        if (!setDefaultPrinter(value)) why = tr("That can’t be changed back.");
    } else {
        why = tr("That can’t be changed back.");
        // (these are done at once, as when the professor changes them)
        ProfessorActs::instance()->run({{"do", "set"}, {"key", key}, {"value", value}}, [&why](const QVariantMap &r) {
            why = r.value(u"ok"_s).toBool() ? QString() : r.value(u"why"_s).toString();
        });
    }
    if (!why.isEmpty()) return why;
    v.rows[row].wasBack = true;
    friendhelp::VisitBook::save(v, now());
    if (shown) {
        m_visit = v;
        pushState();
    }
    return {};
}

// ---- pictures of the look -------------------------------------------------------------------------

void FriendHelp::sample(const QString &what)
{
    m_visit.name = u"Sam"_s;
    m_visit.start = now() - 320;
    m_base = u"point"_s;
    m_may = what == u"use" ? u"use"_s : u"point"_s;
    m_useSince.start();
    m_paused = what == u"paused";
    m_risky = what == u"risky";
    if (what == u"window") m_visit.window = tr("Printers");
    if (what == u"ask") m_asks = u"use"_s;
    if (what == u"file") {
        m_asks = u"file"_s;
        m_fileView = {{"name", "Driver for the printer.pdf"}, {"size", 2400000}};
    }
    const QScreen *s = QGuiApplication::primaryScreen();
    m_box = QRectF(QPointF(0, 0), s ? QSizeF(s->geometry().size()) : QSizeF(1440, 900));
    m_state = u"live"_s;
    if (!m_paused) {
        m_pointing = true;
        m_pointer = {0.76, 0.43};
        m_marks = {{u"ring"_s, 1, {{0.72, 0.40}}, {}}, {u"note"_s, 2, {{0.84, 0.37}}, tr("Here it is. Your paper is A4, so pick A4.")},
                   {u"line"_s, 3, {{0.2, 0.5}, {0.22, 0.52}, {0.25, 0.51}, {0.28, 0.54}}, {}}};
    }
    emit changed();
    emit pointerMoved();
    emit marksChanged();
    emit tick();
}
