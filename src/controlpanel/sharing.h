#pragma once
// Control Panel › Sharing & Casting (the canvas board "Remote access"):
// remote login (SSH) and remote desktop (Zirah Remote, for the Zirah Remote
// app on a Mac, a Windows PC or another Linux), both off until turned on here.
// The security service (src/securityd/remote.cpp) keeps the switches, the end
// times and the firewall; turning one on asks for the administrator's
// password (the shell's prompt). The keys that may log in are this person's
// own (~/.ssh/authorized_keys), kept here.
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>
#include <QVariantMap>

class SharingStatus : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Sharing)
    QML_SINGLETON
    // The service's Remote(): {network, address, login{on, until, where, here, owner, who, keys, fingerprint, sessions[]}, desktop{…}}
    Q_PROPERTY(QVariantMap remote READ remote NOTIFY changed)
    Q_PROPERTY(bool service READ service NOTIFY changed)
    Q_PROPERTY(bool strict READ strict NOTIFY changed)
    Q_PROPERTY(QString userName READ userName CONSTANT)
    Q_PROPERTY(bool admin READ admin CONSTANT)
    // [{type, comment, short, line}] from ~/.ssh/authorized_keys
    Q_PROPERTY(QVariantList keys READ keys NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    // The network this computer is on, as the service knows it: {id, name, trusted}
    // (Network › details, "Trust this network")
    Q_PROPERTY(QVariantMap network READ network NOTIFY changed)
    // Nearby Share's choice of who may send (its own settings file): off | known | everyone
    Q_PROPERTY(QString nearbyMode READ nearbyMode NOTIFY changed)
    // This computer's name on the network (the app finds it by this)
    Q_PROPERTY(QString computerName READ computerName CONSTANT)
    // Zirah Remote's second step being set up: {link (for the QR code), key
    // (to type)} while its card is open, else empty; why its numbers weren't taken
    Q_PROPERTY(QVariantMap secondSetup READ secondSetup NOTIFY changed)
    Q_PROPERTY(QString secondError READ secondError NOTIFY changed)
    // Where a relay's name typed in its card points now (lookRelayUp):
    // {typed (the address as typed), host, where: "office" | "internet" | ""
    // (nothing either), done}
    Q_PROPERTY(QVariantMap relayLookup READ relayLookup NOTIFY changed)

public:
    explicit SharingStatus(QObject *parent = nullptr);
    QVariantMap remote() const { return m_remote; }
    bool service() const { return !m_remote.isEmpty(); }
    bool strict() const { return m_strict; }
    QString userName() const;
    bool admin() const;
    QVariantList keys() const { return m_keys; }
    QString error() const { return m_error; }
    bool busy() const { return m_busy; }
    QVariantMap network() const { return m_network; }
    QString nearbyMode() const { return m_nearbyMode; }
    QString computerName() const;
    // Nearby Share's window, on its "Who can send" page
    Q_INVOKABLE void openNearby();
    // Cast: the shell's Cast panel (what to show, which TV)
    Q_INVOKABLE void openCast();

    Q_INVOKABLE void refresh();
    // which: login | desktop; choices as the service takes them
    Q_INVOKABLE void turnOn(const QString &which, const QVariantMap &choices);
    Q_INVOKABLE void turnOff(const QString &which);
    Q_INVOKABLE void keepOn(const QString &which);
    // Remote desktop stopped, its line having stopped too often: the shell
    // starts it again (no password: nothing else changes; remotedesktop.h)
    Q_INVOKABLE void tryDesktopAgain();
    Q_INVOKABLE void disconnect(const QString &session);
    // Zirah Remote: pairing an app (the administrator password; the six
    // numbers show on the screen's own card, never here), stopping it,
    // forgetting an app, what it may do (use: the administrator password)
    Q_INVOKABLE void pair(const QString &may);
    Q_INVOKABLE void stopPairing();
    Q_INVOKABLE void forgetApp(const QString &key);
    Q_INVOKABLE void setAppMay(const QString &key, const QString &may);
    // How long a session whose line dropped is kept for its app (seconds)
    Q_INVOKABLE void setComeBack(int seconds);
    // Zirah Remote's sessions end this long after signing in (0: never)
    Q_INVOKABLE void setEndAfter(int seconds);
    // The second step at sign-in (six numbers from an authenticator app):
    // set up (the administrator's password, then a new secret for the phone),
    // its first six numbers save it; asked of: off | old | all; removed
    Q_INVOKABLE void beginSecondStep();
    Q_INVOKABLE void confirmSecondStep(const QString &code);
    Q_INVOKABLE void cancelSecondStep();
    Q_INVOKABLE void setSecondStep(const QString &require);
    Q_INVOKABLE void removeSecondStep();
    QVariantMap secondSetup() const { return m_secondSetup; }
    QString secondError() const { return m_secondError; }
    // Through a relay a company runs itself (CONTRACT.md "Through a relay"):
    // its address as typed (a name or numbers, :port if not 443) and its key
    // (64 digits and letters a to f, as zirah-relay key prints it); setting
    // one asks for the administrator's password, removing it doesn't.
    // The checks as they're typed: "" when it's fine (or nothing yet), else why not
    Q_INVOKABLE QString relayAddressWhy(const QString &address) const;
    Q_INVOKABLE QString relayKeyWhy(const QString &key) const;
    // The key as typed, without spaces, in small letters
    Q_INVOKABLE QString plainKey(const QString &key) const;
    // WHERE: a name's, "office" or "internet" (numbers work either way)
    Q_INVOKABLE void setRelay(const QString &address, const QString &key, const QString &where);
    // Whether the address typed is a name (it needs a where), not numbers
    Q_INVOKABLE bool relayIsName(const QString &address) const;
    // Looks the typed name up as the security service does (DNS alone),
    // for the card's first pick; relayLookup says where it points
    Q_INVOKABLE void lookRelayUp(const QString &address);
    QVariantMap relayLookup() const { return m_relayLookup; }
    Q_INVOKABLE void removeRelay();
    // A key of 64 in eight groups of eight, for reading out
    Q_INVOKABLE QString grouped(const QString &key) const;
    // Zirah Remote's rules for work (CONTRACT.md "Rules"; the security
    // service's desktop.rules): one rule to a value. Less asks anyone's
    // password, more an administrator's; a rule the company's file sets
    // can't be changed here
    Q_INVOKABLE void setRule(const QString &name, const QVariant &value);
    // "Send the log to" as typed: "" when it's fine (or nothing yet), else why not
    Q_INVOKABLE QString logToWhy(const QString &address) const;
    // The company's key (64 digits and letters a to f, as zirah-remote-rules
    // new-key prints it): "" when it's fine, else why not; set (the
    // administrator's password); removed (the same)
    Q_INVOKABLE QString companyKeyWhy(const QString &key) const;
    Q_INVOKABLE void setCompanyKey(const QString &key);
    Q_INVOKABLE void removeCompanyKey();
    // Trust the network this computer is on now, or stop trusting it
    Q_INVOKABLE void setTrusted(bool on);
    // A public key pasted in: "" or why it can't be used
    Q_INVOKABLE QString addKey(const QString &text);
    Q_INVOKABLE void removeKey(const QString &line);
    Q_INVOKABLE void copy(const QString &text);
    Q_INVOKABLE QString clock(qint64 secs) const;
    // A day and its time, in the person's language (the company's rules taken then)
    Q_INVOKABLE QString when(qint64 secs) const;
    Q_INVOKABLE QString left(qint64 secs) const;

signals:
    void changed();

private slots:
    void serviceChanged();

private:
    void call(const QString &method, const QVariantList &args, bool interactive);
    void readKeys();
    QString keysFile() const;
    void forgetSetup();
    static QString secondWords(const QString &said);
    static QString relayWords(const QString &said);
    static QString rulesWords(const QString &said);
    // host, port (0: not a port), from an address as typed; false: not one
    static bool splitAddress(const QString &address, QString *host, int *port);
    QVariantMap m_remote, m_network, m_secondSetup, m_relayLookup;
    quint64 m_relayAsks = 0;
    QString m_secondError;
    class QTimer *m_setupTimer = nullptr;
    QString m_nearbyMode = QStringLiteral("known");
    QVariantList m_keys;
    bool m_strict = false, m_busy = false;
    QString m_error;
};
