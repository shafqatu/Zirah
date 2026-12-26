#pragma once
// Sharing a board for a while, with no server and no cloud.
//
// The person who shares is the host: their Whiteboard holds the board and the
// others connect to it, on the office network or over a VPN.
//
//   Share…          the host starts sharing and gets a link,
//                   zirah-whiteboard://join?at=ADDRESSES&port=PORT&s=SESSION&k=KEY,
//                   to send however they like. The key is in the link alone.
//   Join            a guest opens the link and says their name. The host sees
//                   "Sam wants to join", from which computer, and allows or turns
//                   them away.
//   Stop sharing    (or the host closes the board or Whiteboard): the board goes
//                   from every guest's window and the link stops working.
//                   Sharing again makes a new link.
//
// The connection is TLS 1.2 with ECDHE-PSK-CHACHA20-POLY1305: the link's key
// (32 random bytes) proves both sides and the ECDHE part means a recording of
// the session can't be read later, even with the link. No certificates, no
// accounts. Every message is one frame: 4 bytes of length, then compact JSON.
//
// A guest keeps nothing: the board is in memory only, never saved, and Export,
// Print, Copy and Copy as Picture are off unless the host lets guests keep a
// copy. When sharing ends the guest is back on their own board. (A screenshot
// or a camera still works: this keeps honest people honest.)
//
// Who decides: the host. Each change is whole elements (last change wins, per
// element), the ids taken away, and the order when something was added, taken
// away or restacked (Board::stepped). A guest's change goes to the host, which
// applies it and sends it on to everyone, the guest included, in the order it
// applied them, with its own order; so every board ends the same. A change
// that arrives while someone is mid-drag waits until they let go. New elements
// don't clash: the host gives each person a block of ids of their own. Undo
// takes back only one's own steps, and leaves an element someone else has
// changed since (the stamps in Board's steps).
//
// Pointers: everyone sees where the others point, with their name, in their
// colour (by their number: the host's is 0), when on the same page. Each sends
// its own at most 20 times a second; the host sends all that moved together,
// 20 times a second.
//
// Follow me: one person leads (the host, or a guest who may change the board),
// and everyone else's view keeps to theirs: the same part of the board, fitted
// to their own window, or the frame they present, on the leader's page.
// Moving one's own view (or going to another page) stops following; Follow
// starts it again.
//
// Who a guest is (identity.h): the host decides each guest's name, seeing what
// they typed with their computer's name and address, and can correct it; the
// guest can't change it. Each computer has a key of its own and signs the
// host's challenge with it, so the host knows "the same computer as before" or
// is warned it isn't, and both see a six-digit code to read out if in doubt. A
// guest with a certificate from the organization signs with that too, and the
// host shows the name in it with a ✓. If the certificate is locked (a file's
// password, a smart card's PIN), the guest is asked while joining, before
// knocking; what they type signs once and isn't kept.
// Watermark: the host can put each guest's name and the time faintly across the
// board they see, so a photo of the screen says whose it was.
//
// An organization's settings (policy.h) can turn sharing or joining off, fix
// what guests may do, cap how many join and for how long, keep it to its own
// networks, put the account's name on a shared board, force the watermark, and
// let in only guests with its certificate.
//
// Messages (field "t"):
//   guest → host   hello {name, v, computer, key}  proof {sig, chain, certSig}  change {seq, change}  bye  ping
//                  pointer {x, y, page | gone}  lead {on}                  view {x, y, w, h, page}
//   host → guest   wait {host, nonce, cas}    welcome {peer, ids, groups, edit, keep, watermark, name, host, board}
//                  refused {why}              change {from, seq, change}   people {list}   name {name}
//                  role {edit, keep, watermark}  end {why: stopped, removed, closed, time}   ping
//                  pointers {list: [{from, x, y, page | gone}]}
//                  lead {from (-1: no one), name}                          view {from, x, y, w, h, page}
//   both ways      bot {from (host → guest), name, x, y, page, ids | gone}: an AI app is
//                  changing the board from that person's Whiteboard (aibridge.h)
// `page` is the board page (board.h): 0 when left out, as before pages.
// `key` is the guest computer's public key (DER, base64); `proof` signs the
// challenge (identity.h) with it (`sig`) and, given the authorities the host
// trusts (`cas`, their certificates), with the organization's certificate
// (`chain`, `certSig`). A guest is "knocking" only once its proof checks out.
// `seq` numbers a guest's own changes, so it knows its own when they come back;
// a connection quiet for 35 seconds is taken as lost.
#include "board.h"
#include "identity.h"
#include "policy.h"

#include <QByteArray>
#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QRectF>
#include <QSet>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <functional>

class QSslServer;
class QSslSocket;
class QTimer;

namespace Wb
{
class Share : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Whiteboard has one: WhiteboardApp.share")
    // off, hosting, joining (connecting, or waiting to be let in), guest, ended
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool waitingForHost READ waitingForHost NOTIFY stateChanged)   // joining: in, waiting to be let in
    Q_PROPERTY(QString link READ link NOTIFY stateChanged)
    Q_PROPERTY(QString hostName READ hostName NOTIFY stateChanged)     // as a guest: who shares
    Q_PROPERTY(QString why READ why NOTIFY stateChanged)               // ended, or couldn't start: why
    Q_PROPERTY(bool canEdit READ canEdit NOTIFY stateChanged)          // as a guest: may change the board
    Q_PROPERTY(bool canKeep READ canKeep NOTIFY stateChanged)          // as a guest: may export, print, copy, keep a copy
    Q_PROPERTY(bool hasCopy READ hasCopy NOTIFY stateChanged)          // ended: a copy to keep
    Q_PROPERTY(bool guestsEdit READ guestsEdit WRITE setGuestsEdit NOTIFY stateChanged)   // as the host
    Q_PROPERTY(bool guestsKeep READ guestsKeep WRITE setGuestsKeep NOTIFY stateChanged)
    // [{peer, name, waiting, host, me}]: the host's list of guests, or a guest's of everyone there
    Q_PROPERTY(QVariantList people READ people NOTIFY peopleChanged)
    Q_PROPERTY(int waiting READ waitingCount NOTIFY peopleChanged)
    Q_PROPERTY(int joined READ joinedCount NOTIFY peopleChanged)
    Q_PROPERTY(bool supported READ supported CONSTANT)
    Q_PROPERTY(bool active READ active NOTIFY stateChanged)       // hosting, joining or a guest
    // Everyone on the board, oneself included: [{peer, name, colour, host, me}]
    Q_PROPERTY(QVariantList present READ present NOTIFY peopleChanged)
    // The others' pointers on the board: {peer: {x, y, page}} (board points)
    Q_PROPERTY(QVariantMap pointers READ pointers NOTIFY pointersChanged)
    // Follow me: who leads (a peer, the host 0; -1 no one), and whether this window follows
    Q_PROPERTY(int leader READ leader NOTIFY leaderChanged)
    Q_PROPERTY(QString leaderName READ leaderName NOTIFY leaderChanged)
    Q_PROPERTY(QString leaderColour READ leaderColour NOTIFY leaderChanged)
    Q_PROPERTY(bool leading READ leading NOTIFY leaderChanged)
    Q_PROPERTY(bool mayLead READ mayLead NOTIFY leaderChanged)
    Q_PROPERTY(bool following READ following WRITE setFollowing NOTIFY leaderChanged)
    Q_PROPERTY(QRectF leaderView READ leaderView NOTIFY leaderViewChanged)   // the board the leader sees
    Q_PROPERTY(int leaderPage READ leaderPage NOTIFY leaderViewChanged)      // on this page
    // AI apps at work on others' Whiteboards: {peer: {name, x, y, page, ids}}
    Q_PROPERTY(QVariantMap bots READ bots NOTIFY botsChanged)
    // Watermark: the host shows guests their name and the time across the board (the
    // organization can force it); a guest's own: whether it's on, and their name as the host decided
    Q_PROPERTY(bool guestsWatermark READ guestsWatermark WRITE setGuestsWatermark NOTIFY stateChanged)
    Q_PROPERTY(bool watermarked READ watermarked NOTIFY stateChanged)
    Q_PROPERTY(QString myName READ myName NOTIFY stateChanged)
    Q_PROPERTY(QString myCode READ myCode NOTIFY stateChanged)        // a guest: the code the host sees too
    // A guest, joining: the organization's certificate here needs its "password" (a file)
    // or "pin" (a smart card) before it can sign; empty: it doesn't. What it's on (the
    // file's name, the card's label), whose authority the host's organization trusts,
    // and what went wrong with the last one typed (or that few tries are left)
    Q_PROPERTY(QString certificateAsks READ certificateAsks NOTIFY stateChanged)
    Q_PROPERTY(QString certificateLabel READ certificateLabel NOTIFY stateChanged)
    Q_PROPERTY(QString certificateAuthority READ certificateAuthority NOTIFY stateChanged)
    Q_PROPERTY(QString certificateProblem READ certificateProblem NOTIFY stateChanged)
    // Hosting with the organization's time limit: when sharing stops by itself (else not valid)
    Q_PROPERTY(QDateTime endsAt READ endsAt NOTIFY stateChanged)

  public:
    explicit Share(Board *board, QObject *parent = nullptr);
    ~Share() override;

    // 2: boards have pages. Someone on 1 would see every page at once, and
    // what they changed would lose its page, so the two don't share.
    // 3: guests prove which computer they're on (and their certificate), the
    // host names them, and the watermark; a guest on 2 couldn't
    // 4: what a guest signs says Zirah, not Ferrix (identity.cpp, challenge):
    // a 3 would be refused as unproven, not told to update
    static constexpr int kProtocol = 4;
    static constexpr int kIdBlock = 1 << 16;   // new ids per person while sharing

    QString state() const { return m_state; }
    bool waitingForHost() const { return m_waitingForHost; }
    QString link() const { return m_link; }
    QString hostName() const { return m_hostName; }
    QString why() const { return m_why; }
    bool canEdit() const { return m_canEdit; }
    bool canKeep() const { return m_canKeep; }
    bool hasCopy() const { return !m_copy.isEmpty(); }
    bool guestsEdit() const { return m_guestsEdit; }
    bool guestsKeep() const { return m_guestsKeep; }
    void setGuestsEdit(bool on);
    void setGuestsKeep(bool on);
    QVariantList people() const;
    int waitingCount() const;
    int joinedCount() const;
    static bool supported();
    bool hosting() const { return m_state == QLatin1String("hosting"); }
    bool isGuest() const { return m_state == QLatin1String("guest"); }
    bool active() const { return m_state != QLatin1String("off") && m_state != QLatin1String("ended"); }
    QVariantList present() const;
    QVariantMap pointers() const;
    int leader() const { return m_leader; }
    QString leaderName() const;
    QString leaderColour() const { return m_leader < 0 ? QString() : colourOf(m_leader); }
    bool leading() const { return m_leader >= 0 && m_leader == myPeer(); }
    bool mayLead() const { return hosting() || (isGuest() && m_canEdit); }
    bool following() const { return m_following; }
    void setFollowing(bool on);
    QRectF leaderView() const { return m_leaderView; }
    int leaderPage() const { return m_leaderPage; }
    QDateTime endsAt() const { return m_endsAt; }
    QVariantMap bots() const;
    bool guestsWatermark() const { return m_guestsWatermark || Policy::instance()->guestWatermark(); }
    void setGuestsWatermark(bool on);
    bool watermarked() const { return m_watermarked; }
    QString myName() const { return m_myName; }
    QString myCode() const { return m_myCode; }
    QString certificateAsks() const { return m_certAsks; }
    QString certificateLabel() const { return m_certLabel; }
    QString certificateAuthority() const { return m_certAuthority; }
    QString certificateProblem() const { return m_certProblem; }
    // An AI app is changing the board here ({name, x, y, page, ids}; empty: it stopped): the others see it
    void showBot(const QVariantMap &bot);

    // The host. `addresses` empty: this computer's own (the tests give 127.0.0.1)
    Q_INVOKABLE bool start(const QString &myName, const QStringList &addresses = {});
    Q_INVOKABLE void stop();
    Q_INVOKABLE void allow(int peer);
    Q_INVOKABLE void turnAway(int peer);
    // The host: a guest's name, as everyone sees it (they can't change it)
    Q_INVOKABLE void rename(int peer, const QString &name);
    // The host: forget the computers guests came from before
    Q_INVOKABLE void forgetGuests();
    Q_INVOKABLE void copyLink() const;
    // A guest
    Q_INVOKABLE static bool isLink(const QString &text);
    Q_INVOKABLE static QString linkOnClipboard();
    Q_INVOKABLE bool join(const QString &link, const QString &myName);
    Q_INVOKABLE void leave();
    // A guest asked for the certificate's password or PIN (certificateAsks): it signs once and
    // isn't kept anywhere. Or join without the certificate.
    Q_INVOKABLE void unlockCertificate(const QString &secret);
    Q_INVOKABLE void joinWithoutCertificate();
    // Ended: the board as it was, kept as a board of one's own (its path), and back to off
    Q_INVOKABLE QString keepCopy();
    Q_INVOKABLE void dismiss();
    // A name to start from: the computer's account's full name
    Q_INVOKABLE static QString defaultName();

    // Pointers and Follow me, while on a shared board (no-ops otherwise).
    // Where one's own pointer is (board points, on the page shown), and that it left the board
    Q_INVOKABLE void movePointer(qreal x, qreal y);
    Q_INVOKABLE void hidePointer();
    // The part of the board one sees (or presents), on the page shown: followers see it when one leads
    Q_INVOKABLE void moveView(const QRectF &area);
    Q_INVOKABLE void lead();           // everyone else follows me
    Q_INVOKABLE void stopLeading();    // the host: anyone's lead
    // A person's colour, by their number (the host's is 0)
    Q_INVOKABLE static QString colourOf(int peer);

  signals:
    void stateChanged();
    void peopleChanged();
    void knocked(int peer, const QString &name);   // the host: someone wants to join
    // A guest: the board is about to become the shared one (save your own and
    // set it aside), and sharing has ended (put your own back)
    void joining();
    void left();
    void pointersChanged();
    void leaderChanged();
    void leaderViewChanged();
    void botsChanged();
    void notice(const QString &text);   // something to tell the person (the organization's settings at work)

  private:
    struct Peer {
        QPointer<QSslSocket> socket;
        QString name;            // as the host decided (what they typed, to start with)
        bool greeted = false;    // said hello and proved its computer
        bool waiting = true;     // not let in yet
        // who it is (identity.h)
        QString typed, computer, address, code;
        QByteArray key, nonce;
        QString device;          // same: this computer came as `knownAs` before; other: not the computer `knownAs` used; new
        QString knownAs;
        bool verified = false;
        QString verifiedName, issuer, notVerified;
    };
    void prove(int peer, const QJsonObject &message);
    QJsonObject knownGuests() const;
    void rememberGuest(const Peer &peer);
    // A guest's change on its way to the host and back: the stamps it gave its
    // elements (so undo still knows them) and the ids it touched
    struct Pending {
        QHash<int, quint64> stamps;
        QSet<int> ids;
    };
    void setState(const QString &state, const QString &why = QString());
    QSslSocket *makeSocket();
    void watch(QSslSocket *socket, const std::function<void(const QJsonObject &)> &handle);
    void send(QSslSocket *socket, const QJsonObject &message);
    void tick();
    // host
    void accepted();
    void fromGuest(int peer, const QJsonObject &message);
    void welcome(int peer);
    void hostApply(int peer, const QJsonObject &message);
    void broadcast(const QJsonObject &message);
    void sendPeople();
    void dropPeer(int peer, const QJsonObject &goodbye = {});
    void stopBecause(const QString &why);
    void policyChanged();
    // guest
    void tryNextAddress();
    void fromHost(const QJsonObject &message);
    void guestApply(const QJsonObject &message);
    void endAsGuest(const QString &why);
    void sendProof(const Identity::Signed &cert);
    void askForCertificate(const Identity::Signed &cert);
    // both
    void localStep(const QJsonObject &change);
    void flushQueue();
    int myPeer() const { return hosting() ? 0 : m_myPeer; }
    void flushLive();                        // pointers and the leader's view, every 50 ms at most
    void soon();                             // … starting the 50 ms
    void setLeader(int peer, const QString &name = QString());
    void clearLive();
    static QJsonObject area(const QRectF &r);
    static QRectF areaOf(const QJsonObject &m);

    Board *m_board;
    QString m_state = QStringLiteral("off");
    QString m_link, m_hostName, m_why, m_myName;
    bool m_waitingForHost = false;
    bool m_canEdit = false, m_canKeep = false;
    bool m_guestsEdit = true, m_guestsKeep = false, m_guestsWatermark = false;
    bool m_watermarked = false;
    QString m_myCode;
    QByteArray m_session, m_key;
    QElapsedTimer m_clock;
    QTimer *m_ticker = nullptr;
    // host
    QSslServer *m_server = nullptr;
    QMap<int, Peer> m_peers;
    int m_nextPeer = 1;
    int m_idBase = 0, m_groupBase = 0;
    QList<int> m_toWelcome;       // let in while the board was mid-step
    // guest
    QPointer<QSslSocket> m_socket;
    QStringList m_addresses;
    quint16 m_port = 0;
    int m_myPeer = 0;
    int m_seq = 0;
    bool m_joined = false;
    QMap<int, Pending> m_pending;
    QVariantList m_everyone;
    QTimer *m_connectTimer = nullptr;
    QByteArray m_copy;            // ended: the board, when the host let guests keep a copy
    // the proof, while the certificate waits for its password or PIN (never kept)
    QByteArray m_proofMessage, m_proofSig;
    QList<QByteArray> m_proofCas;
    QString m_certAsks, m_certLabel, m_certAuthority, m_certProblem;
    // both: what came while the board was mid-step (host: from whom)
    QList<std::pair<int, QJsonObject>> m_queue;
    // Pointers: everyone's shown ones by peer (the host: its own too, and
    // which moved since it last sent them); one's own, waiting to go
    struct Spot {
        QPointF at;
        int page = 0;
        bool operator==(const Spot &) const = default;
    };
    static int pageIn(const QJsonObject &m);
    QHash<int, Spot> m_pointers;
    QHash<int, QJsonObject> m_bots;   // others' AI apps at work
    QSet<int> m_movedPointers;
    Spot m_myPointer;
    bool m_myPointerShown = false, m_myPointerMoved = false;
    // Follow me
    int m_leader = -1;
    QString m_leaderName;
    bool m_following = false;
    QRectF m_leaderView, m_myView;
    int m_leaderPage = 0, m_myPage = 0;
    bool m_viewMoved = false;
    QTimer *m_liveTimer = nullptr;
    // The organization's time limit
    QTimer *m_endTimer = nullptr, *m_warnTimer = nullptr;
    QDateTime m_endsAt;
};
}
