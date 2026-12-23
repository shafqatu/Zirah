#pragma once
// What Flatpak knows about the system installation (/var/lib/flatpak), read
// with libflatpak in a worker thread (each call makes its own installation
// object): the apps the remotes offer with their sizes and permissions,
// what is installed, the runtimes they share, and the updates waiting.
// Reading needs no rights; every change goes through the store's helpers.
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

namespace store
{
struct RemoteInfo
{
    QString ref, remote;
    qint64 download = 0, installed = 0;
    QByteArray metadata;
};

struct InstalledInfo
{
    QString id, ref, origin, name, summary, version, license, commit, runtime;
    qint64 size = 0;
    QByteArray metadata;
    bool user = false;                     // in the person's own installation (a borrower's, src/lend)
};

struct RuntimeInfo
{
    QString ref, id, branch;
    qint64 size = 0;
    int users = 0;
};

struct UpdateInfo
{
    QString id, ref, origin;
    bool app = true;
    qint64 download = 0;
    bool user = false;
};

struct Snapshot
{
    QHash<QString, RemoteInfo> remote;     // app id → what a remote offers (flathub wins)
    QHash<QString, RemoteInfo> runtimesOffered;   // runtime/ID/ARCH/BRANCH → its sizes
    QSet<QString> checked;                 // app ids in "flathub" (Flathub's verified subset)
    QList<InstalledInfo> apps;
    QList<RuntimeInfo> runtimes;
    QList<UpdateInfo> updates;
    bool updatesKnown = false;
    bool flathub = false;                  // the checked remote is set up
    bool communityOn = false;              // flathub-community, listed
    bool communityPresent = false;         // there, maybe only for updates
    QString arch;
    QString error;
};

struct PlanPart
{
    QString ref;
    qint64 download = 0, installed = 0;
    bool partial = false;                  // some subpaths only (translations): at most these sizes
};

struct InstallPlan
{
    bool ok = false;
    qint64 download = 0, installed = 0;    // all the parts not here yet, the partial ones left out
    QList<PlanPart> parts;
    QString error;
};

/** Reads the installation; withUpdates asks the remotes (network) what has updates.
 *  alsoUser (while this computer is lent, for the borrower: src/lend): their own
 *  installation's apps too, and only its updates (the system's aren't theirs). */
Snapshot readFlatpak(bool withUpdates, bool alsoUser = false);

/** What installing an app really brings, as Flatpak itself works it out: its
 *  runtime and the extensions of both that aren't here yet (the graphics
 *  drivers, codecs, translations). The transaction stops before anything
 *  downloads or asks. Mousepad said 285 MB, its runtime's download, and took
 *  1.7 GB with the GL extensions (end-to-end test, 4 Dec 2026). Network. */
InstallPlan planInstall(const QString &remote, const QString &ref);

/** One app's permissions from its remote, when the cached list had none. */
QByteArray fetchMetadata(const QString &remote, const QString &ref);
}
