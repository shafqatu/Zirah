// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Search by meaning as Files and Control Panel ask for it: Zirah's search
// service over the session bus (org.zirah.Search, src/search), and the part
// of zirah-aid that fetches and runs the model (org.zirah.AI.Meaning1).
// Every call is asynchronous; an answer to words typed before the last ones
// is dropped. (The shell's search box has SearchClient; Zirah Pictures,
// sealed, has its own narrow door: src/search/service/picturesdoor.h.)
#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantMap>

#include <functional>

class MeaningClient : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Meaning)
    QML_SINGLETON
    // Status().meaning: on, wantsPictures, mains, away, model{}, files, read, years[], topics[]… (src/meaning/search/meaning.h)
    Q_PROPERTY(QVariantMap status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool on READ on NOTIFY statusChanged)
    Q_PROPERTY(bool pictures READ pictures NOTIFY statusChanged)
    Q_PROPERTY(bool known READ known NOTIFY statusChanged)        // the service has answered once
    Q_PROPERTY(QString error READ error NOTIFY statusChanged)     // the last change refused, in words
    // What ask() found
    Q_PROPERTY(QVariantMap answer READ answer NOTIFY answerChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY answerChanged)

  public:
    explicit MeaningClient(QObject *parent = nullptr);
    QVariantMap status() const { return m_status; }
    bool on() const { return m_status.value(QStringLiteral("on")).toBool(); }
    bool pictures() const { return on() && m_status.value(QStringLiteral("wantsPictures")).toBool(); }
    bool known() const { return m_known; }
    QString error() const { return m_error; }
    QVariantMap answer() const { return m_answer; }
    bool busy() const { return m_busy; }

    Q_INVOKABLE void refresh();
    /** Files that mean the same, after a pause in typing. options: folder, limit, marks */
    Q_INVOKABLE void ask(const QString &words, const QVariantMap &options);
    Q_INVOKABLE void forget();
    /** The desktop's search box, with this file in it */
    Q_INVOKABLE void findSimilar(const QString &path);

    // ---- Control Panel › Search › By meaning ----
    /** words, pictures, mains, away, paused (Search's settings, group "meaning") */
    Q_INVOKABLE void set(const QString &key, bool on);
    Q_INVOKABLE void turnOn(bool pictures);
    /** Off, with everything learnt gone; the model too, if asked */
    Q_INVOKABLE void turnOff(bool removeModel);
    Q_INVOKABLE void pause(int minutes);
    Q_INVOKABLE void readNow();
    Q_INVOKABLE void cancelDownload();
    Q_INVOKABLE void retryDownload();
    /** topic(id): its files, newest first; topicReady follows */
    Q_INVOKABLE void topic(const QString &id, int limit);
    /** In its usual app, checked as from anywhere else (zirah-open) */
    Q_INVOKABLE void openFile(const QString &path);
    /** Stop fetching and go back to how it was: off */
    Q_INVOKABLE void stop();

  signals:
    void statusChanged();
    void answerChanged();
    void topicReady(const QString &id, const QVariantMap &topic);

  private Q_SLOTS:
    void somethingChanged();

  private:
    void search(const QString &method, const QVariantList &args, const std::function<void(const QString &)> &then, int ms = 8000);
    void ai(const QString &method, const QVariantList &args, int ms = 10 * 60 * 1000);
    void say(const QString &error);
    QVariantMap m_status, m_answer;
    QString m_error;
    bool m_known = false, m_busy = false, m_asking = false, m_again = false;
    quint64 m_serial = 0;
    QTimer m_pause, m_soon;
    std::function<void()> m_next;
};
