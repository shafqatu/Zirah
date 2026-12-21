#pragma once
// What Zirah Jobs does with systemd's own signals, as plain functions (the
// D-Bus side is in app/systemdwatch.cpp; these are tested on their own).
//
// The window doesn't ask systemd every few seconds. It subscribes to each
// manager (yours on the session bus, the system's on the system bus) and
// looks again only when something it shows has changed:
//   UnitNew, UnitRemoved      a timer came or went (not services: asking
//                             about one loads it into memory and later out
//                             again, which would answer every look with
//                             another)
//   JobNew, JobRemoved        a timer or a shown service starting or stopping,
//                             and any zirah-job-* unit (a job made a moment
//                             ago, before the list knows it)
//   UnitFilesChanged          something was turned on or off
//   Reloading(false)          a daemon-reload ended: every job saved in Zirah
//                             Jobs, with crontab or in Zirah Workflows ends
//                             with one, as does the system helper's
//   PropertiesChanged         from a shown timer or service only (one match
//                             rule per unit, so the bus daemon drops the
//                             others' before they reach the app), and only
//                             when its state, next or last time or result
//                             has a new value: systemd sends every property
//                             of the interface each time, so a service's
//                             status text would otherwise count too
// A burst (a save is a reload, an enable and a restart) brings one look.
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace jobs
{

// systemd's object path for a unit: /org/freedesktop/systemd1/unit/ and its
// name with everything but letters and digits (and a digit at the start) as
// _xx, as systemd's bus_label_escape does: zirah-job-x.timer →
// /org/freedesktop/systemd1/unit/zirah_2djob_2dx_2etimer
QString unitPath(const QString &unit);

// The units the window shows from one manager
struct Watched
{
    QSet<QString> timers;   // every timer that manager listed
    QSet<QString> units;    // the timers and services in the window
    bool operator==(const Watched &o) const { return timers == o.timers && units == o.units; }
};

// UnitNew (came) or UnitRemoved
bool unitSignalMatters(const QString &unit, bool came, const Watched &w);
// JobNew or JobRemoved
bool jobSignalMatters(const QString &unit, const Watched &w);

// The values the window shows, from the units' PropertiesChanged
class UnitStates
{
  public:
    // True when one of them is new or changed (or invalidated): look again
    bool changed(const QString &path, const QString &interface, const QVariantMap &values, const QStringList &invalidated);
    void forget(const QString &path) { m_seen.remove(path); }
    void clear() { m_seen.clear(); }

  private:
    QHash<QString, QVariantMap> m_seen;   // path → "Interface.Property" → value
};

// One look per burst: the first signal waits quietMs for more; each one after
// it moves the look on, but never past mostMs after the first. Returns when
// to look (ms), given the burst's first and latest signal.
qint64 lookAt(qint64 firstMs, qint64 latestMs, int quietMs = 150, int mostMs = 1000);

}
