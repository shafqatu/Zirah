#pragma once
// The menus of the app in front, for the top bar ("every command findable":
// AppMenu.qml's card and AppMenuBar.qml's titles). Each Zirah app answers on
// a socket of its own (src/common/commandbridge.h); here the shell asks it,
// and treats what comes back as a stranger's:
//
//   - Only Zirah's own apps: the window's app id is org.zirah.* (not
//     org.zirah.Site.*, the web apps, which keep their own menu), and the
//     window's process runs a Zirah program: /proc/<pid>/exe is
//     /usr/bin/zirah-* or /usr/libexec/zirah-*, the very file of that name
//     here (so a box's /usr or a Windows program never passes).
//   - The list belongs to that window: the socket's other end (SO_PEERCRED)
//     is the window's own process, run by this user. A socket named for one
//     window but opened by another program gets nothing shown.
//   - Plain text with limits, checked again here (commandsanitize.h); a menu
//     "window" or an entry claiming one is dropped: the Window menu is always
//     the shell's own (AppMenu.qml).
//   - A command runs only as {"run": id} sent back to that same app, and only
//     an id of the list it gave last; nothing else is ever sent.
//
// Asking takes at most 300 ms; the card shows the Window part meanwhile.
//
// Sealed apps (src/seal: Reader, Scan, Mail, Pictures, Camera) can't listen
// and tell the shell from another program, so they come here instead
// (src/common/commandsocket.h): the shell listens on
// /run/zirah-shell/commands-<uid>.sock, which only it can make (the folder
// is root:zirah-shell 1771 and the shell keeps that group as its saved one;
// it takes it as its file-system group for the bind alone, on that thread
// alone), 0600. Each app that connects is checked at once and held by a
// pidfd (SO_PEERPIDFD), not by its number: this user's (SO_PEERCRED and
// /proc/<pid>/status), running one of Zirah's programs (zirahProgram), and
// the pidfd still that same living process after those reads (a process
// that ended and whose number came back for another can't pass). The pidfd
// is asked again each time its connection is used. One connection a
// process (a new one takes the old one's place), 64 at most; only answers
// to what was asked, in turn, each 512 KB at most, else it's closed. The
// window's checks above apply as before: the connection is that window's
// process's own.
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <sys/types.h>

class QJSEngine;
class QLocalServer;
class QLocalSocket;
class QQmlEngine;

class AppCommands : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // "" (nothing asked), "asking", "ready" (menus and entries are the app's), "none" (it has none for us)
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(int pid READ pid NOTIFY changed)
    Q_PROPERTY(QString appId READ appId NOTIFY changed)
    // [{ id, title, icon? }] and [{ id, menu, label, shortcut?, enabled?, checked?, reason?, words?, icon?, submenu? }]
    Q_PROPERTY(QVariantList menus READ menus NOTIFY changed)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    // A title of the top bar's menu row (AppMenuBar.qml) was clicked: the card opens as
    // that menu's drop-down under it (dropX: the card's left edge on the screen), or ""
    // and -1. dropWhole: the whole card at that menu (the row's » for what didn't fit)
    Q_PROPERTY(QString dropMenu READ dropMenu NOTIFY dropChanged)
    Q_PROPERTY(qreal dropX READ dropX NOTIFY dropChanged)
    Q_PROPERTY(bool dropWhole READ dropWhole NOTIFY dropChanged)

public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit AppCommands(QObject *parent);
    ~AppCommands() override;
    static AppCommands *instance();
    static AppCommands *create(QQmlEngine *, QJSEngine *);

    QString state() const { return m_state; }
    int pid() const { return int(m_pid); }
    QString appId() const { return m_appId; }
    QVariantList menus() const { return m_menus; }
    QVariantList entries() const { return m_entries; }
    QString dropMenu() const { return m_dropMenu; }
    qreal dropX() const { return m_dropX; }
    bool dropWhole() const { return m_dropWhole; }

    /** Ask the window's app (its process and Wayland app id) for its menus. Again for
     *  the same window keeps what it has until the answer. */
    Q_INVOKABLE void load(int pid, const QString &appId);
    /** Nothing in front any more */
    Q_INVOKABLE void forget();
    /** Run one of the app's commands (an id of its last list); false when it can't be. */
    Q_INVOKABLE bool run(const QString &id);
    Q_INVOKABLE void dropAt(const QString &menu, qreal x, bool whole = false);
    Q_INVOKABLE void clearDrop();
    /** Left or Right in a drop-down: the menu row opens its neighbour (dropStepAsked) */
    Q_INVOKABLE void stepDrop(int step) { emit dropStepAsked(step); }

    /** Sealed apps' way in (main.cpp): /run/zirah-shell/commands-<uid>.sock, made
     *  with the protected shell's kept group; false (and nothing) when this isn't
     *  the protected shell or the folder isn't as it should be. */
    bool listenForSealed();
    /** Tests: the same at `path`, a folder of the test's own (no group needed) */
    bool listenForSealedAt(const QString &path);

    /** Pictures without a compositor (main.cpp's ZIRAH_SHELL_PICTURE_COMMANDS): a list
     *  from a file, as if the app in front gave it; nothing is asked or run then. */
    void sample(const QString &path);

    // ---- the checks, on their own (tests/tst_appcommands.cpp) ----
    /** org.zirah.* and not a web app */
    static bool zirahApp(const QString &appId);
    /** The process runs one of Zirah's own programs */
    static bool zirahProgram(pid_t pid);
    /** The socket's other end is that process, of this user */
    static bool peerIs(int fd, pid_t pid);
    /** Where that process's socket is: the runtime folder's zirah-commands/; "" if none */
    static QString socketFor(pid_t pid);
    /** A sealed app's connection: the process at its other end, or 0 if it may not
     *  give menus; `pidfd` then holds it (the caller closes it) */
    static pid_t callerOf(int fd, int *pidfd);
    /** That pidfd's process is still running (signal 0 through it) */
    static bool stillSame(int pidfd);
    /** Tests: sealed apps' connections held now */
    int sealedCount() const { return int(m_peers.size()); }
    /** Tests only: programs from a build tree pass too */
    static void anyProgramForTests(bool any);

signals:
    void changed();
    void dropChanged();
    void dropStepAsked(int step);

private:
    struct Peer;
    void setState(const QString &state);
    void answered(quint64 asked, const QByteArray &line);
    void accepted();
    Peer *peerFor(pid_t pid);
    void drop(Peer *peer);
    bool ask(Peer *peer, quint64 asked, const QByteArray &line);
    void heard(Peer *peer);

    QString m_state;
    pid_t m_pid = 0;
    QString m_appId;
    QString m_path;
    QVariantList m_menus, m_entries;
    QSet<QString> m_runnable;
    quint64 m_asked = 0;
    QPointer<QLocalSocket> m_socket;
    QString m_dropMenu;
    qreal m_dropX = -1;
    bool m_dropWhole = false;
    bool m_sample = false;
    // Sealed apps (above): their connections by process, and whether the window in front's is one
    QLocalServer *m_sealed = nullptr;
    QHash<pid_t, Peer *> m_peers;
    bool m_viaPeer = false;
};
