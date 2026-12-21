#pragma once
// What's playing (every app that says so over MPRIS, as in the top bar's Now
// playing): pausing it when a bud comes out, going on when it's back, and
// what a press on the earbuds does.
#include <QDBusMessage>
#include <QHash>
#include <QObject>
#include <QStringList>

namespace earbuds
{
class Players : public QObject
{
    Q_OBJECT
  public:
    explicit Players(QObject *parent = nullptr);
    bool playing() const;
    /** What plays or played last: its title, or its app's name; "" nothing */
    QString title() const;
    QString app() const;
    /** Pause all that plays, and remember which */
    void pause();
    /** Those pause() paused go on (if they're still paused) */
    void resume();
    /** A press on the earbuds: Play, Pause, PlayPause, Stop, Next, Previous */
    void press(const QString &what);

  signals:
    void playingChanged(bool playing);

  private slots:
    void owner(const QString &name, const QString &was, const QString &now);
    void props(const QDBusMessage &m);

  private:
    struct Player { QString owner, status, title, app; bool canPause = true; qint64 at = 0; };
    void fetch(const QString &service);
    void take(const QString &service, const QVariantMap &p);
    void send(const QString &service, const QString &method);
    QString latest() const;
    void check();
    QHash<QString, Player> m_players;
    QStringList m_paused;
    bool m_was = false;
    qint64 m_count = 0;
};
}
