#pragma once
// Older versions on the system bus: org.zirah.Versions at /org/zirah/Versions.
// Anyone may call it, and each person sees and changes only their own files'
// versions. Programs inside walls (store apps, Linux boxes, Windows apps,
// Zirah's sealed readers) are turned away: what a person took out of a file
// is none of their business. What makes the keeping weaker (off, fewer days,
// a folder left alone, deleting them all) asks for the person's own password,
// so a program that damages files can't clear the way first.
#include "../core/store.h"
#include "watch.h"

#include <QDBusContext>
#include <QDBusUnixFileDescriptor>
#include <QObject>
#include <QSet>
#include <QTimer>

namespace zirah
{
struct BusCaller;
}

namespace versions
{
class Service : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Versions1")

  public:
    explicit Service(const QString &folder, QObject *parent = nullptr);
    bool start(std::function<void()> alive);

  public slots:
    /**
     * A file's older versions, as JSON: {versions: [{id, time, size}] oldest
     * first, the file as it is now left out; on, days; why: "" when its
     * versions are kept, else "off", "hidden", "cloud", "machine",
     * "elsewhere", "big", "kind", "left", "outside" or "trash"}.
     */
    Q_SCRIPTABLE QString List(const QString &path);
    /** A version's bytes, to read. */
    Q_SCRIPTABLE QDBusUnixFileDescriptor Open(qlonglong id);
    /** Keep the file as it is right now (before an older one is put back). Its number, or 0. */
    Q_SCRIPTABLE qlonglong Keep(const QString &path);
    Q_SCRIPTABLE void ForgetFile(const QString &path);
    /** {on, days, left: [paths], used, everyone, cap, files, versions, short, recent: [{path, time, count}]} */
    Q_SCRIPTABLE QString Status();
    /** Any of {on, days, left}. */
    Q_SCRIPTABLE void SetChoice(const QString &json);
    Q_SCRIPTABLE void DeleteAll();
    // Travel mode (src/travel), for its engine alone: a folder's versions are packed with it,
    // gone from here for good (written over first), and back when it's unpacked
    /** {versions: [{id, path, time, kept, size}]} */
    Q_SCRIPTABLE QString ListFolder(const QString &folder);
    Q_SCRIPTABLE qlonglong PutBack(const QString &path, qlonglong time, qlonglong kept, const QDBusUnixFileDescriptor &bytes);
    Q_SCRIPTABLE void ForgetFolder(const QString &folder);

  signals:
    Q_SCRIPTABLE void Changed(uint uid);

  private slots:
    void prepareForSleep(bool sleeping);

  private:
    /** A person of this computer, not in walls; @who: the bus's answer, with its pidfd, for the checks that follow */
    bool caller(uint *uid, zirah::BusCaller *who = nullptr);
    bool travels(uint *uid);
    void authorize(const QString &action, const std::function<void()> &then);
    void look();        // at the disk, and the keeping rule
    void inhibit();
    void tell(uint uid);

    Store m_store;
    Watch m_watch;
    QTimer m_look, m_tell;
    QSet<uint> m_changed;
    QDBusUnixFileDescriptor m_awake;   // logind waits for us before sleep while this is open
    qint64 m_thinned = 0;
    bool m_short = false;
};
}
