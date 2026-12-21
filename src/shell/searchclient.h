#pragma once
// The launcher's side of Search: asks Zirah's search service
// (zirah-search, org.zirah.Search on the session bus) while you type, and
// opens what you pick. Every call is asynchronous, and an answer to words
// typed before the last ones is dropped. The service is started by D-Bus
// activation the first time it's asked (a few seconds after logging in).
// It also tells the service when a full-screen app or a call starts and ends,
// so the index waits then (Control Panel › Search › Speed & battery).
#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantMap>

#include <functional>

class SearchClient : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Search)
    QML_SINGLETON
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)
    Q_PROPERTY(QVariantMap results READ results NOTIFY resultsChanged)
    Q_PROPERTY(QVariantMap recent READ recent NOTIFY recentChanged)
    Q_PROPERTY(QVariantMap preview READ preview NOTIFY previewChanged)
    Q_PROPERTY(QVariantMap status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY resultsChanged)
    // Search by meaning (src/meaning; off until it's turned on in Control Panel › Search)
    Q_PROPERTY(bool byMeaning READ byMeaning NOTIFY statusChanged)
    Q_PROPERTY(QVariantMap meaning READ meaning NOTIFY meaningChanged)
    Q_PROPERTY(bool meaningBusy READ meaningBusy NOTIFY meaningChanged)
    Q_PROPERTY(QVariantMap why READ why NOTIFY whyChanged)

  public:
    explicit SearchClient(QObject *parent = nullptr);

    bool available() const { return m_available; }
    QVariantMap results() const { return m_results; }
    QVariantMap recent() const { return m_recent; }
    QVariantMap preview() const { return m_preview; }
    QVariantMap status() const { return m_status; }
    bool busy() const { return m_waiting > 0; }

    bool byMeaning() const { return m_status.value(QStringLiteral("meaning")).toMap().value(QStringLiteral("on")).toBool(); }
    QVariantMap meaning() const { return m_meaning; }
    bool meaningBusy() const { return m_meaningBusy; }
    QVariantMap why() const { return m_why; }

    /** Files and photos that mean the same; answers a moment after query()'s. options: query()'s and anyTime */
    Q_INVOKABLE void askMeaning(const QString &text, const QVariantMap &options = {});
    /** Files or photos like this one, and then like these words */
    Q_INVOKABLE void askSimilar(const QString &path, const QString &words);
    Q_INVOKABLE void forgetMeaning();
    /** Why a file was found by meaning: the closest passage, the words it hasn't got */
    Q_INVOKABLE void loadWhy(const QString &path, const QString &text, const QVariantMap &options = {});
    /** The box opened: the model is read in while the person types */
    Q_INVOKABLE void warm();
    /** The professor: file names that mean the same; found(ticket, {state, files, photos}) */
    Q_INVOKABLE QString find(const QString &words);
    /** The professor, once the person has said so: a file's words about a question; read(ticket, {name, text, page}) */
    Q_INVOKABLE QString read(const QString &path, const QString &question, int letters);

    /** Ask for files, inside files, a sum… (options: {kinds:[…], when, where, limit}) */
    Q_INVOKABLE void query(const QString &text, const QVariantMap &options = {});
    Q_INVOKABLE void clear();
    Q_INVOKABLE void loadRecent();
    Q_INVOKABLE void loadPreview(const QString &path, const QString &text);
    Q_INVOKABLE void loadStatus();
    /** Open a file found (a PDF at the words found); Ctrl+Enter shows it in Files instead */
    Q_INVOKABLE void openFile(const QString &path, const QString &text);
    /** A PDF in Zirah Reader at a page (found by meaning: there are no words to look for); anything else as openFile */
    Q_INVOKABLE void openAt(const QString &path, int page);
    Q_INVOKABLE void showInFiles(const QString &path);
    Q_INVOKABLE void searchMail(const QString &text);
    Q_INVOKABLE void searchWeb(const QString &text);
    Q_INVOKABLE void openCalculator(const QString &expression);
    Q_INVOKABLE void copy(const QString &text);
    Q_INVOKABLE void openSettings(const QString &page);
    Q_INVOKABLE void noteUsed(const QString &kind, const QString &key, const QString &title, const QString &detail = {});
    Q_INVOKABLE void clearRecent();

  signals:
    void availableChanged();
    void resultsChanged();
    void recentChanged();
    void previewChanged();
    void statusChanged();
    void meaningChanged();
    void whyChanged();
    void found(const QString &ticket, const QVariantMap &answer);
    void fileRead(const QString &ticket, const QVariantMap &answer);

  private:
    void call(const QString &method, const QVariantList &args, const std::function<void(const QJsonObject &)> &then, int ms = 4000);
    void setAvailable(bool on);
    // A full-screen app or a call (camera, microphone): search waits (Hold), if the person wants that
    void updateHold();
    bool m_hold = false;
    QTimer m_holdRenew;
    bool m_available = false;
    QVariantMap m_results, m_recent, m_preview, m_status;
    quint64 m_querySerial = 0, m_previewSerial = 0;
    int m_waiting = 0;
    QTimer m_debounce;
    QString m_pendingText;
    QVariantMap m_pendingOptions;
    QVariantMap m_meaning, m_why;
    bool m_meaningBusy = false;
    quint64 m_meaningSerial = 0, m_whySerial = 0;
    QTimer m_meaningDebounce;
    std::function<void()> m_meaningAsk;
    int m_tickets = 0;
};
