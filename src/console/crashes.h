#pragma once
// Console's crash reports: programs that crashed (systemd-coredump) or were
// stopped for using all memory (the kernel's log), in the last 7 days.
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

class CrashReports : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Crashes)
    QML_SINGLETON
    Q_PROPERTY(QVariantList list READ list NOTIFY changed)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(QVariantMap details READ details NOTIFY detailsChanged)
    // Problem reports are on in this Zirah (src/problems: a report server is set)
    Q_PROPERTY(bool reports READ reports CONSTANT)

  public:
    explicit CrashReports(QObject *parent = nullptr);
    QVariantList list() const { return m_list; }
    bool loading() const { return m_loading; }
    bool available() const;
    QVariantMap details() const { return m_details; }

    Q_INVOKABLE void reload();
    /** Fetch the details of one report (filled into `details`). */
    Q_INVOKABLE void open(const QString &key);
    /** Take a report off the list (the system keeps the file until it expires). */
    Q_INVOKABLE void dismiss(const QString &key);
    /** Start the crashed app again; "" or why not. */
    Q_INVOKABLE QString reopen(const QString &key);
    Q_INVOKABLE QString reportText() const;
    bool reports() const;
    /** The crash's report, read before it goes (zirah-problems --crash) */
    Q_INVOKABLE void sendReport(const QString &key);

  signals:
    void changed();
    void detailsChanged();

  private:
    QVariantMap find(const QString &key) const;
    QVariantList m_list;
    QVariantMap m_details;
    bool m_loading = false;
};
