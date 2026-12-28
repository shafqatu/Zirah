#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Control Panel › Games (the Gaming board, G4): the game controllers and their
// batteries, the button test, game mode's settings and the week, and "Will it
// play?". Everything is the person's game service's (zirah-games,
// org.zirah.Games, src/games/service.h); nothing is kept here. Every call is
// asynchronous, so the page never waits on it. ZIRAH_GAMES_SAMPLE=FILE shows
// made-up data ({state, week, results, query}: the page's pictures).
#include <QObject>
#include <functional>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QDBusPendingCall;

class GamesInfo : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Games)
    QML_SINGLETON
    // The service's State(): {playing, game{…}, pads[…], padIdleMs, settings{…}, nvidiaHere, chip, listDate, listSize, asked}
    Q_PROPERTY(QVariantMap state READ state NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    // Week(): {days[{day, minutes}], games[{name, minutes}], minutes}
    Q_PROPERTY(QVariantMap week READ week NOTIFY weekChanged)
    // Search(): what "Will it play?" found for the last words
    Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged)
    Q_PROPERTY(QString query READ query NOTIFY resultsChanged)
    Q_PROPERTY(bool sample READ sample CONSTANT)

  public:
    explicit GamesInfo(QObject *parent = nullptr);
    QVariantMap state() const { return m_state; }
    bool running() const { return m_running; }
    QVariantMap week() const { return m_week; }
    QVariantList results() const { return m_results; }
    QString query() const { return m_query; }
    bool sample() const { return m_sample; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void loadWeek();
    Q_INVOKABLE void search(const QString &words);
    Q_INVOKABLE void set(const QString &key, const QVariant &value);
    Q_INVOKABLE void rumble(const QString &pad);
    // The button test: PadEvent signals come while it holds on (the page lets go when it closes)
    Q_INVOKABLE void watch(bool on);

  signals:
    void changed();
    void weekChanged();
    void resultsChanged();
    void padEvent(const QString &pad, const QString &kind, int code, int value);
    void buzzed(const QString &pad, bool ok);

  private slots:
    void onChanged(const QString &json);
    void onPadEvent(const QString &pad, const QString &kind, int code, int value);

  private:
    void call(const QString &method, const QVariantList &args, std::function<void(const QDBusPendingCall &)> done);

    bool m_sample = false;
    bool m_running = false;
    bool m_watching = false;
    QVariantMap m_state, m_week;
    QVariantList m_results;
    QVariantList m_sampleResults;
    QString m_query;
    int m_searchTicket = 0;
    QTimer m_refresh, m_searchSoon;
    QString m_pendingQuery;
};
