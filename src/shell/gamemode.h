#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Game mode (the Gaming board of 28 Dec 2026, G6–G9), from the word of
// zirah-games (src/games/service.h), which the shell checks is that program
// before believing it. While a game plays:
//   - notifications wait (Do Not Disturb's reason "game"), urgent ones show;
//   - full speed plugged in, Balanced on battery, and updates, Store updates
//     and backups wait (zirah-power-helper game on [wait]);
//   - the screen stays on while a controller is used, and locks once neither
//     a controller nor the keyboard, mouse or touchpad was touched for the
//     minutes Control Panel › Games says (30; never "never");
//   - a game that can't play online on Linux says so as it starts (G9).
// The top bar's game light (GameLight.qml) shows the controllers' batteries.
#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QDBusMessage;
class QQmlEngine;
class QJSEngine;

class GameMode : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(GameMode)
    QML_SINGLETON
    Q_PROPERTY(bool playing READ playing NOTIFY changed)
    Q_PROPERTY(QString game READ game NOTIFY changed)            // its name; "" when not known
    Q_PROPERTY(QVariantList pads READ pads NOTIFY changed)       // the person's controllers (no made-up ones)
    Q_PROPERTY(bool lowPad READ lowPad NOTIFY changed)           // one is at 15% or less, not charging

  public:
    explicit GameMode(QObject *parent);
    static GameMode *instance();
    static GameMode *create(QQmlEngine *, QJSEngine *);

    bool playing() const { return m_playing; }
    QString game() const { return m_game; }
    QVariantList pads() const { return m_pads; }
    bool lowPad() const;

    // Control Panel › Games (a tab: "controllers", "mode", "play")
    Q_INVOKABLE void openGames(const QString &tab = QString());

  signals:
    void changed();

  private slots:
    void onChanged(const QString &state, const QDBusMessage &message);

  private:
    void start();
    bool verify();
    void ask();
    void apply(const QJsonObject &state);
    void setPlaying(bool on, const QJsonObject &state);
    void hold(bool on);
    void tick();
    void warnCantPlay(const QJsonObject &game);
    void guard();

    QString m_owner;          // the checked service's unique name
    bool m_playing = false;
    QString m_game, m_gameKey;
    QVariantList m_pads;
    QJsonObject m_settings;
    qint64 m_padIdleMs = -1;
    qint64 m_padIdleAt = 0;   // when it was said
    QString m_inhibit;        // the portal's request, while held
    bool m_powerOn = false;
    QTimer m_tick;
    uint m_warnNote = 0;
    QString m_warned;         // the game it was said for, once a game
    bool m_guard = false, m_guardSent = false;
};
