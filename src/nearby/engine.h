#pragma once
// Nearby Share's engine (the background service, zirah-nearby --service):
// LocalSend's protocol over this computer's Wi-Fi or wired network.
//
// Receiving. Who may send is the person's choice: no one, devices you know
// (by their key), or everyone on this network for 10 minutes with a code.
// The door (port 53317) is open only on networks the person trusts (the
// security service's list, src/securityd), or on another one for 10 minutes
// when they choose so ("Use here", or "Everyone here"), and then always with
// the code. Before anything is
// saved, the desktop's own card asks (the shell, src/shell/nearby.cpp);
// "Accept without asking" is per device, for devices you know. Files go to
// Downloads › Nearby, marked with where they came from.
//
// Finding each other. Devices announce themselves by multicast and answer by
// HTTPS (/register). This computer announces itself only while someone may
// send to everyone, or while its Send page is open; with "devices you know"
// it answers only devices whose key it knows, so strangers never see it.
//
// Sending. To a device found here, or added by its address. Its key is
// checked against the one it announced (a device can't take another's
// place), and ours is shown to it as LocalSend 1.18+ requires.
#include "httpserver.h"
#include "identity.h"
#include "linkdoor.h"
#include "protocol.h"
#include "store.h"

#include <QElapsedTimer>
#include <QHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QPointer>
#include <QTimer>

class QFile;
class QNetworkReply;
class QUdpSocket;

class Engine : public QObject
{
    Q_OBJECT
public:
    explicit Engine(QObject *parent = nullptr);
    ~Engine() override;

    /** Loads the key and settings and starts following the network. "" or why not. */
    QString start();
    Store *store() { return &m_store; }

    // ---- what the window, the shell and Control Panel show
    QJsonObject status() const;      // {mode, everyoneUntil, listening, network{id,name,trusted}, hereUntil, name, saveDir, key, why}
    QJsonArray peers() const;        // devices nearby now
    QJsonArray jobs() const;         // sends, now and earlier this session
    QJsonArray incoming() const;     // what is coming in now
    QJsonArray asks() const;         // cards waiting for an answer (the shell redraws them after a restart)
    QString code() const { return m_code; }   // the code senders must type (only for Zirah's own parts)

    // ---- choices
    void setMode(const QString &mode);        // off | known | everyone (10 minutes, also on a network you don't trust)
    void useHere(int seconds);                // a network you don't trust: open for a while, with the code
    void setLooking(bool on);                 // the Send page is open
    void lookHarder();                        // ask every address on this network
    QString addAddress(const QString &host);  // a device by its address: "" or why not

    // ---- sending
    QString send(const QString &peerId, const QStringList &paths, const QString &text);
    void cancel(const QString &jobId);
    void giveCode(const QString &jobId, const QString &code);

    // ---- receiving: the card's answer (from the shell only)
    void answer(const QString &askId, bool accept, bool always, bool keep);
    void stopReceiving(const QString &sessionId);
    /** Keep a device that sent with the code (Received page, "Keep…"). */
    void keep(const QString &fingerprint);

    // ---- share by link (a phone without LocalSend): only on a network you trust
    QString shareLink(const QStringList &paths);
    void stopLink() { m_link.close(); }
    QJsonObject link() const { return m_link.state(); }   // holds the key: Zirah's own parts only

signals:
    void changed();
    void asking(const QJsonObject &ask);      // the shell's card
    void askDone(const QString &id);
    void message(const QJsonObject &msg);     // a text or link arrived
    void received(const QJsonObject &entry);  // files saved (history entry)

private slots:
    void followNetwork();                     // (a slot: the security service's Changed)

private:
    struct Peer {
        localsend::DeviceInfo info;
        QHostAddress address;
        qint64 lastSeen = 0;
        bool proven = false;      // its key was shown to us (TLS) and matches what it announced
        bool byAddress = false;   // added by hand or found by looking harder
    };
    struct InFile {
        localsend::FileOffer offer;
        QString token, relPath, partPath, finalPath;
        qint64 got = 0;
        bool done = false, program = false;
        QPointer<HttpRequest> upload;   // the request bringing it in now
        QPointer<QFile> sink;           // and the file it goes into
    };
    struct InSession {
        QString id, askId, historyId;
        localsend::DeviceInfo from;
        QString fingerprint;      // proven by its certificate, else ""
        bool known = false;
        bool typedCode = false;   // it had to give this computer's code
        QHostAddress address;
        QList<InFile> files;
        qint64 total = 0, got = 0, started = 0;
        QString state;            // asking | receiving | done | stopped | failed
        QPointer<HttpRequest> pending;
        QTimer *timeout = nullptr;
        int uploading = 0;
    };
    struct Job {
        QString id, peerId, alias, model, type, state, error, sessionId, pin, text;
        QHostAddress address;
        quint16 port = localsend::kPort;
        QString expectFingerprint;   // pinned: the key it announced ("" when added by address)
        QList<localsend::FileOffer> offers;
        QHash<QString, QString> paths, tokens;   // file id → path, token
        QStringList order;
        int next = 0;
        qint64 total = 0, sent = 0, doneBytes = 0, started = 0;
        QPointer<QNetworkReply> reply;
    };

    // network and the door
    void applyNetwork(const QString &id, const QString &name, bool trusted, const QHostAddress &address);
    void openDoor();
    void closeDoor();
    bool visible() const;
    bool needsCode() const;
    void newCode();
    void openHere(int seconds);               // this network, not trusted: the firewall too
    void tick();
    void tickWhenNeeded();

    // finding each other
    void announce();
    void onDatagrams();
    void notePeer(const localsend::DeviceInfo &info, const QHostAddress &from, bool proven, bool byAddress);
    void registerWith(const QHostAddress &address, quint16 port, const QString &expectFingerprint, bool byAddress);
    localsend::DeviceInfo me() const;
    QString peerIdOf(const QString &fingerprint, const QHostAddress &address) const;

    // receiving
    void onRequest(HttpRequest *req);
    void onRegister(HttpRequest *req);
    void onPrepare(HttpRequest *req);
    void onUpload(HttpRequest *req);
    void onCancel(HttpRequest *req);
    void finishSession(InSession *s, const QString &state);
    InSession *sessionById(const QString &id);
    QJsonObject askJson(const InSession &s) const;
    QJsonObject deviceJson(const localsend::DeviceInfo &d, const QString &fingerprint, bool proven) const;
    bool tooManyCodes(const QHostAddress &peer) const;
    void wrongCode(const QHostAddress &peer);

    // sending
    void prepare(Job *job);
    void uploadNext(Job *job);
    void endJob(Job *job, const QString &state, const QString &error = {});
    Job *jobById(const QString &id);
    QNetworkReply *post(Job *job, const QString &path, const QUrlQuery &query, QIODevice *body, const QByteArray &type, qint64 size);
    QJsonObject jobJson(const Job &j) const;

    Identity m_id;
    Store m_store;
    HttpServer m_server;
    LinkDoor m_link;
    QUdpSocket *m_udp = nullptr;
    QNetworkAccessManager m_net;
    QSet<QString> m_registering;   // address|port of /register requests under way
    QTimer m_netPoll, m_ticker, m_announceTimer;

    QString m_netId, m_netName, m_why;
    int m_netFailures = 0;                    // security service answers missed in a row
    // An address typed in "By address…": what came of it, for the sheet
    struct AddressCheck {
        QHostAddress address;
        quint16 port = 0;
        QString host, state, why, alias;      // state: trying | found | failed
    } m_addressCheck;
    void addressDone(const QHostAddress &address, quint16 port, const QString &state, const QString &why, const QString &alias = {});
    bool m_trusted = false, m_listening = false, m_looking = false;
    QHostAddress m_address;
    QHash<QString, qint64> m_hereUntil;       // network id → until
    QString m_everyoneHere;                   // the one "Everyone here" opened: shut again with it
    QString m_code;
    QHash<QString, Peer> m_peers;
    QList<InSession *> m_sessions;
    QList<Job *> m_jobs;
    QHash<QString, QList<qint64>> m_codeMisses;   // address → times of wrong codes
};
