#pragma once
// Zirah Jobs' side for QML (the singleton Jobs): every job on this computer
// with its state, the schedule parser, saving and changing jobs (yours with
// your own systemd, system jobs through the root helper), logs from the
// journal, importing a crontab, and "Run while logged out".
//
// Kinds of job in the list:
//   yours   made in Zirah Jobs or with crontab (~/.config/zirah/jobs)
//   system  made in Zirah Jobs as the system (/etc/zirah/jobs)
//   own     Zirah's and Debian's own timers (in /usr): see, run, log
//   hand    timers you made by hand in ~/.config/systemd/user: run, pause, log
//
// ZIRAH_JOBS_SAMPLE=src/jobs/app/sample.json shows made-up jobs at a fixed
// time (Friday 4 December 2026, 16:40), for pictures.
//
// Nothing here asks systemd on a timer. The list is read again when systemd
// says one of its timers or services started, ended, came, went or changed
// (SystemdWatch, one for each manager; see core/watch.h), when "Run while
// logged out" is turned on or off anywhere (its folder is watched), and after
// each change made here. nowMs moves at each minute while the window is on
// screen, for "in 5 min" and the clock; nothing is read from systemd then.
#include <QDate>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;
class QFileSystemWatcher;
class QProcess;
class QWindow;
class SystemdWatch;

class JobsApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Jobs)
    QML_SINGLETON
    Q_PROPERTY(QVariantList list READ list NOTIFY changed)
    Q_PROPERTY(QVariantMap counts READ counts NOTIFY changed)
    Q_PROPERTY(QVariantList boxes READ boxes NOTIFY changed)
    Q_PROPERTY(bool linger READ linger NOTIFY changed)
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    Q_PROPERTY(bool sample READ sample CONSTANT)
    Q_PROPERTY(double nowMs READ nowMs NOTIFY tick)
    // The window is on screen (shown, not minimised, as far as Qt is told)
    Q_PROPERTY(bool shown READ shown NOTIFY shownChanged)
    Q_PROPERTY(QString user READ user CONSTANT)
    Q_PROPERTY(QStringList busy READ busy NOTIFY busyChanged)

  public:
    // Not made without a parent: QML makes its own of any singleton it can
    // (ignoring create()), and until 9 Dec 2026 a second JobsApp read every
    // job beside the window's. Now QML takes the one instance() made.
    explicit JobsApp(QObject *parent);
    ~JobsApp() override;
    static JobsApp *instance();
    static JobsApp *create(QQmlEngine *, QJSEngine *);

    QVariantList list() const { return m_list; }
    QVariantMap counts() const { return m_counts; }
    QVariantList boxes() const { return m_boxes; }
    bool linger() const { return m_linger; }
    bool loaded() const { return m_loaded; }
    bool sample() const { return m_sample; }
    double nowMs() const;
    bool shown() const { return m_shown; }
    QString user() const;
    QStringList busy() const { return m_busy; }
    // The window whose being on screen moves nowMs
    void watchWindow(QWindow *window);

    Q_INVOKABLE void refresh();
    // The Linux boxes and containers (podman, slow to ask): when the editor or
    // the import sheet opens, not on a timer
    Q_INVOKABLE void refreshBoxes();
    Q_INVOKABLE QVariantMap job(const QString &key) const;
    // {ok, error, note, words, cron, calendar: [lines], next: [ms…], schedule}
    Q_INVOKABLE QVariantMap parse(const QString &text, const QString &mode) const;
    // When a job's planned runs fall between the two times (ms)
    Q_INVOKABLE QVariantList runs(const QString &key, double fromMs, double toMs) const;
    Q_INVOKABLE QVariantList scheduleRuns(const QVariantMap &schedule, double fromMs, double toMs) const;
    // A run in plain words: {title, text, short}
    Q_INVOKABLE QVariantMap explainRun(const QString &key, const QVariantMap &run) const;
    Q_INVOKABLE QString duration(double ms) const;

    Q_INVOKABLE void save(const QVariantMap &form);
    Q_INVOKABLE void remove(const QString &key);
    Q_INVOKABLE void pause(const QString &key, bool paused);
    Q_INVOKABLE void runNow(const QString &key);
    Q_INVOKABLE void stop(const QString &key);
    Q_INVOKABLE void setLinger(bool on);
    // The journal's lines of one run (ms; until 0: up to now) → logReady
    Q_INVOKABLE void log(const QString &key, double fromMs, double untilMs);
    // A running job's lines as they come (journalctl --follow) → logReady,
    // with all its lines so far each time, until unfollow(the number it
    // gave) or another follow. 0: not followed (the lines so far come once)
    Q_INVOKABLE int follow(const QString &key, double fromMs);
    Q_INVOKABLE void unfollow(int token);

    // A pasted or opened crontab: what each line becomes
    Q_INVOKABLE QVariantList importText(const QString &text) const;
    Q_INVOKABLE void importApply(const QVariantList &rows, const QString &where, const QString &target);
    Q_INVOKABLE QString readFile(const QString &path) const;
    Q_INVOKABLE void copy(const QString &text) const;
    Q_INVOKABLE void openConsole() const;
    Q_INVOKABLE void openWorkflow(const QString &workflowId) const;
    // A "Back up lockers" job: Lockers' last run, locker by locker
    // (~/.local/state/zirah/lockers-copies.json lastRun), and its Copies page
    Q_INVOKABLE QVariantMap lockersRun() const;
    Q_INVOKABLE void openLockersCopies() const;
    // Zirah's file picker (the desktop portal) → fileChosen(purpose, path)
    Q_INVOKABLE void chooseFile(const QString &purpose, const QString &title);
    void setBusy(const QString &key, bool on);

  signals:
    void changed();
    void tick();
    void shownChanged();
    void busyChanged();
    // kind: save, delete, pause, run, stop, linger, import; key of the job
    void done(const QString &kind, bool ok, const QString &text, const QString &key);
    void logReady(const QString &key, double fromMs, const QVariantList &lines);
    void fileChosen(const QString &purpose, const QString &path);

  protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

  private slots:
    void onPortalResponse(uint response, const QVariantMap &results);

  private:
    void loadSample();
    QString m_choosing;
    void helper(const QString &key, const QString &kind, const QStringList &args, const QByteArray &input);
    void lookSoon(const QString &why);
    void watchLinger();
    void updateShown();
    void onTick();
    void stopFollowing();
    QVariantList m_list;
    QVariantMap m_counts;
    QDate m_countedOn;
    QVariantList m_boxes;
    bool m_linger = false;
    bool m_loaded = false;
    bool m_sample = false;
    QVariantMap m_sampleLogs;
    QStringList m_busy;
    bool m_refreshing = false, m_again = false;
    bool m_boxing = false, m_boxAgain = false;
    // systemd's signals → one look per burst (m_soon), from the first one's time
    SystemdWatch *m_userWatch = nullptr, *m_systemWatch = nullptr;
    QTimer m_soon;
    qint64 m_burstFirst = 0;
    QFileSystemWatcher *m_lingerWatch = nullptr;
    // The minute's turn, only while the window is on screen
    QPointer<QWindow> m_window;
    bool m_shown = false;
    QTimer m_tick;
    // The run being followed
    QProcess *m_follow = nullptr;
    int m_followToken = 0;   // the page that asked last
    QString m_followKey;
    qint64 m_followFrom = 0;
    QByteArray m_followPartial;
    QVariantList m_followLines;
    QTimer m_followSend;
};
