#pragma once
// The shell's printing card (canvas board PrintEmail, step Printing): when
// something is sent to a printer, the print sheet closes at once and a card
// in the top right corner follows the pages to the printer, with Stop and
// Show queue (Control Panel › Printers & Scanners). The app stays usable.
//
// Zirah's print sheet (src/common/print) leaves a note for each job it hands
// to CUPS in $XDG_RUNTIME_DIR/zirah-print-jobs/<job>.json: the job's number,
// the app, and how many pages it should come to. Only the number is
// trusted: the title, the printer and the progress come from CUPS itself,
// and a job that isn't this person's own isn't shown. CUPS is asked only
// while a note is waiting, so cupsd (socket-activated) isn't kept running.
#include <QHash>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QFileSystemWatcher;

class PrintJobs : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(PrintJobs)
    QML_SINGLETON
    // [{job, title, printer, printerLabel, app, state (waiting|printing|held|stopped|done|failed|cancelled),
    //   done, total, percent (-1 not known), line, sub}]
    Q_PROPERTY(QVariantList cards READ cards NOTIFY cardsChanged)

  public:
    explicit PrintJobs(QObject *parent = nullptr);
    QVariantList cards() const { return m_cards; }

    Q_INVOKABLE void stop(int job);
    Q_INVOKABLE void dismiss(int job);
    /** Control Panel › Printers & Scanners, where the queue is. */
    Q_INVOKABLE void showQueue();

    struct Job
    {
        int id = 0;
        QString app, notePath;
        int expected = 0;
        qint64 noted = 0;
        // From CUPS
        bool known = false, mine = true;
        QString title, printer, printerLabel, reason;
        int state = 3, done = 0, total = 0;
        qint64 finishedAt = 0;      // ms since epoch, once it ended
        bool stopping = false;
    };

  signals:
    void cardsChanged();

  private:
    void scan();
    void poll();
    void apply(const QHash<int, Job> &fresh);
    void rebuild();
    QString m_dir;
    QFileSystemWatcher *m_watcher = nullptr;
    QHash<int, Job> m_jobs;
    QVariantList m_cards;
    QTimer m_tick;
    bool m_polling = false;
};
