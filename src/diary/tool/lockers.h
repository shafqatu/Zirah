#pragma once
// The three kinds of lockers, as putting back sees them (core/ways.h,
// Locker): which folders are the app's own, how it's closed, what else has to
// go back with them, and whether it starts.
//
//   A Windows app   its drive, over the account's empty one (src/windows)
//   A Store app     ~/.var/app/<id>; its program comes from Flathub, at the
//                   version of that day (zirah-store-helper backto)
//   A Linux box     the box's own layer, its apps' hidden settings folders in
//                   "Linux files/<box>" and Lockers' notes about its apps. The
//                   whole box goes back, with every app in it. Its files belong
//                   to the box's other user IDs, so this part of the work runs
//                   inside `podman unshare`, where they can be read and given
//                   back; what needs the session is asked from outside (Ask).
//
// What isn't the app's own stays: the person's folders, what the app was
// allowed, and the files that are in plain sight in a box's home.
#include "../core/keys.h"
#include "../core/ways.h"

#include <atomic>
#include <functional>
#include <memory>

namespace diary
{
/** What the pages say about an app. */
struct About
{
    bool here = false;       // it's installed
    QString name, icon;
    QString version;
    QString system;          // a box's: "debian"
    QString letter, hue;     // and its badge
    qint64 since = 0;        // when it came
    QStringList start;       // the command that starts it
    QStringList shared;      // names of the other apps of its locker
};
About aboutApp(const Key &key);
/** The app an entry in Applications starts; not valid for one without a diary. */
Key keyOfEntry(const QString &desktopId);

/** Whether anything of it runs now. */
bool inUse(const Key &key);
/** Every locker here that has ways back or could have: "windows:…", "flatpak:…", "box:…". */
QStringList lockersHere();

/** Asks whoever can: "close" and "start" of a box, from inside its user IDs. */
using Ask = std::function<bool(const QString &what, QString *why)>;

/** Null when it isn't here. `box`: boxFacts() of it, for a box. */
std::unique_ptr<Locker> openLocker(const Key &key, Ways *ways, const QJsonObject &box = {}, const Ask &ask = {});
/** A box as Podman has it: {"box", "id", "upper", "base", "running", "versions"}; empty when there's none. */
QJsonObject boxFacts(const QString &box);

/** Closed, and kept closed until `hold` goes away. */
class Hold
{
  public:
    ~Hold();
    bool close(const Key &key, QString *why);
    void letGo();
  private:
    int m_fd = -1;
    QString m_busy;          // a box: told to zirah-box while it lasts
};
/** Starts it as the dock would and sees whether it stays up. */
bool startsWell(const Key &key, QString *why);

QString waysRoot();
/** A program's output, with Zirah's own search path; `ok` when it ended well. */
QByteArray output(const QStringList &command, bool *ok = nullptr, int ms = 30000, const QByteArray &in = {});
}
