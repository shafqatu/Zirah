#pragma once
// The control socket: $XDG_RUNTIME_DIR/zirah-keyring/control, a Unix
// socket only the user can open (0600 in a 0700 folder). systemd's
// zirah-keyring.socket owns it from the moment the user's service manager
// starts, so PAM's helper can connect before the daemon runs; connecting
// starts it. The daemon also accepts only peers of its own uid, and root
// (SO_PEERCRED).
//
// Root's connections are PAM's: its module connects while it is still root
// and hands the connection to the helper it runs as the user (pam/handoff.h).
// The kernel keeps the credentials of connect() for the connection's life,
// so none of the user's programs can open one like it, and only on those do
// the hand-offs do what a login does: set up a keyring, take a changed login
// password, change the keyring's password, open it with the finger broker's
// keys. They carry nothing but 'U', 'C' and 'K'. On a connection of the
// user's, 'U' only opens an existing keyring with its password (as
// `zirah-keyring --unlock` does), which anyone who knows the password could
// do with the files anyway; 'C' and 'K' are refused.
//
// Test builds (testhooks.h) also listen on control-as-root next to it, whose
// connections count as root's: tests can't be root.
//
// Not the session bus, because the login password travels here: the bus
// can be watched by every program of the user, this socket can't. Programs
// kept off the session bus (Mail, in its AppArmor profile: on Zirah's
// kernel AppArmor can't limit what an app says on the bus) keep their own
// secrets here too.
//
// Frame: "FKR1", one byte op, one byte field count, then per field a 4-byte
// big-endian length and the bytes; 16 KB at most in all. Replies: one byte
// code, 4-byte length, text. One request per connection.
//   'U' password            unlock (or set up, from root) with the login password
//   'C' old, new            the login password changed (root only)
//   'K' keys                after a finger login: the login and passwords keys (64 bytes)
//                           from the finger broker's sealed copy, through PAM (root only)
//   'S'                     status as JSON (no secrets)
//
// A program's own secrets, in the login collection, by attributes (a JSON
// object of 1 to 32 strings: names up to 256 bytes, values up to 1 KB; the
// same attributes the Secret Service shows, so libsecret's items and these
// are the same items). The caller is the program the kernel names
// (CallerResolver::resolvePeer) and the broker's rules apply as on the bus:
// the login keyring opens first if it's locked (the unlock prompt); a
// program reads the items it saved; another program's item is asked about
// ("Allow Once / Always Allow / Don't Allow", "Always" kept by executable
// path).
//   'P' attributes, label, secret   store (the label up to 1 KB, the secret up to 8 KB): replaces
//                                   the item with exactly these attributes that this program may
//                                   read, else a new one this program created
//   'G' attributes                  the secret (as the reply's text) of the first matching item
//                                   this program may read; if it may read none, the first match
//                                   is asked about
//   'D' attributes                  delete every matching item this program may read (others are
//                                   asked about one at a time); the text is how many went
// Their codes: 0 done, 3 refused as malformed (or couldn't be saved),
// 4 nothing matches, 5 not allowed (the keyring stayed locked, or the person
// said no). The connection may wait as long as a prompt shows.
#include "secure.h"

#include <QHash>
#include <QList>
#include <QMap>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>
#include <memory>
#include <vector>

#include <sys/types.h>

class QSocketNotifier;

namespace keyring
{
class Broker;
struct Caller;

QString controlSocketPath(const QString &runtimeDir = QString());
/** A test build's stand-in for root's connections, in the control socket's folder (see above). */
constexpr char kTestRootSocket[] = "control-as-root";

class ControlServer : public QObject
{
    Q_OBJECT

  public:
    using StatusFn = std::function<QByteArray()>;
    ControlServer(Broker &broker, StatusFn status, QObject *parent = nullptr);
    ~ControlServer() override;
    /** Use the socket systemd passed (LISTEN_FDS), or make our own. */
    bool listen(const QString &path = QString());

    /** Reply codes of 'P', 'G' and 'D'. */
    enum SecretResult { Done = 0, Malformed = 3, NoMatch = 4, NotAllowed = 5 };

  private:
    struct Client
    {
        int fd = -1;
        quint64 id = 0;             // this connection (fds are reused)
        QSocketNotifier *notifier = nullptr;
        QByteArray buffer;
        qint64 since = 0;
        bool waiting = false;       // its request is being answered (a prompt may show)
        bool root = false;          // opened by root: PAM's helper (see above)
    };
    /** A listening socket at `path` (0600), made here when systemd didn't pass one; -1 if it can't be. */
    int bindSocket(const QString &path);
    void onAccept(int listenFd, bool testRoot);
    void onReadable(int fd);
    void drop(int fd);
    void handle(Client &c, char op, std::vector<SecureBytes> &fields);
    // the programs' own secrets ('P', 'G', 'D'), answered when the broker is done
    bool handleSecrets(Client &c, char op, std::vector<SecureBytes> &fields);
    void secretStore(quint64 id, const Caller &caller, const QMap<QString, QString> &attributes, const QString &label,
                     std::shared_ptr<SecureBytes> secret);
    void secretGet(quint64 id, const Caller &caller, const QMap<QString, QString> &attributes);
    void secretDelete(quint64 id, const Caller &caller, const QMap<QString, QString> &attributes);
    /** Send the reply to connection `id`, if it's still there, and close it. */
    void reply(quint64 id, int code, const QByteArray &text = {});
    bool connected(quint64 id) const;
    QStringList matching(const QMap<QString, QString> &attributes) const;

    Broker &m_broker;
    StatusFn m_status;
    int m_listenFd = -1;
    bool m_ownSocket = false;
    QString m_path;
    QSocketNotifier *m_notifier = nullptr;
    int m_testRootFd = -1;          // control-as-root, in test builds
    QString m_testRootPath;
    QHash<int, Client> m_clients;
    QTimer m_sweep;                 // only while somebody is connected
    quint64 m_nextId = 1;
    uid_t m_peerUid;
};

/**
 * Client side (PAM helper, CLI): connect, retrying for up to `waitMs` while
 * the socket isn't there yet; send; wait for the reply. Returns the reply
 * code, or -1 if nothing answered.
 */
int controlRequest(const QString &path, char op, const QList<const SecureBytes *> &fields, int waitMs, int replyMs,
                   QByteArray *text = nullptr);
/** The same on a connection made already (PAM's, opened as root); closes `fd`. */
int controlRequestOn(int fd, char op, const QList<const SecureBytes *> &fields, int replyMs, QByteArray *text = nullptr);
}
