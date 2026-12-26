#pragma once
// org.zirah.Keyring at /org/zirah/Keyring: the interface of the Passwords
// app and the Firefox bridge. org.zirah.Keyring.xml is its documentation
// (and a test checks the two agree); client/keyringclient.h is the library
// the apps link instead of calling it by hand.
#include "broker.h"
#include "passkeys.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusServiceWatcher>
#include <QDBusUnixFileDescriptor>
#include <QHash>
#include <QObject>
#include <QVariantMap>

#include <memory>

namespace zirah::keyring
{
class BusSession;
}

namespace keyring
{
class BoxCompartments;

class ZirahApi : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Keyring")

  public:
    ZirahApi(Broker &broker, const QDBusConnection &bus, QObject *parent = nullptr);
    ~ZirahApi() override;
    bool registerObject();
    void setBoxes(BoxCompartments *boxes) { m_boxes = boxes; }

  public slots:
    QDBusObjectPath OpenSession(const QByteArray &clientKey, QByteArray &serverKey);
    void CloseSession(const QDBusObjectPath &session);
    QVariantMap GetStatus();
    QVariantMap Counts();
    bool Unlock(const QString &purpose, const QString &itemId);
    void Lock();
    void LockAll();
    QList<QVariantMap> List(const QString &group, const QString &search);
    QVariantMap Get(const QString &id);
    QByteArray GetSecrets(const QDBusObjectPath &session, const QString &id, const QString &purpose);
    QByteArray GetCode(const QDBusObjectPath &session, const QString &id);
    QString Create(const QDBusObjectPath &session, const QVariantMap &fields, const QByteArray &sealedSecrets);
    void Update(const QDBusObjectPath &session, const QString &id, const QVariantMap &fields, const QByteArray &sealedSecrets);
    void Delete(const QString &id);
    void Restore(const QString &id);
    void Purge(const QString &id);
    void MarkUsed(const QString &id);
    QList<QVariantMap> LoginsFor(const QString &site);
    QVariantMap CheckSave(const QDBusObjectPath &session, const QString &site, const QString &username, const QByteArray &sealedPassword);
    QVariantMap SaveLogin(const QDBusObjectPath &session, const QString &site, const QString &username, const QString &title,
                          const QByteArray &sealedPassword);
    void NeverSave(const QString &site);
    void AllowSave(const QString &site);
    QStringList NeverSaveList();
    QByteArray GeneratePassword(const QDBusObjectPath &session, const QVariantMap &options);
    QList<QVariantMap> Audit();
    QVariantMap Export(const QDBusObjectPath &session, const QDBusUnixFileDescriptor &file, const QByteArray &sealedPassphrase);
    QVariantMap Import(const QDBusObjectPath &session, const QDBusUnixFileDescriptor &file, const QByteArray &sealedPassphrase);
    QVariantMap ImportCsv(const QDBusUnixFileDescriptor &file);
    // Travel mode's engine only (src/travel/CONTRACT.md)
    QVariantMap TravelOut(const QDBusObjectPath &session, const QDBusUnixFileDescriptor &file, const QByteArray &sealedRequest);
    QVariantMap TravelForget();
    QVariantMap TravelBack(const QDBusObjectPath &session, const QDBusUnixFileDescriptor &file, const QByteArray &sealedPassphrase);
    QList<QVariantMap> PasskeysFor(const QString &origin, const QString &rpId);
    QByteArray PasskeyCreate(const QDBusObjectPath &session, const QByteArray &sealedRequest);
    QByteArray PasskeyGet(const QDBusObjectPath &session, const QByteArray &sealedRequest);
    void PasskeyCancel(const QString &token);
    /** Zirah's browser bridge only: name the browser at the other end of this socket in its prompts (callers.h, speakFor). */
    void SpeakFor(const QDBusUnixFileDescriptor &socket);
    // Each Lockers box's own keyring (boxbuses.h). zirah-box-doors only:
    bool OpenBoxBus(const QString &box, const QString &address);
    void CloseBoxBus(const QString &box);
    // Lockers only (a box's page: "Its own keyring"):
    QList<QVariantMap> BoxItems(const QString &box);
    void EmptyBox(const QString &box);
    void ForgetBox(const QString &box);

  signals:
    void ItemsChanged();
    void StateChanged();
    void BoxItemsChanged(const QString &box);

  private:
    struct SessionEntry
    {
        QString owner;
        std::shared_ptr<zirah::keyring::BusSession> crypto;
    };
    // A reply sent later, after a prompt.
    struct Later
    {
        QDBusConnection bus;
        QDBusMessage message;
        void reply(const QVariantList &args) const { bus.send(message.createReply(args)); }
        void error(const QString &name, const QString &text) const { bus.send(message.createErrorReply(name, text)); }
    };
    /** The reply to the call being handled, sent later; its caller is watched (watchCaller). */
    Later later();
    /**
     * Watch the caller of the call being handled: when it leaves the bus
     * (closed, killed, crashed), its questions on screen go and count as
     * refused (callerLeft). A caller already gone counts the same.
     */
    void watchCaller();
    /** A caller left the bus: forget it, drop its sessions, cancel its questions. */
    void callerLeft(const QString &name);
    Caller who();
    std::shared_ptr<zirah::keyring::BusSession> session(const QDBusObjectPath &path);
    bool unseal(const QDBusObjectPath &path, const QByteArray &sealed, const QString &method, QJsonObject *out);
    QByteArray seal(const std::shared_ptr<zirah::keyring::BusSession> &s, const QJsonObject &plain, const QString &method);
    Item *entry(const QString &id);
    QString what(const Item &item) const;
    QVariantMap itemMap(const Item &item, const QHash<QString, QStringList> &byPassword) const;
    QHash<QString, QStringList> passwordGroups() const;
    bool needLogin();
    /** The caller is zirah-travel-engine, the very file Zirah installed; else AccessDenied. */
    bool fromTravel(const Caller &c);
    /** The caller is that Zirah program, the very file installed; else AccessDenied. */
    bool fromProgram(const Caller &c, const QString &program);
    bool needGrace();
    /** Run `then` after the re-ask (or at once with grace); replies with Cancelled otherwise. */
    void withReask(const QString &purpose, const QString &itemId, std::function<void(const Later &)> then);
    void fail(const QString &name, const QString &text);
    static bool fromFields(const QVariantMap &fields, const QJsonObject &secrets, EntryChanges *out, QString *error);

    Broker &m_broker;
    Keyring &m_keyring;
    Passkeys m_passkeys;
    QDBusConnection m_bus;
    QDBusServiceWatcher m_watcher;
    QHash<QString, SessionEntry> m_sessions;
    BoxCompartments *m_boxes = nullptr;
    int m_next = 1;
};
}
