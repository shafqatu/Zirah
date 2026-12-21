#pragma once
// Lockers › Copies (13 December 2026): copies of boxes, containers, projects
// and VMs in Zirah Backup, made at night by a Zirah Jobs job ("Back up
// lockers") or by Back up now, and put back from here. The work is done by
// zirah-lockers-copy (copy/copytool.h), as its own user unit, so it goes on
// when this window closes; this reads what it writes:
//   its list           zirah-lockers copies --json (restic, a few seconds),
//                      remembered in ~/.cache/zirah/lockers-copies.json for
//                      when the backup drive is away
//   what it's doing    $XDG_RUNTIME_DIR/zirah-lockers/copy-progress.json
//   how it went        ~/.local/state/zirah/lockers-copies.json
//   how to copy each   ~/.config/zirah/lockers/copies.json (written here)
//   the job            ~/.config/zirah/jobs/*.json whose command is
//                      "zirah-lockers backup NAME…"
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;

namespace lockers
{
class Copies : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Copies)
    QML_SINGLETON
    // Every locker that has copies or is here: { name, kind, here, copies:
    // [{ id, time (ms), complete, added, bytes, parts: [{ part, added, bytes }] }],
    // count, last (ms), lastBytes, parts: [{ key, label, bytes }] (the last
    // copy's), result, why, inJob, held (s, paused) }; here first, then gone
    Q_PROPERTY(QVariantList lockers READ lockers NOTIFY changed)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    // "" | away (the drive isn't plugged in) | notSetUp | failed
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    Q_PROPERTY(QString where READ where NOTIFY changed)
    // The last 14 nights: [{ day (ms), added, away }]
    Q_PROPERTY(QVariantList nights READ nights NOTIFY changed)
    // The last run: { start, end (ms), by, rows: [{ name, kind, result, why, seconds, added, read }], kept, count }
    Q_PROPERTY(QVariantMap lastRun READ lastRun NOTIFY changed)
    // The job: { id, name, names, when, next (ms), paused } or {}
    Q_PROPERTY(QVariantMap job READ job NOTIFY changed)
    // A copy being made or put back: { what (backup|restore), name, as, kind, stage, partRead, partTotal, names, index }
    Q_PROPERTY(bool busy READ busy NOTIFY progressChanged)
    Q_PROPERTY(QVariantMap progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(bool sample READ sample CONSTANT)

public:
    explicit Copies(QObject *parent);
    static Copies *instance();
    static Copies *create(QQmlEngine *, QJSEngine *) { return instance(); }

    QVariantList lockers() const { return m_lockers; }
    bool loading() const { return m_loading; }
    QString problem() const { return m_problem; }
    QString where() const { return m_where; }
    QVariantList nights() const { return m_nights; }
    QVariantMap lastRun() const { return m_lastRun; }
    QVariantMap job() const { return m_job; }
    bool busy() const { return !m_progress.isEmpty(); }
    QVariantMap progress() const { return m_progress; }
    bool sample() const { return m_sample; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE QVariantMap locker(const QString &name) const;
    // How a container's copies are made: { how: pause|running|stop, image, changes, leaveOut: [] }
    Q_INVOKABLE QVariantMap settingsFor(const QString &name) const;
    Q_INVOKABLE void setSetting(const QString &name, const QString &key, const QVariant &value);
    Q_INVOKABLE void backUpNow(const QStringList &names);
    // mode: beside | inPlace
    Q_INVOKABLE void putBack(const QString &name, const QString &copy, const QString &mode);
    // What a copy holds (its settings.json): manifestReady(name, copy, map)
    Q_INVOKABLE void lookInside(const QString &name, const QString &copy);
    // The name a copy put back beside gets, and its day in words
    Q_INVOKABLE QString besideName(const QString &name, double time) const;
    Q_INVOKABLE QString dayWords(double time) const;
    Q_INVOKABLE QString whenWords(double time) const;
    Q_INVOKABLE void openJob();
    Q_INVOKABLE void openBackupSettings();
    // Adds it to the job's command (or makes a new job in Zirah Jobs)
    Q_INVOKABLE void addToJob(const QString &name);
    Q_INVOKABLE void stop();

signals:
    void changed();
    void progressChanged();
    void manifestReady(const QString &name, const QString &copy, const QVariantMap &manifest);
    void done(const QString &what, bool ok, const QString &message);

private:
    void readList(const QByteArray &json, bool fromCache);
    void readState();
    void takeLastRun();      // lastRun with kept/count/startMs/endMs from m_state
    void readJob();
    void readProgress();
    void startUnit(const QString &what, const QStringList &args);
    void build();

    bool m_sample = false;
    bool m_loading = false;
    QString m_problem, m_where;
    QVariantList m_lockers, m_nights;
    QVariantMap m_lastRun, m_job, m_progress, m_state;
    QVariantList m_listed;   // from the backup: [{ name, kind, copies }]
    QProcess *m_list = nullptr;
    QProcess *m_unit = nullptr;
    QTimer m_poll;
};
}
