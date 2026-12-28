#pragma once
// zirah-lendd's hands (../CONTRACT.md): programs it runs, logind and systemd,
// the borrower's account and space, the walls in the file system. Blocking
// calls: the service runs the long ones (preparing, ending) off its main thread.
#include <QByteArray>
#include <QDBusObjectPath>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace lend
{
// ---- Programs ----
struct Ran { int code = -1; QByteArray out, err; };
Ran run(const QStringList &argv, const QByteArray &input = {}, int timeoutMs = 120000);
// zirah-parts-helper's last {"error":…} or its last words
QString helperWhy(const Ran &r);

// ---- Accounts ----
struct Person { uint uid = 0, gid = 0; QString user, name, home; };
std::optional<Person> person(uint uid);
QList<Person> people();          // every person with a home here (uid 1000–59999, not lent)
std::optional<uint> uidOf(const QString &user);
bool makeAccount(uint uid, const QString &name, const QStringList &groups, QString *why, bool keepPin = false);
// Expired (nothing signs in as it: user@ won't even start) until the switch,
// and again from the first step of taking it back
bool setAccountOpen(uint uid, bool open);
// In the administrators' group (sudo, as polkit's admin rule has it)
bool isAdmin(const QString &user, uint gid);
bool removeAccount(uint uid);
bool setPin(uint uid, const QByteArray &pin);   // "" for none

// ---- logind and systemd ----
struct Session { QString id; QDBusObjectPath path; uint uid = 0; QString seat, cls, state, tty; uint vt = 0; bool active = false, remote = false; uint leader = 0; };
QList<Session> sessions();
std::optional<Session> sessionOfPid(uint pid);
std::optional<Session> seatSessionOf(uint uid);   // the person's session on seat0 (a graphical one first)
bool activateSession(const QString &id);
bool lockSession(const QString &id);
bool unlockSession(const QString &id);
bool terminateUser(uint uid);
bool killUser(uint uid, int signal);
bool processesLeft(uint uid);
bool programRunning(uint uid, const QByteArray &name);   // a process of theirs of that name (its comm)
bool anyLentProcess();   // a process of any lent account, 59000–59099
bool startUnit(const QString &unit);
bool stopUnit(const QString &unit);
void daemonReload();

// ---- The protected lock (src/capture/trust.hpp) ----
// A kernel-protected zirah-lock of @uid is running: the owner's screen is locked
bool lockUp(uint uid);
// The caller's credentials as the bus has them
struct Caller { uint uid = uint(-1), pid = 0; int pidfd = -1; };

// ---- The space ----
constexpr const char *kLendDir = "/var/lib/zirah/lend";
constexpr const char *kSpaceDev = "/dev/mapper/zirah-lend";
bool swapPartHere();                 // Zirah's own swap part is written down
qint64 memoryBytes();                // MemTotal
bool helperMake(const QByteArray &key, const QString &file, qint64 bytes, QString *why);   // file "" = the swap part
bool helperOpen(const QByteArray &key, const QString &file, QString *why);
bool helperClose(QString *why);
bool helperWipe(const QString &file, QString *why);
bool mountSpace(const QString &where, QString *why);          // ext4 from kSpaceDev
bool mountMemory(const QString &where, qint64 bytes, uint uid, uint gid, QString *why);
bool unmount(const QString &where);
bool mounted(const QString &where);
// The fresh home's owner, mode and /etc/skel
bool fillHome(const QString &home, uint uid, uint gid, bool fresh);
// The borrower's things: visible files outside the hidden folders
struct Things { int files = 0; qint64 bytes = 0; };
Things countThings(const QString &home);
// Copied into the owner's new folder ("Alex’s things · 23 Dec")
bool copyThings(const QString &from, const QString &to, uint uid, uint gid, const QString &savedBy, QString *why);
// zirah-lendd --mark-saved DIR NAME, as the owner: the copies' "saved by" mark
int markSaved(const QString &dir, const QString &savedBy);

// ---- The Partner's folder to look at: read-only, the owner's files shown as theirs ----
bool bindShare(const QString &from, const QString &to, uint ownerUid, uint ownerGid, uint uid, uint gid, QString *why);

// ---- Walls in the file system ----
// Each person's home made 0700 while it's lent; the modes before, to put back
QJsonObject closeHomes();
void reopenHomes(const QJsonObject &before);
// The borrower's units: their own /tmp, /proc showing only their own
// processes, other people's homes and runtime folders not there at all
bool writeDropIns(uint uid, const QString &user, bool homeDevices, bool internet);
// No /etc/subuid or /etc/subgid lines for a lent account (false if one stays)
bool dropSubIds(const QString &user, uint uid);
void removeDropIns(uint uid, const QString &user);

// ---- Facts for the note's checks ----
QByteArray startupPrint();   // the start-up files (ESP) and Secure Boot, as one hash
QStringList wifiInterfaces();
// The networks this computer is on: routes without a gateway (v4 or v6)
QStringList onLinkPrefixes(bool v6);
// Their apps (user@UID's app.slice) frozen at time's up, thawed for more time or the end
bool freezeApps(uint uid, bool frozen);
// Every mount under these folders, unmounted (the borrower's network drives, sticks)
void unmountUnder(const QStringList &roots);
// The app firewall's answers for the lent accounts (rule files naming their user.id)
int forgetFirewallAnswers();
bool opensnitchRunning();
// The disks here at Start (hashes of their serials, /run/zirah/lend-disks,
// 0644): the borrower may open only sticks that came later (polkit asks
// "zirah-lendd --mountable", as polkitd)
void writeDisksPresent();
void removeDisksPresent();
int mountableCheck(const QString &device, const QString &serial);

// ---- Small things ----
QByteArray randomBytes(int n);
bool writeSecret(const QString &path, const QByteArray &data);   // 0600, synced
QByteArray readSecret(const QString &path, qint64 limit = 4096);
void wipe(QByteArray &b);
bool saveJson(const QString &path, const QJsonObject &o, int mode);
QJsonObject loadJson(const QString &path);
}
