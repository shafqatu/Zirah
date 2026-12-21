#pragma once
// Who is asking: the program behind a D-Bus connection, or at the other end
// of the control socket (Mail, which isn't on the session bus), for the
// prompts ("Firefox wants to fill your password for github.com") and for the
// per-program rules (app access, the five-minute grace).
//
// The limits, honestly: every program of the same user is equally trusted
// by the kernel. A program is identified by its executable (/proc/PID/exe),
// which another program of the user can't fake, but it can start that
// executable with its own environment (LD_PRELOAD) or arguments, or ask
// through an interpreter that an allowed script also uses (python3). So
// these rules stop programs from reading each other's secrets by accident
// and make a quiet grab visible as a prompt naming the program; they are not
// a wall against a determined program already running as the user.
//
// The path /proc/PID/exe shows is only a name: in a mount namespace of its
// own (unshare -Urm, bwrap, a container) any program can put another file at
// /usr/bin/zirah-shell and run it, and a box's /usr/bin/python3 isn't this
// computer's. So a path names a caller only when the caller runs the very
// file at that path here (the same inode: runsProgramAt; across add-on
// merges of /usr too: programAt). A program in a
// Podman container (a Lockers box) is named by its box instead; anything
// else is nobody ("an unknown program": asked each time, never "Always").
// Being in another mount namespace isn't held against a program that runs
// the very file: Zirah's sealed apps (zirah-seal: Mail, Calendar's service,
// the phone engine) run in namespaces of their own, and what another
// namespace can add (other libraries at the same paths) is what LD_PRELOAD
// does here. Zirah's shared items ask more (Caller::zirah).
//
// Zirah Store (Flatpak) apps are walled, and each is told by its app id
// ("flatpak:<id>"), never by a path: the program inside chooses its own
// paths, and on the bus every Store app asks through its own copy of the same
// D-Bus proxy. The shell and the lock screen can't be read in /proc (they're
// setgid, so not dumpable) and are recognised by the group the kernel gave
// them (src/capture/trust.hpp).
//
// Zirah's own programs are told apart more strictly (Caller::zirah): by
// the very file the system installed, not by its path, because they share
// Zirah's own items with each other without being asked (broker.h).
#include <QDBusConnection>
#include <QHash>
#include <QString>
#include <QStringList>

class QObject;

namespace keyring
{
struct Caller
{
    QString busName;   // or "control:<n>" for a control-socket connection: who prompts and "Allow Once" belong to
    uint pid = 0;
    /**
     * Who it is: the path of the program file it runs (checked: the very file
     * at that path here), "flatpak:<app id>" for a Store app, "box:<name>:<path>"
     * or "container:<name>:<path>" for a program in a Lockers box or another
     * Podman container (containerParts); "" when it couldn't be told.
     */
    QString exe;
    QString app;     // the name to show: the app's .desktop name, else the program's file name
    QString via;     // the program that asked, when the name is its parent's (Firefox's bridge) or the app it speaks for
    QString speaksFor;   // a Zirah bridge speaking for a browser in its sandbox: that browser's "flatpak:<app id>" (see speakFor)
    QString claims;      // exe "": the path it showed, whose file it doesn't run (another file there in a namespace of its own, or replaced since)
    /**
     * One of Zirah's own programs, checked (CallerResolver::isZirahProgram):
     * the shell or the lock screen by its group, or the very file the system
     * installed under /usr/bin/zirah-* or /usr/libexec/zirah/, run as it was
     * built. Such programs share Zirah's own items (broker.h). A path alone
     * never makes it: a copy elsewhere, or another file at that path in a
     * namespace of its own (a box, bwrap), is checked and found out.
     */
    bool zirah = false;
    /** What per-program rules are keyed by (a bridge for each browser on its own: its five minutes are that browser's). */
    QString key() const
    {
        if (!speaksFor.isEmpty()) return exe + QStringLiteral(" for ") + speaksFor;
        return exe.isEmpty() ? QStringLiteral("bus:") + busName : exe;
    }
    bool known() const { return !exe.isEmpty(); }
    /** A Zirah Store app's id, "" for anything else. */
    QString storeApp() const { return exe.startsWith(QLatin1String("flatpak:")) ? exe.mid(8) : QString(); }
};

class CallerResolver
{
  public:
    explicit CallerResolver(const QDBusConnection &bus) : m_bus(bus) {}
    Caller resolve(const QString &busName);
    /**
     * The program at the other end of a connected Unix socket, by the
     * kernel's word: SO_PEERCRED's PID, pinned by SO_PEERPIDFD where the
     * kernel has it (6.5 and later) so a PID reused after the program
     * exited can't be mistaken for it; then /proc/PID/exe, as for D-Bus.
     * `owner` becomes the caller's busName.
     */
    Caller resolvePeer(int socketFd, const QString &owner);
    /**
     * A Zirah browser bridge (only the programs in kSpeakers, by
     * /proc/PID/exe) says it speaks for the program at the other end of
     * `socketFd`: a Chrome-type browser in its Flatpak sandbox, whose
     * extension it serves through zirah-browser-host. The keyring reads that
     * end itself (resolvePeer: SO_PEERCRED, the sandbox's own /.flatpak-info),
     * so the bridge can't name anyone it isn't connected to. From then on the
     * bridge's calls on `busName` are named after that app ("Google Chrome
     * wants to fill your password for …") and get a five minutes of their own.
     * A socket whose far end isn't a Store app makes the bridge "an unknown
     * program" instead (false, with `why`): it fails closed.
     */
    bool speakFor(const QString &busName, int socketFd, QString *why);
    /** busName left the bus. */
    void forget(const QString &busName) { m_speakers.remove(busName); }
    /** The .desktop name of an executable (or of a Store app, "flatpak:<id>"), "" if none. */
    QString appName(const QString &exe);
    /** What prompts call the program behind an identity (an item's "creator"): its app's name, else a Store app's id or the file's name. */
    QString nameOf(const QString &identity);

    /** /proc/PID/exe without " (deleted)", "" if unreadable. */
    static QString exeOf(uint pid);
    /**
     * Process `pid`, whose /proc/PID/exe shows `path`, runs the program file
     * at that path here: the same file (device and inode, as
     * zirah_trust::runs() checks, which also knows /usr's files across
     * add-on merges), not another file put at that path in a namespace of
     * its own or a box's own program. `replaced`: /proc/PID/exe said
     * " (deleted)", the file was replaced since it started (an update); its
     * file can't be compared then, so the path counts only in this mount
     * namespace and in a folder the person may write to (anything of theirs
     * could put a program there anyway), never in one of root's.
     */
    static bool runsProgramAt(uint pid, const QString &path, bool replaced = false);
    /**
     * The path that names the program `pid` runs, "" if none does:
     * /proc/PID/exe's, when it runs the file there (runsProgramAt). A program
     * started before the add-on merge of /usr that's there now shows its
     * path from its own merge, a detached mount, whose paths start at /usr's
     * own root ("/libexec/zirah-phone-engine"): the /usr path, when it runs
     * the file there (runs()'s rules for /usr: a layer this process pinned,
     * the same inode, size and time). `shown` gets what /proc showed.
     */
    static QString programAt(uint pid, QString *shown = nullptr, bool *replaced = nullptr);
    /**
     * Mount changes (add-ons joining /usr) pin /usr's layers as each merge
     * leaves them, so programs started before a merge are still known by
     * their file (runsProgramAt, trust.hpp). Lives as long as `parent`.
     */
    static void followSystemMerges(QObject *parent);

    // Programs in Podman containers (Lockers boxes)
    /**
     * The container `pid` runs in: Podman's conmon (the system's, checked
     * like any program) is the parent of every process of a container, its
     * init's and each `podman exec`'s, and names it on its command line.
     * "" when no conmon is among its parents. `box`: a Lockers box (the
     * org.zirah.box annotation in its OCI file).
     */
    static QString containerOf(uint pid, bool *box);
    /** conmon's command line: the container's name (-n, --name), "" if none or not a Podman name; its bundle folder (-b, --bundle) into `bundle`. */
    static QString conmonContainer(const QStringList &args, QString *bundle);
    /** A program in a container: "box:<name>:<path>" or "container:<name>:<path>" split into its parts; false for any other identity. */
    static bool containerParts(const QString &identity, QString *name, QString *path, bool *box);
    /**
     * The prompts' "Asked by …" line for a caller without a path of its own
     * here: a program in a box or container, or one that isn't the file it
     * shows; "" for any other (the prompts say it their way).
     */
    static QString askedByOther(const Caller &c);

    // Zirah's own programs
    /**
     * A path where only Zirah's own programs are: /usr/bin/zirah-* (in
     * /usr/bin itself) or anything under /usr/libexec/zirah/. Test builds
     * may name one more folder (ZIRAH_KEYRING_TEST_ZIRAH_DIR, testhooks.h).
     */
    static bool isZirahPath(const QString &exe);
    /**
     * Process `pid`, whose /proc/PID/exe said `exe`, is that Zirah program:
     * a Zirah path whose file and folder are root's and only root may
     * change, and the process runs that very file (the same inode, seen from
     * here: not a copy, not another file over the path in a namespace of its
     * own) in this session's mount namespace, untraced, without variables
     * that load other code and with no code mapped from outside /usr
     * (src/capture/trust.hpp, as the compositor's gate checks).
     */
    static bool isZirahProgram(uint pid, const QString &exe);
    static uint parentOf(uint pid);

    // Zirah Store (Flatpak) apps
    enum class Sandbox { None, App, Unknown };
    /**
     * Whether `pid` runs in a Flatpak sandbox and, if so, which app's (into
     * `app`): None (no /.flatpak-info there), App, or Unknown (a sandbox
     * this can't name, or /proc/PID/root unreadable).
     */
    static Sandbox flatpakAppOf(uint pid, QString *app);
    /** The app id in a .flatpak-info's [Application] name=, "" if none or not an app id. */
    static QString flatpakInfoApp(const QByteArray &info);
    /** The app id of a flatpak scope (app-flatpak-<id>-<n>.scope) in /proc/PID/cgroup's text, "" if none. */
    static QString flatpakScopeApp(const QByteArray &cgroup);

  private:
    void scan();
    /** exe, app and via for c.pid; pidfd (or -1) must still be the same process afterwards. */
    void describe(Caller &c, int pidfd);
    /** resolve() without what a bridge said it speaks for */
    Caller resolveBus(const QString &busName);
    static bool isSpeaker(const QString &exe);
    struct Speaker
    {
        QString helper;   // the bridge's own program
        Caller peer;      // whom it speaks for (exe "" when that couldn't be told)
    };
    QDBusConnection m_bus;
    QHash<QString, Speaker> m_speakers;   // bus name → whom that bridge speaks for
    QHash<QString, QString> m_names;   // canonical exe → name
    qint64 m_scanned = 0;
};
}
