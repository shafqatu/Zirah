#pragma once
// `zirah-backup run`: one backup, if one is due (or now), then thinning out
// the old ones by the keeping rule, writing what happens to the status file
// as it goes (the Control Panel shows it).
#include "backupcore.h"

#include <QElapsedTimer>
#include <QJsonObject>
#include <QProcessEnvironment>

#include <functional>

namespace zirah::backup
{
class Runner
{
  public:
    explicit Runner(bool now, bool first = false) : m_now(now), m_first(first) {}
    int exec();

  private:
    struct Result
    {
        int code = -1;
        QByteArray out;   // stdout, when there's no line handler
        QByteArray err;
    };
    Result restic(const QStringList &args, const std::function<void(const QJsonObject &)> &onLine = {});
    bool backUp(const QStringList &paths = {}, const QString &tag = {});
    // --first: the most important folders, one backup each, before everything
    bool backUpFirst();
    void thinOut();
    void makeRoom(bool urgent);
    void rememberSnapshots();
    void measure();
    void onLine(const QJsonObject &line);
    void fail(const Problem &p);
    // Why a day has no backup ("away": the drive wasn't there, "failed"), for the
    // professor's weekly report (src/report)
    // "travelling": the backup's password waits at home (src/travel)
    void noteMissed(const QString &why);
    void finish();
    void save(bool now);

    bool m_now = false;
    bool m_first = false;
    Config m_config;
    QString m_repo;
    QString m_mount;   // the drive's, for a drive
    QProcessEnvironment m_env;
    QJsonObject m_status;
    QJsonObject m_summary;
    Problem m_problem;
    int m_unreadable = 0;
    QString m_unreadableExample;
    QElapsedTimer m_saved;
};
}
