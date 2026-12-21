#pragma once
// The camera's questions and its Stop (docs/design.md "Zirah Camera"):
//
//   - Door 2: WirePlumber's Zirah hook (wireplumber/scripts/zirah/camera-gate.lua)
//     keeps a program's camera stream unlinked and asks here through the
//     "zirah-camera" PipeWire metadata (ask.<node>); the card's answer goes
//     back (answer.<node>), "Always allow" is kept in
//     ~/.config/zirah/camera-access.json and published as rule.<program>.
//     The Security Center's level is published too: at Strict every camera
//     use asks, Zirah's own included.
//   - Wi-Fi codes from Zirah Camera (`zirah-open wifi CODE` → the shell's
//     D-Bus JoinWifiCode): the card "Join “Cafe Example”?", treated as a
//     public network unless the person picks Home or work; the password goes
//     straight to iwd's question (WifiAgent) and is never shown.
//   - Stop: the camera's PipeWire links are taken away (the app sees its
//     picture end); a program that opened the camera itself can only be quit.
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

class CameraGuard : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(CameraGuard)
    QML_SINGLETON
    // [{kind: camera|wifi, id, …}] newest first
    Q_PROPERTY(QVariantList cards READ cards NOTIFY cardsChanged)
    // {program: "allow"|"deny"}: the kept answers
    Q_PROPERTY(QVariantMap rules READ rules NOTIFY rulesChanged)

  public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit CameraGuard(QObject *parent);
    static CameraGuard *instance();
    static CameraGuard *create(QQmlEngine *, QJSEngine *);
    QVariantList cards() const { return m_cards; }
    QVariantMap rules() const { return m_rules; }

    // From the card: this time (allow), and whether to keep it (always)
    Q_INVOKABLE void answer(const QString &id, bool allow, bool always);
    // Wi-Fi: join (and how to treat the network), or not now
    Q_INVOKABLE void answerWifi(const QString &id, bool join, bool homeOrWork);
    // The top bar's panel: take the camera away from the PipeWire streams using it
    Q_INVOKABLE void stopCamera();
    // …and quit a program holding /dev/video* itself (by its process name)
    Q_INVOKABLE void quitProgram(const QString &name);
    // Control Panel › Privacy › Camera forgot or changed an answer
    Q_INVOKABLE void reloadRules();
    // The panel: programs holding /dev/video* themselves (process names), today's uses
    // from the shell's usage log [{what, whatLabel, app, from, to (0..1 of 06:00–now), span}],
    // and Mute for every microphone
    Q_INVOKABLE QStringList directUsers() const;
    Q_INVOKABLE QVariantList todayUses() const;
    Q_INVOKABLE void muteMicrophones();

    // D-Bus (main.cpp's ShellBus): a Wi-Fi code from Zirah Camera
    QString askWifi(const QString &code);
    // The Security Center's level changed
    void setLevel(const QString &level);

  signals:
    void cardsChanged();
    void rulesChanged();

  private:
    void watch();
    void onLine(const QByteArray &line);
    void publish(const QString &key, const QString &value);
    void sendAnswer(const QString &node, bool allow);
    void removeCard(const QString &id);
    void saveRules();

    QProcess *m_monitor = nullptr;
    QString m_metaId;            // the metadata object the watcher follows
    QTimer *m_check = nullptr;   // WirePlumber restarted: a new metadata object, watch that one
    QByteArray m_buffer;
    QVariantList m_cards;
    QVariantMap m_rules;
    QString m_level = QStringLiteral("standard");
    QHash<QString, QString> m_wifiPass;   // card id → password (never in the card)
    int m_next = 1;
};
