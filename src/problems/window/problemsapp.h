// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Zirah's problem reports, the window (../CONTRACT.md; the canvas boards
// ReportProblem and ReportsAround): a crash's report to read before it goes,
// a problem told in your own words, what came of sending, what waits, a report
// sent before, the privacy page and how a report travels.
#include "make.h"

#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;

class ProblemsApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Problems)
    QML_SINGLETON
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Problems1")
    // loading, crash (A2), problem (A4), look (the problem's report, A2's way), check (Zirah
    // Doctor's check of this computer), sent (A3), waiting (A5), see (a report kept here),
    // privacy (B4), how (B5), gone (no crash found, or a check that can't be read), off
    Q_PROPERTY(QString page READ page NOTIFY pageChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(QString host READ host CONSTANT)                 // "reports.zirah.org"
    Q_PROPERTY(QVariantMap blanks READ blanks CONSTANT)         // the privacy page's: keeper, contact ("" = not filled in yet)
    Q_PROPERTY(QString chosen READ chosen NOTIFY changed)       // ask, itself, never
    Q_PROPERTY(QString since READ since NOTIFY changed)         // when "by themselves" was chosen, as people read it
    // The report being made
    Q_PROPERTY(QString kind READ kind NOTIFY changed)           // crash, problem, check
    Q_PROPERTY(QString subject READ subject NOTIFY changed)     // crash, oom (Linux stopped it for its memory), problem, log (a line of the log), check
    Q_PROPERTY(QVariantMap app READ app NOTIFY changed)         // {id, name, when}
    Q_PROPERTY(QString paper READ paper NOTIFY changed)         // exactly what goes
    Q_PROPERTY(QVariantList tags READ tags NOTIFY changed)      // [{tag, count}] what was taken out
    Q_PROPERTY(QVariantMap parts READ parts NOTIFY changed)     // {frames, log, facts}: on or off
    Q_PROPERTY(QString factsLine READ factsLine NOTIFY changed)
    Q_PROPERTY(int logCount READ logCount NOTIFY changed)       // how many lines the app wrote
    Q_PROPERTY(QString logPreview READ logPreview NOTIFY changed)   // a problem's log lines, cleaned
    Q_PROPERTY(QString size READ size NOTIFY changed)           // "2.1 KB"
    Q_PROPERTY(QString words READ words WRITE setWords NOTIFY changed)
    Q_PROPERTY(QString happened READ happened WRITE setHappened NOTIFY changed)
    Q_PROPERTY(QString expected READ expected WRITE setExpected NOTIFY changed)
    Q_PROPERTY(QString problemKind READ problemKind WRITE setProblemKind NOTIFY changed)
    Q_PROPERTY(QVariantList apps READ apps CONSTANT)            // for a problem with no app named: Zirah's apps
    // A check of this computer: {list (the second tick), name ("Acer Swift 3"), chips, zirah,
    // month, parts: [{key, verdict}] in the list's order}: the row as it would go on the list
    Q_PROPERTY(QVariantMap check READ check NOTIFY changed)
    // What came of it, and what waits
    Q_PROPERTY(QVariantMap result READ result NOTIFY changed)   // {number, when, error}
    Q_PROPERTY(QVariantList waitingList READ waitingList NOTIFY changed)
    Q_PROPERTY(QVariantMap seen READ seen NOTIFY changed)       // a report kept here

  public:
    static ProblemsApp *instance();
    static ProblemsApp *create(QQmlEngine *, QJSEngine *);
    void start(const QStringList &args);

    QString page() const { return m_page; }
    bool busy() const { return m_busy; }
    bool available() const;
    QString host() const;
    QVariantMap blanks() const;
    QString chosen() const;
    QString since() const;
    QString kind() const { return m_draft.kind; }
    QString subject() const { return m_draft.about.isEmpty() ? m_draft.kind : m_draft.about; }
    QVariantMap app() const;
    QString paper() const { return m_paper; }
    QVariantList tags() const;
    QVariantMap parts() const;
    QString factsLine() const { return m_draft.facts.line(); }
    int logCount() const;
    QString logPreview() const;
    QString size() const;
    QString words() const { return m_draft.words; }
    QString happened() const { return m_draft.happened; }
    QString expected() const { return m_draft.expected; }
    QString problemKind() const { return m_draft.problemKind; }
    QVariantList apps() const;
    QVariantMap check() const;
    QVariantMap result() const { return m_result; }
    QVariantList waitingList() const;
    QVariantMap seen() const { return m_seen; }

    void setWords(const QString &w);
    void setHappened(const QString &w);
    void setExpected(const QString &w);
    void setProblemKind(const QString &k);

    /** The text as rich text for a read-only TextEdit, its tags marked in these colours */
    Q_INVOKABLE QString marked(const QString &text, const QString &bg, const QString &ink) const;
    Q_INVOKABLE void setPart(const QString &name, bool on);
    /** A check: also add this computer to the public list on zirah.org (off at the start) */
    Q_INVOKABLE void setList(bool on);
    Q_INVOKABLE void pickApp(const QString &appId);
    /** The selected words, wherever they stand, become ‹taken out› */
    Q_INVOKABLE void takeOut(const QString &part);
    Q_INVOKABLE void putBack();
    /** A problem: on to the report as it goes */
    Q_INVOKABLE void look();
    Q_INVOKABLE void send();
    Q_INVOKABLE void dontSend(const QString &id);
    /** A sent report: the receiver is asked to delete it (with its key); a waiting one is simply deleted */
    Q_INVOKABLE void askDelete(const QString &id);
    Q_INVOKABLE void showPage(const QString &page);
    Q_INVOKABLE void back();
    Q_INVOKABLE void openPrivacySettings();
    Q_INVOKABLE void close();

  public slots:
    /** A later start hands its arguments to the open window */
    Q_SCRIPTABLE void Show(const QStringList &args, const QString &token);

  signals:
    void pageChanged();
    void changed();
    void raise();

  private:
    // Private: QML would otherwise make a second one of its own (a default-
    // constructible singleton is built by QML, not through create())
    explicit ProblemsApp(QObject *parent = nullptr);
    void go(const QString &page);
    void remake();
    void loadCrash(qint64 pid, const QString &appId, const QString &appName);
    void loadOutOfMemory(qint64 pid, const QDateTime &when, const QString &appId, const QString &appName);
    void loadLogLine(const QString &cursor);
    void loadProblem(const QString &appId, qint64 pid);
    void loadCheck(const QString &path);
    void see(const QString &id);
    QString appNameOf(const QString &appId) const;

    QString m_page = QStringLiteral("loading");
    QStringList m_history;
    bool m_busy = false;
    problems::Draft m_draft;
    QString m_checkFile;   // the check file it came from (--check)
    void keepListedOnStick(const QString &number, const QString &key);
    problems::Scrubber m_scrubber;
    QString m_paper;
    QMap<QString, int> m_counts;
    QVariantMap m_result, m_seen;
    qint64 m_pid = 0;
};
