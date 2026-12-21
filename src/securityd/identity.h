// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHash>
#include <QSet>
#include <QString>

// Who made a connection, in the words people see: the app, a program with no
// window (and the app it was started from), or one of the system's services.
struct Identity {
    QString key;        // app:<desktop id> | appimage:<file> | exe:<path> | system
                        // | container:<name> | project:<name> | containers:shared | flatpak:<app id>
                        // | vm:<name> (a virtual machine in Lockers: kind "container")
                        // | script:<interpreter>|<script, "-m <module>" or "typed"> (kind "program")
                        // | tool:<program>[|<script it was started from>] (kind "program")
                        // | windows:<app id> (a Windows app, kind "app": src/windows/CONTRACT.md)
                        // | windows-once:<run id or "unknown">/<program, lower case> (one opened once)
    QString name;       // "Firefox", "sync-photos", "Zirah", "web", "python3 running backup.py"
    QString icon;       // theme icon name, or ""
    QString kind;       // app | program | appimage | system | container | site | flatpak | once
    QString exe;        // the program's file, as OpenSnitch reports it
    QString file;       // the file a decision is tied to: the AppImage, or the program
    QString from;       // programs: the app they were started from ("Terminal"), or ""
    QString origin;     // "Came with Zirah", "Installed by you, a single-file app", …
    uint uid = 0;
    bool builtin = false;   // came with Zirah (/usr/share/zirah/base-programs)
    // Podman's network helper (pasta, rootlessport), not matched to a container:
    // it carries containers' traffic, so it's never let through as a whole
    bool helper = false;
    // A Linux box in Lockers (the Debian apps box, the Fedora box, or one the
    // person made), and the Linux in it ("Debian 13"): containers only
    bool box = false;
    QString system;
    // The script an interpreter runs (python3 running backup.py), or the one a
    // network tool was started from (curl, run by backup.sh): its file; "" otherwise
    QString script;
    // Answered by this service, connection by connection, and never by a rule
    // the engine reads: the engine knows a program only by its file, and every
    // Python script is the same python3 to it, curl serves every script, and
    // an AppImage's programs are told apart only by a variable any program can
    // set. (Containers, web apps and store apps are kept this way too, by kind.)
    bool kept = false;
    bool valid() const { return !key.isEmpty(); }
};

// Containers (Lockers: rootless Podman) run as the person, and their traffic
// leaves through Podman's helpers: pasta, one per container, started with
// --netns <the container's network namespace file>, or one shared by the
// containers on compose and other bridge networks (--netns .../rootless-netns);
// published ports on those networks are held by rootlessport, which runs in
// the container's network namespace. Each container has a conmon process
// (-c <id> -n <name> -b <bundle>) whose child runs in it, and the bundle's
// config.json names the namespace file. This maps a helper (or a process of a
// container on the host's network) back to the container, or the project.
class Containers
{
public:
    static bool isHelper(const QString &exe);
    // The container a helper serves, or the container a process runs in
    // (cgroup libpod-<id>.scope); an invalid identity if neither
    Identity identify(uint pid, uint uid, const QString &exe);

private:
    struct Ctr {
        QString id, name, netns, project, system;
        QStringList networks;   // the shared networks it's on (Podman's DNS lists)
        quint64 ns = 0;         // its network namespace (net:[inode])
        bool hostNet = false;   // on the host's network
        bool online = false;    // has a network besides loopback
        bool box = false;       // a Linux box (Lockers' org.zirah.box annotation)
    };
    struct Scan {
        qint64 at = 0;
        QList<Ctr> ctrs;
        QSet<QString> ownPasta;   // namespace files with a pasta of their own
        bool dnsLists = false;    // Podman's DNS lists of shared networks were there
    };
    const Scan &scan(uint uid, bool fresh);   // fresh: looked at in the last moment
    Identity named(const QList<Ctr> &ctrs, uint uid, const QString &exe) const;
    QHash<uint, Scan> m_scans;                       // uid → what runs
    QHash<QString, QPair<qint64, Identity>> m_byPid; // "pid/start time" → identity
};

class Identities
{
public:
    // pid and uid from the connection; exe is OpenSnitch's process path, env
    // the process's environment (APPIMAGE names the single-file app it may be
    // from: checked, never taken on its word), args and cwd its command line
    // and folder as the engine saw them when it started (OpenSnitch reads the
    // command line as the program is started, before the program can change it)
    Identity identify(uint pid, uint uid, const QString &exe, const QHash<QString, QString> &env, const QStringList &args = {},
                      const QString &cwd = {});
    // The same, for a process found another way (a listening socket)
    Identity identifyPid(uint pid);
    bool isBuiltin(const QString &exe);
    static QString homeOf(uint uid);
    // An interpreter (python3, perl, sh, …) or a network tool (curl, nc, …), by
    // its file: whatever it runs goes online as this one file, so the engine
    // never gets a rule for it as a whole (answers are kept per script)
    static bool sharedProgram(const QString &exe);

private:
    struct Entry {
        QString name, icon, program, file;
        bool found = false;
    };
    Entry desktopEntry(const QString &id, uint uid);
    Entry appImageEntry(const QString &file, uint uid);
    Identity scriptIdentity(uint pid, uint uid, const QString &exe, const QString &real, const QHash<QString, QString> &env,
                            const QStringList &args, const QString &cwd);
    Identity toolIdentity(uint pid, uint uid, const QString &exe, const QString &real);
    // A process of the Windows apps' runtime (/usr/lib/zirah/windows): named after
    // its app (ZIRAH_WINDOWS_APP and the app's app.json), never after the runtime
    Identity windowsIdentity(uint pid, uint uid, const QString &exe, const QHash<QString, QString> &env);
    Containers m_containers;
    QHash<QString, QPair<qint64, Identity>> m_windows;   // "pid/start time" → its Windows app
    QSet<QString> m_base;
    bool m_baseLoaded = false;
    QHash<QString, Entry> m_entries;   // "<uid>/<desktop id>" → entry
};
