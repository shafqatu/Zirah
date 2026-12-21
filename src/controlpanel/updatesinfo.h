#pragma once
// Control Panel › Updates & Recovery: Zirah's updates, from its update
// service (zirah-updated, src/updated: org.zirah.Updates1 on the system
// bus). It keeps two copies of Zirah: an update is downloaded into the copy
// not in use and switched to when you restart; a version that doesn't start
// sends the computer back to the other copy by itself. The page shows where
// that stands (status, the service's Status() as JSON) and asks the service to
// check, download, restart, go back, try a version again… Calls that may ask
// for an administrator's password wait for the shell's prompt; none blocks.
//
// Without the service (a build that isn't sealed), the page says updates come
// with the sealed Zirah. Either way: whether the disk is encrypted (so
// whether there's a recovery key), and starting in recovery mode once
// (zirah-settings-helper recovery, after an administrator's password, then a
// restart); saving a report of how updates and start-ups went (zirah-settings-
// helper report) where the person picks.
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantMap>

class UpdatesInfo : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(UpdatesInfo)
    QML_SINGLETON
    Q_PROPERTY(QString built READ built CONSTANT)          // "2 December 2026"
    Q_PROPERTY(bool encrypted READ encrypted CONSTANT)     // the system disk is (LUKS)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)         // recovery mode being set up
    Q_PROPERTY(QString error READ error NOTIFY changed)    // what went wrong, in plain words
    // The update service
    Q_PROPERTY(bool service READ service NOTIFY statusChanged)       // it answered
    Q_PROPERTY(bool loaded READ loaded NOTIFY statusChanged)         // the first answer (or none) came
    Q_PROPERTY(QVariantMap status READ status NOTIFY statusChanged)  // Status(): Current, Previous, Available, State…
    // A call on its way: check | download | pause | restart | goback | tryagain | skip | channel | auto | metered | ""
    Q_PROPERTY(QString pending READ pending NOTIFY changed)
    // The version whose "went back by itself" card was put away here
    Q_PROPERTY(QString dismissedWentBack READ dismissedWentBack NOTIFY changed)
    // "Save a report": being made, why it wasn't, and the file once saved
    Q_PROPERTY(bool reportBusy READ reportBusy NOTIFY changed)
    Q_PROPERTY(QString reportError READ reportError NOTIFY changed)
    Q_PROPERTY(QString reportSaved READ reportSaved NOTIFY changed)

public:
    explicit UpdatesInfo(QObject *parent = nullptr);
    QString built() const;
    bool encrypted() const;
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }
    bool service() const { return m_service; }
    bool loaded() const { return m_loaded; }
    QVariantMap status() const { return m_status; }
    QString pending() const { return m_pending; }
    QString dismissedWentBack() const { return m_dismissedWentBack; }
    bool reportBusy() const { return m_reportBusy; }
    QString reportError() const { return m_reportError; }
    QString reportSaved() const { return m_reportSaved; }

    /** Set up recovery mode for the next start (asks for a password); recoveryReady() then */
    Q_INVOKABLE void prepareRecovery();
    Q_INVOKABLE void restart();

    /** Read Status() again (it also comes by itself when the service says it changed) */
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void check();
    Q_INVOKABLE void download();
    Q_INVOKABLE void pause();
    /** Restarts the computer into the version that's ready */
    Q_INVOKABLE void restartToUpdate();
    /** Asks for an administrator's password, then restarts into the previous version */
    Q_INVOKABLE void goBack();
    /** Restarts into that version once more */
    Q_INVOKABLE void tryAgain(const QString &version);
    Q_INVOKABLE void skip(const QString &version);
    /** stable | beta; asks for an administrator's password */
    Q_INVOKABLE void setChannel(const QString &channel);
    Q_INVOKABLE void setAutoDownload(bool on);
    // How updates come: "auto" | "ask" | "manual" (0.9.6)
    Q_INVOKABLE void setMode(const QString &how);
    // A version the person skipped, taken after all
    Q_INVOKABLE void unskip(const QString &version);
    Q_INVOKABLE void setWaitOnMetered(bool on);
    /** Put away the "went back by itself" card for that version (kept on this computer) */
    Q_INVOKABLE void dismissWentBack(const QString &version);
    Q_INVOKABLE void clearError();
    /** "1.4 GB" */
    Q_INVOKABLE QString bytes(double n) const;

    /** Where a report can go: [{name, path, drive}] (Documents, Desktop, Downloads, drives plugged in) */
    Q_INVOKABLE QVariantList reportPlaces() const;
    /** A report of updates and start-ups (zirah-settings-helper report: an administrator's
        password; names and addresses left out), saved as a text file in `folder` */
    Q_INVOKABLE void saveReport(const QString &folder);
    Q_INVOKABLE void clearReport();

signals:
    void changed();
    void statusChanged();
    void recoveryReady();

private slots:
    void serviceChanged();

private:
    void call(const QString &method, const QVariantList &args, const QString &what);
    void read();

    bool m_busy = false;
    QString m_error;
    bool m_service = false, m_loaded = false;
    bool m_reading = false, m_readAgain = false;
    QVariantMap m_status;
    QString m_pending;
    QString m_dismissedWentBack;
    bool m_reportBusy = false;
    QString m_reportError, m_reportSaved;
    QTimer m_soon;   // the service's Changed() signals, a few at a time
};
