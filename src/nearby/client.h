#pragma once
// The window's link to the background service (org.zirah.Nearby), as the
// QML singleton Nearby (module Zirah.Nearby). The service does the work;
// this keeps a copy of its state for the pages and passes the person's
// choices on. While the window is open the service stays, and while the
// Send page shows it announces this computer and keeps the list fresh.
//
// ZIRAH_NEARBY_SAMPLE=file.json shows that state instead of the service's
// (pictures of the window for the design checks; nothing is sent).
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class NearbyClient : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Nearby)
    QML_SINGLETON
    Q_PROPERTY(QVariantMap status READ status NOTIFY changed)
    Q_PROPERTY(QVariantList peers READ peers NOTIFY changed)
    Q_PROPERTY(QVariantList jobs READ jobs NOTIFY changed)
    Q_PROPERTY(QVariantList incoming READ incoming NOTIFY changed)
    Q_PROPERTY(QVariantList history READ history NOTIFY changed)
    Q_PROPERTY(QVariantList known READ known NOTIFY changed)
    Q_PROPERTY(QVariantList notKept READ notKept NOTIFY changed)
    Q_PROPERTY(QString code READ code NOTIFY changed)
    // Share by link while open: {url, qr: [rows], until, files, fetched}
    Q_PROPERTY(QVariantMap link READ link NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    // Files and text picked to send, before a device is chosen: [{path, name, size, mime, image}]
    Q_PROPERTY(QVariantList pending READ pending NOTIFY pendingChanged)
    Q_PROPERTY(QString page READ page WRITE setPage NOTIFY pageChanged)

public:
    explicit NearbyClient(QObject *parent = nullptr);
    static NearbyClient *instance();

    QVariantMap status() const { return m_status; }
    QVariantList peers() const { return m_status.value(QStringLiteral("peers")).toList(); }
    QVariantList jobs() const { return m_status.value(QStringLiteral("jobs")).toList(); }
    QVariantList incoming() const { return m_status.value(QStringLiteral("incoming")).toList(); }
    QVariantList history() const { return m_status.value(QStringLiteral("history")).toList(); }
    QVariantList known() const { return m_status.value(QStringLiteral("known")).toList(); }
    QVariantList notKept() const { return m_status.value(QStringLiteral("notKept")).toList(); }
    QString code() const { return m_code; }
    QVariantMap link() const { return m_link; }
    bool running() const { return m_running; }
    QVariantList pending() const { return m_pending; }
    QString page() const { return m_page; }
    void setPage(const QString &page);

    // ---- choices
    Q_INVOKABLE void setMode(const QString &mode);
    Q_INVOKABLE void useHere();
    Q_INVOKABLE void setLooking(bool on);
    Q_INVOKABLE void lookHarder();
    Q_INVOKABLE QString addAddress(const QString &host);
    Q_INVOKABLE void setName(const QString &name);
    Q_INVOKABLE void setSaveDir(const QString &dir);
    Q_INVOKABLE void clearHistory();
    Q_INVOKABLE void keep(const QString &fingerprint);
    Q_INVOKABLE void forget(const QString &fingerprint);
    Q_INVOKABLE void setAutoAccept(const QString &fingerprint, bool on);
    Q_INVOKABLE void rename(const QString &fingerprint, const QString &name);

    // ---- sending: what's picked goes to a device (or the files given)
    Q_INVOKABLE void addFiles(const QVariantList &urlsOrPaths);
    Q_INVOKABLE void removePending(int index);
    Q_INVOKABLE void clearPending();
    Q_INVOKABLE QString send(const QString &peerId, const QString &text = {});
    Q_INVOKABLE QString sendFiles(const QString &peerId, const QVariantList &urlsOrPaths);
    Q_INVOKABLE void cancel(const QString &job);
    Q_INVOKABLE void giveCode(const QString &job, const QString &code);
    /** The files picked, shared by link for a phone without LocalSend. "" or why not. */
    Q_INVOKABLE QString shareLink();
    Q_INVOKABLE void stopLink();

    // ---- files
    Q_INVOKABLE QVariantList places() const;
    Q_INVOKABLE QVariantList listFolder(const QString &path) const;
    Q_INVOKABLE void openFile(const QString &path);
    Q_INVOKABLE void showInFiles(const QString &path);
    Q_INVOKABLE void openLink(const QString &url);
    Q_INVOKABLE bool trash(const QString &path);
    Q_INVOKABLE bool exists(const QString &path) const;
    Q_INVOKABLE QString linkIn(const QString &text) const;
    Q_INVOKABLE QString sizeWords(double bytes) const;
    Q_INVOKABLE QString homeRelative(const QString &path) const;

signals:
    void changed();
    void pendingChanged();
    void pageChanged();
    void showRequested();
    /** Text or a link to send (Firefox's "Send to a Nearby Device…"): the window's text sheet when
     *  `here` (the window was opened for it), else a small window of its own. */
    void composeRequested(const QString &text, const QString &title, bool here);

public slots:
    /** Another copy started: show the window (on a page, with files to send). */
    void show(const QString &page, const QStringList &files);
    /** Text ready to send (a link and the page's title, shown but not sent). */
    void compose(const QString &text, const QString &title);
    /** This window was started for a link that comes next (zirah-nearby --compose-next): show it here. */
    void composeNextHere();

private slots:
    void refresh();

private:
    QVariantMap call(const QString &method, const QVariantList &args = {}, int timeout = 5000);
    void callAsync(const QString &method, const QVariantList &args = {});

    QVariantMap m_status, m_link;
    QString m_code, m_page = QStringLiteral("send");
    QVariantList m_pending;
    bool m_running = false, m_sample = false, m_looking = false, m_composeHere = false;
    QTimer m_refresh, m_poll;
};
