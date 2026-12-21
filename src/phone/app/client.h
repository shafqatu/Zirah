#pragma once
// The Phone window's side of Zirah Phone's service (QML: Zirah.Phone's
// singleton Phone). Everything comes from the service; nothing is kept here.
// ZIRAH_PHONE_SAMPLE=FILE shows made-up data instead (headless renders for
// the design checks: tests/render.sh).
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class PhoneClient : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Phone)
    QML_SINGLETON
    Q_PROPERTY(bool running READ running NOTIFY statusChanged)
    Q_PROPERTY(QVariantMap status READ status NOTIFY statusChanged)
    Q_PROPERTY(QVariantList phones READ phones NOTIFY statusChanged)
    // The phone shown (its id), and its state from status
    Q_PROPERTY(QString current READ current WRITE setCurrent NOTIFY currentChanged)
    Q_PROPERTY(QVariantMap phone READ phone NOTIFY currentChanged)
    Q_PROPERTY(QVariantList threads READ threads NOTIFY threadsChanged)
    Q_PROPERTY(QString threadId READ threadId NOTIFY threadChanged)
    Q_PROPERTY(QVariantMap thread READ thread NOTIFY threadChanged)
    Q_PROPERTY(QVariantList notes READ notes NOTIFY notesChanged)
    Q_PROPERTY(QVariantList calls READ calls NOTIFY notesChanged)
    // messages | notifications | calls | phone | works | answer | link
    Q_PROPERTY(QString page READ page WRITE setPage NOTIFY pageChanged)
    // While linking: android-app | android-key | android-allow | iphone-pair | iphone-switches | iphone-done
    Q_PROPERTY(QString step READ step WRITE setStep NOTIFY pageChanged)
    Q_PROPERTY(QString sheet READ sheet WRITE setSheet NOTIFY pageChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    // Pictures fetched: key → data URL
    Q_PROPERTY(QVariantMap pictures READ pictures NOTIFY picturesChanged)
    Q_PROPERTY(bool sample READ sample CONSTANT)

  public:
    explicit PhoneClient(QObject *parent = nullptr);

    bool running() const { return m_running; }
    QVariantMap status() const { return m_status; }
    QVariantList phones() const { return m_status.value(QStringLiteral("phones")).toList(); }
    QString current() const { return m_current; }
    void setCurrent(const QString &id);
    QVariantMap phone() const;
    QVariantList threads() const { return m_threads; }
    QString threadId() const { return m_threadId; }
    QVariantMap thread() const { return m_thread; }
    QVariantList notes() const { return m_notes; }
    QVariantList calls() const { return m_calls; }
    QString page() const { return m_page; }
    void setPage(const QString &p);
    QString step() const { return m_step; }
    void setStep(const QString &s);
    QString sheet() const { return m_sheet; }
    void setSheet(const QString &s);
    QString error() const { return m_error; }
    QVariantMap pictures() const { return m_pictures; }
    bool sample() const { return m_sample; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void openThread(const QString &id);
    Q_INVOKABLE void older();
    Q_INVOKABLE void send(const QString &text, const QStringList &to = {});
    Q_INVOKABLE void reply(const QString &note, const QString &text);
    Q_INVOKABLE void act(const QString &note, const QString &action);
    Q_INVOKABLE void dismiss(const QString &note);
    Q_INVOKABLE void ring(bool on);
    Q_INVOKABLE void mute();
    Q_INVOKABLE void media(const QString &action);
    Q_INVOKABLE void look(bool on);
    Q_INVOKABLE void addAddress(const QString &address);
    Q_INVOKABLE void pair(const QString &id);
    Q_INVOKABLE void answerPair(const QString &id, bool yes);
    Q_INVOKABLE void visible();
    Q_INVOKABLE void addIphone(const QString &address);
    Q_INVOKABLE void unlink(const QString &id);
    Q_INVOKABLE void setShare(const QString &key, bool on);
    Q_INVOKABLE void setApp(const QString &app, bool on);
    Q_INVOKABLE void picture(const QString &key);
    /** The phone's names matching what's typed: [{name, number}] (later, through namesFound) */
    Q_INVOKABLE void findNames(const QString &query);
    Q_INVOKABLE void clearError() { m_error.clear(); emit errorChanged(); }

  signals:
    void statusChanged();
    void currentChanged();
    void threadsChanged();
    void threadChanged();
    void notesChanged();
    void pageChanged();
    void errorChanged();
    void picturesChanged();
    void namesFound(const QVariantList &names);
    void showRequested();
    void sent();

  private:
    void call(const QString &method, const QJsonArray &args, std::function<void(const QJsonValue &)> then = {});
    void fail(const QString &why);
    void loadSample(const QString &path);
    void refreshPage();

    bool m_running = false, m_sample = false;
    QVariantMap m_status, m_thread, m_pictures;
    QVariantList m_threads, m_notes, m_calls;
    QString m_current, m_threadId, m_page = QStringLiteral("messages"), m_step, m_sheet, m_error;
    QJsonObject m_sampleData;
    QHash<QString, int> m_pictureTries;
    QTimer m_refresh;
};
