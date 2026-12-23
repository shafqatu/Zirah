#pragma once
// The app's side of "every command findable" (src/ui/CommandList.qml): the
// top bar asks the app for the commands of its window used last, and runs one
// of them, over a socket of the app's own,
//
//   $XDG_RUNTIME_DIR/zirah-commands/<pid>.sock      (the folder 0700)
//
// one JSON line each way:
//   {"get": true}   → {"app": "...", "menus": [...], "entries": [...]}
//   {"run": "id"}   → {"ok": true} (then it runs, in the window used last)
// The shell knows the app by the socket's peer (SO_PEERCRED), never by the
// file's name. Only the shell asks: the kernel-protected one where there is
// one (its group, src/capture/trust.hpp), the user's own processes otherwise
// (a build tree, a test). What goes out is checked as the shell checks it
// (commandsanitize.h). An app listens once it has a list.
//
// A sealed app (src/common/seal.h, ZIRAH_SEALED) can't tell the shell from
// another program of the person's, so it doesn't listen: it connects to the
// shell's socket, /run/zirah-shell/commands-<uid>.sock (commandsocket.h),
// once it has a list, and keeps the connection. It trusts it after three
// checks: the folder is sticky and nobody else's to make things in, the
// socket is the person's own, and so is its other end (SO_PEERCRED). The
// same lines go each way on it, the shell asking. Not there yet, or gone
// (the shell started again): it tries again after 1, 2, 4, 8 and 16 s, then
// every 30 s, and when one of its windows comes to the front.
//
// For the check (scripts/check-commands.py): ZIRAH_COMMANDS_DUMP=/path.json
// writes every list, every keyboard shortcut and every button that names a
// command, ZIRAH_COMMANDS_DELAY ms (2500) after start, then quits. For
// pictures (with ZIRAH_SNAPSHOT): ZIRAH_COMMANDS_SHOW="view" opens the first
// window's card at a menu after a second, "view:zoom" searching for words.
//
// Header only and part of zirahapp.cpp (registerAppTypes), so an app needs
// nothing for it.
#include "commandsanitize.h"
#include "commandsocket.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJSValue>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QPointer>
#include <QQmlEngine>
#include <QQmlListReference>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSaveFile>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QTimer>
#include <QWindow>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <grp.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

namespace zirah
{
class CommandBridge : public QObject
{
  public:
    /** `host` has openHelp(about) and reportProblem() (Appearance). */
    CommandBridge(QQmlEngine *engine, QObject *host) : QObject(engine), m_engine(engine), m_host(host)
    {
        hub();
        if (qGuiApp) {
            // The window used last: the top bar's card has the keyboard while it's
            // open, so the app's focused window is none by then
            connect(qGuiApp, &QGuiApplication::focusWindowChanged, this, [this](QWindow *w) {
                if (w) m_last = w;
                reach();
            });
        }
        QTimer::singleShot(0, this, [this] { reach(); });
        if (const QString show = qEnvironmentVariable("ZIRAH_COMMANDS_SHOW"); !show.isEmpty()) {
            QTimer::singleShot(1000, this, [this, show] {
                const QList<QObject *> all = lists();
                if (!all.isEmpty())
                    QMetaObject::invokeMethod(all.first(), "open", Q_ARG(QVariant, QVariant::fromValue<QObject *>(nullptr)), Q_ARG(QVariant, true),
                                              Q_ARG(QVariant, show.section(u':', 0, 0)), Q_ARG(QVariant, show.section(u':', 1)));
            });
        }
        if (const QString dump = qEnvironmentVariable("ZIRAH_COMMANDS_DUMP"); !dump.isEmpty()) {
            const int delay = qEnvironmentVariableIntValue("ZIRAH_COMMANDS_DELAY");
            QTimer::singleShot(delay > 0 ? delay : 2500, this, [this, dump] {
                writeDump(dump);
                QCoreApplication::exit(0);   // (not quit(): a window that refuses to close would keep it running)
            });
        }
    }

  private:
    // Zirah.Ui's CommandHub (once the module is there), told where Help is
    QObject *hub()
    {
        if (m_hub || !m_engine) return m_hub;
        m_hub = m_engine->singletonInstance<QObject *>(QStringLiteral("Zirah.Ui"), QStringLiteral("CommandHub"));
        if (!m_hub) return nullptr;
        m_hub->setProperty("host", QVariant::fromValue<QObject *>(m_host));
        // Help › Report a Problem… only once problem reports can go somewhere
        const QFileInfo receiver(QStringLiteral("/usr/share/zirah/problems/receiver"));
        m_hub->setProperty("canReport", receiver.isFile() && receiver.size() > 0);
        return m_hub;
    }
    QList<QObject *> lists()
    {
        QList<QObject *> out;
        if (!hub()) return out;
        QQmlListReference ref(m_hub, "lists");
        for (qsizetype i = 0; i < ref.count(); ++i)
            if (QObject *o = ref.at(i)) out << o;
        return out;
    }
    static QObject *windowOf(QObject *list)
    {
        const QVariant v = list->property("window");
        return v.metaType() == QMetaType::fromType<QJSValue>() ? v.value<QJSValue>().toQObject() : v.value<QObject *>();
    }

    // The list of the window used last (or of a dialog's window), else the only one
    QObject *listNow()
    {
        const QList<QObject *> all = lists();
        for (QWindow *w = m_last; w; w = w->transientParent())
            for (QObject *l : all)
                if (windowOf(l) == w) return l;
        QObject *shown = nullptr;
        for (QObject *l : all)
            if (auto *w = qobject_cast<QWindow *>(windowOf(l)); w && w->isVisible()) {
                if (shown) return nullptr;   // several windows and none used yet: no guess
                shown = l;
            }
        return shown;
    }

    static QVariantMap collect(QObject *list, bool withWindow)
    {
        QVariant got;
        QMetaObject::invokeMethod(list, "collect", Qt::DirectConnection, Q_RETURN_ARG(QVariant, got), Q_ARG(QVariant, withWindow));
        if (got.metaType() == QMetaType::fromType<QJSValue>()) got = got.value<QJSValue>().toVariant();
        return got.toMap();
    }

    // ---- the socket (plain POSIX and QtCore: not every app has Qt Network) ----
    static bool sealed() { return qEnvironmentVariableIsSet("ZIRAH_SEALED"); }
    void reach()
    {
        if (!sealed()) return listenOnce();
        connectOnce();
        // (an app that starts before the shell, or before its lists are there, tries again)
        if (m_shell < 0 && !(m_again && m_again->isActive())) retryShell();
    }
    void listenOnce()
    {
        if (m_listen >= 0 || m_failed || lists().isEmpty()) return;
        const QString run = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        if (run.isEmpty()) return;
        m_failed = true;   // (one try)
        const QByteArray dir = QFile::encodeName(run + QStringLiteral("/zirah-commands"));
        // The user's alone: made 0700 here, or already so and the user's
        if (::mkdir(dir.constData(), 0700) != 0 && errno != EEXIST) return;
        struct stat st{};
        if (::lstat(dir.constData(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != ::getuid() || (st.st_mode & 077) != 0) {
            qWarning("commands: %s isn't a folder of this user's alone; no menus for the top bar", dir.constData());
            return;
        }
        m_path = dir + '/' + QByteArray::number(QCoreApplication::applicationPid()) + ".sock";
        struct sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        if (size_t(m_path.size()) >= sizeof addr.sun_path) return;
        std::memcpy(addr.sun_path, m_path.constData(), size_t(m_path.size()));
        const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        if (fd < 0) return;
        // A socket left by a copy that crashed with the same pid is in the way; no one answers on it
        ::unlink(m_path.constData());
        if (::bind(fd, reinterpret_cast<const sockaddr *>(&addr), sizeof addr) != 0 || ::listen(fd, 8) != 0) {
            qWarning("commands: can't listen on %s: %s", m_path.constData(), std::strerror(errno));
            ::close(fd);
            return;
        }
        m_failed = false;
        m_listen = fd;
        auto *heard = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        connect(heard, &QSocketNotifier::activated, this, [this] {
            for (int one; (one = ::accept4(m_listen, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK)) >= 0;) {
                if (m_open >= 8 || !fromShell(one)) { ::close(one); continue; }
                take(one);
            }
        });
    }
    ~CommandBridge() override
    {
        if (m_listen >= 0) {
            ::close(m_listen);
            ::unlink(m_path.constData());
        }
        if (m_shell >= 0) ::close(m_shell);
    }

    // A sealed app: to the shell's socket (the file comment), at most once a second
    void connectOnce()
    {
        if (m_shell >= 0 || lists().isEmpty()) return;
        if (m_tried.isValid() && m_tried.elapsed() < 1000) return;
        m_tried.start();
        const std::string path = commands::shellSocket(::getuid());
        struct sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        if (path.size() >= sizeof addr.sun_path) return;
        if (!commands::shellFolderOk(commands::kShellFolder) || !commands::shellSocketOk(path.c_str())) {
            if (!m_warned) qWarning("commands: no shell's socket at %s (or not the shell's); no menus for the top bar", path.c_str());
            m_warned = true;
            return;
        }
        std::memcpy(addr.sun_path, path.c_str(), path.size());
        const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        if (fd < 0) return;
        struct ucred cred{};
        socklen_t len = sizeof cred;
        if (::connect(fd, reinterpret_cast<const sockaddr *>(&addr), sizeof addr) != 0
            || ::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 || cred.uid != ::getuid()) {
            ::close(fd);
            return;   // (the shell isn't there yet, or is starting again)
        }
        m_warned = false;
        m_retry = 0;
        if (m_again) m_again->stop();
        m_shell = fd;
        m_shellIn = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        connect(m_shellIn, &QSocketNotifier::activated, this, [this] { heardShell(); });
    }
    // Lines from the shell: each answered in turn; more than 4 KB without one, or anything
    // that isn't JSON, and it's left
    void heardShell()
    {
        char chunk[1024];
        const ssize_t n = ::recv(m_shell, chunk, sizeof chunk, 0);
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
        if (n <= 0) return leaveShell();
        m_shellBuffer.append(chunk, n);
        for (qsizetype end; (end = m_shellBuffer.indexOf('\n')) >= 0;) {
            QJsonParseError error{};
            const QJsonDocument request = QJsonDocument::fromJson(m_shellBuffer.left(end), &error);
            m_shellBuffer.remove(0, end + 1);
            if (error.error != QJsonParseError::NoError || !request.isObject()) return leaveShell();
            if (!sendAll(m_shell, answer(request.object()))) return leaveShell();
        }
        if (m_shellBuffer.size() > 4096) leaveShell();
    }
    void leaveShell()
    {
        if (m_shell < 0) return;
        m_shellIn->setEnabled(false);
        m_shellIn->deleteLater();
        m_shellIn = nullptr;
        ::close(m_shell);
        m_shell = -1;
        m_shellBuffer.clear();
        retryShell();
    }
    // The shell starting again: back once it's there, after 1, 2, 4, 8 and 16 s, then
    // every 30 s while it isn't (a shell waiting on "The desktop keeps stopping", say),
    // and whenever one of the app's windows comes to the front. One timer, so tries
    // never pile up.
    void retryShell()
    {
        if (!m_again) {
            m_again = new QTimer(this);
            m_again->setSingleShot(true);
            connect(m_again, &QTimer::timeout, this, [this] {
                if (m_shell >= 0) return;
                m_tried.invalidate();
                connectOnce();
                if (m_shell < 0) retryShell();
            });
        }
        m_again->start(m_retry < 5 ? (1000 << m_retry++) : 30000);
    }

    // One connection: a request line in (4 KB at most, within 2 s), one answer out
    struct Connection : QObject
    {
        int fd = -1;
        QByteArray buffer;
        QSocketNotifier *in = nullptr;
    };
    void take(int fd)
    {
        ++m_open;
        auto *c = new Connection;
        c->setParent(this);
        c->fd = fd;
        c->in = new QSocketNotifier(fd, QSocketNotifier::Read, c);
        QTimer::singleShot(2000, c, [this, c] { finish(c); });
        connect(c->in, &QSocketNotifier::activated, c, [this, c] {
            char chunk[1024];
            const ssize_t n = ::recv(c->fd, chunk, sizeof chunk, 0);
            if (n <= 0) {
                if (n == 0 || (errno != EAGAIN && errno != EINTR)) finish(c);
                return;
            }
            c->buffer.append(chunk, n);
            if (c->buffer.size() > 4096) { finish(c); return; }
            const qsizetype end = c->buffer.indexOf('\n');
            if (end < 0) return;
            sendAll(c->fd, answer(QJsonDocument::fromJson(c->buffer.left(end)).object()));
            finish(c);
        });
    }
    void finish(Connection *c)
    {
        if (c->fd < 0) return;
        c->in->setEnabled(false);
        ::close(c->fd);
        c->fd = -1;
        --m_open;
        c->deleteLater();
    }
    static bool sendAll(int fd, const QByteArray &data)
    {
        // The shell reads as it comes; a list is small, but give up after a second
        const int flags = ::fcntl(fd, F_GETFL);
        ::fcntl(fd, F_SETFL, flags & ~O_NONBLOCK);
        struct timeval tv{1, 0};
        ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
        bool sent = true;
        for (qsizetype at = 0; at < data.size();) {
            const ssize_t n = ::send(fd, data.constData() + at, size_t(data.size() - at), MSG_NOSIGNAL);
            if (n <= 0) {
                if (n < 0 && errno == EINTR) continue;
                sent = false;
                break;
            }
            at += n;
        }
        ::fcntl(fd, F_SETFL, flags);   // (a sealed app's connection stays)
        return sent;
    }

    // The shell asks, run by this user: the kernel-protected one (its group as its
    // saved or effective group, its name) on a Zirah with protected programs
    static bool fromShell(int fd)
    {
        struct ucred cred{};
        socklen_t len = sizeof cred;
        if (::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 || cred.uid != ::getuid()) return false;
        const struct group *g = ::getgrnam("zirah-shell");
        if (!g) return true;   // no protected shell here (a build tree, a test)
        QFile f(QStringLiteral("/proc/%1/status").arg(cred.pid));
        if (!f.open(QIODevice::ReadOnly)) return false;
        bool name = false, group = false;
        for (const QByteArray &line : f.readAll().split('\n')) {
            if (line.startsWith("Name:")) name = line.mid(5).trimmed() == "zirah-shell";
            if (line.startsWith("Gid:")) {
                const QList<QByteArray> ids = line.mid(4).simplified().split(' ');
                group = ids.size() >= 3 && (ids.at(1).toUInt() == g->gr_gid || ids.at(2).toUInt() == g->gr_gid);
            }
        }
        return name && group;
    }

    QByteArray answer(const QJsonObject &request)
    {
        QObject *list = listNow();
        if (request.value(QLatin1String("get")).toBool()) {
            const QJsonObject reply = list ? commands::sanitize(collect(list, false)) : QJsonObject{{QStringLiteral("menus"), QJsonArray()}};
            return QJsonDocument(reply).toJson(QJsonDocument::Compact) + '\n';
        }
        const QString id = request.value(QLatin1String("run")).toString();
        if (!commands::validId(id) || !list) return "{\"ok\":false}\n";
        // Only what the list has, as it is now
        QSet<QString> runnable;
        commands::sanitize(collect(list, false), &runnable);
        if (!runnable.contains(id)) return "{\"ok\":false}\n";
        QPointer<QObject> l(list);
        QTimer::singleShot(0, this, [l, id] {
            if (l) QMetaObject::invokeMethod(l, "run", Qt::DirectConnection, Q_ARG(QVariant, id));
        });
        return "{\"ok\":true}\n";
    }

    // ---- the check's dump ----
    static QJsonArray sequencesOf(const QVariant &v)
    {
        QJsonArray out;
        if (!v.isValid() || v.isNull()) return out;
        if (v.metaType().id() == QMetaType::Int || v.metaType().id() == QMetaType::UInt) {
            for (const QKeySequence &k : QKeySequence::keyBindings(QKeySequence::StandardKey(v.toInt())))
                out.append(k.toString(QKeySequence::PortableText));
        } else if (v.metaType() == QMetaType::fromType<QKeySequence>()) {
            out.append(v.value<QKeySequence>().toString(QKeySequence::PortableText));
        } else if (const QString text = v.toString(); !text.isEmpty()) {
            out.append(QKeySequence(text).toString(QKeySequence::PortableText));
        }
        return out;
    }
    static void walk(QObject *o, QJsonArray &shortcuts, QJsonArray &buttons, QSet<QObject *> &seen)
    {
        if (!o || seen.contains(o)) return;
        seen.insert(o);
        if (o->inherits("QQuickShortcut")) {
            QJsonArray seq;
            auto add = [&seq](const QJsonArray &more) {
                for (const QJsonValue &one : more)
                    if (!one.toString().isEmpty() && !seq.contains(one)) seq.append(one);
            };
            add(sequencesOf(o->property("sequence")));
            for (const QVariant &v : o->property("sequences").toList()) add(sequencesOf(v));
            if (!seq.isEmpty())
                shortcuts.append(QJsonObject{{QStringLiteral("sequences"), seq}, {QStringLiteral("enabled"), o->property("enabled").toBool()}});
        }
        if (auto *item = qobject_cast<QQuickItem *>(o)) {
            const QVariant command = item->property("command");
            if (command.metaType().id() == QMetaType::QString && !command.toString().isEmpty())
                buttons.append(QJsonObject{{QStringLiteral("id"), command.toString()}, {QStringLiteral("visible"), item->isVisible()}});
            for (QQuickItem *c : item->childItems()) walk(c, shortcuts, buttons, seen);
        }
        for (QObject *c : o->children()) walk(c, shortcuts, buttons, seen);
    }
    void writeDump(const QString &path)
    {
        QJsonArray found, shortcuts, buttons;
        int windows = 0;
        for (QWindow *w : QGuiApplication::topLevelWindows()) {
            auto *qw = qobject_cast<QQuickWindow *>(w);
            if (!qw || !qw->isVisible()) continue;
            ++windows;
            QSet<QObject *> seen;
            walk(qw, shortcuts, buttons, seen);
            walk(qw->contentItem(), shortcuts, buttons, seen);
        }
        for (QObject *l : lists()) {
            const QVariantMap all = collect(l, true);
            QJsonArray entries;
            for (const QVariant &v : all.value(QStringLiteral("entries")).toList()) {
                const QVariantMap e = v.toMap();
                QJsonObject o;
                for (const char *key : {"id", "menu", "label", "shortcut", "reason", "words"})
                    if (const QString s = e.value(QLatin1String(key)).toString(); !s.isEmpty()) o.insert(QLatin1String(key), s);
                if (e.value(QStringLiteral("separator")).toBool()) o.insert(QStringLiteral("separator"), true);
                if (e.value(QStringLiteral("checked")).metaType().id() == QMetaType::Bool) o.insert(QStringLiteral("checked"), e.value(QStringLiteral("checked")).toBool());
                o.insert(QStringLiteral("enabled"), e.value(QStringLiteral("enabled"), true).toBool());
                // The keys as Qt reads them (for the check: "Ctrl+−" is Ctrl+-)
                if (QString k = e.value(QStringLiteral("shortcut")).toString(); !k.isEmpty())
                    o.insert(QStringLiteral("keys"), QKeySequence(k.replace(QChar(0x2212), u'-')).toString(QKeySequence::PortableText));
                QJsonArray sub;
                for (const QVariant &sv : e.value(QStringLiteral("submenu")).toList())
                    if (const QString id = sv.toMap().value(QStringLiteral("id")).toString(); !id.isEmpty()) sub.append(id);
                if (!sub.isEmpty()) o.insert(QStringLiteral("submenu"), sub);
                entries.append(o);
            }
            const QJsonArray menus = QJsonArray::fromVariantList(all.value(QStringLiteral("menus")).toList());
            found.append(QJsonObject{{QStringLiteral("app"), all.value(QStringLiteral("app")).toString()},
                                     {QStringLiteral("menus"), menus}, {QStringLiteral("entries"), entries}});
        }
        const QJsonObject out{{QStringLiteral("app"), QGuiApplication::desktopFileName()}, {QStringLiteral("windows"), windows},
                              {QStringLiteral("lists"), found}, {QStringLiteral("shortcuts"), shortcuts}, {QStringLiteral("buttons"), buttons}};
        QSaveFile f(path);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(out).toJson(QJsonDocument::Indented));
            f.commit();
        }
    }

    QPointer<QQmlEngine> m_engine;
    QPointer<QObject> m_host;
    QPointer<QObject> m_hub;
    QPointer<QWindow> m_last;
    int m_listen = -1;
    bool m_failed = false;
    QByteArray m_path;
    int m_open = 0;
    // A sealed app's connection to the shell
    int m_shell = -1;
    QSocketNotifier *m_shellIn = nullptr;
    QByteArray m_shellBuffer;
    QElapsedTimer m_tried;
    QTimer *m_again = nullptr;
    int m_retry = 0;
    bool m_warned = false;
};
}
