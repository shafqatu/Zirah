#pragma once
// The bridge's MAP and PBAP side for iPhones: obexd (bluez-obexd, rebuilt by
// Zirah from Debian's BlueZ 5.82 source without Evolution's libraries,
// scripts/build-obexd.sh) on a private dbus-daemon only the bridge can
// reach, with only its "bluetooth" and "mns" plugins (no file sharing, no
// phone book of ours offered to anyone). For each linked iPhone in reach:
//   - a MAP session: each new text or iMessage obexd hears of (MNS) is saved
//     with Message1.Get into the phone link's obex folder and the file's
//     name handed to the engine, which reads it; replies are bMessages the
//     engine wrote there, pushed with PushMessage;
//   - a PBAP session (if "names" is on): the phone book (FN and TEL only)
//     pulled into a file there, once a day.
#include <QDBusConnection>
#include <QDBusMessage>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSet>

class QProcess;

namespace phone
{
class Obex : public QObject
{
    Q_OBJECT
  public:
    Obex(const QString &run, QObject *parent = nullptr);
    ~Obex() override;
    void setPhones(const QJsonArray &list);
    void reach(const QString &address, bool connected);
    void push(const QString &address, const QString &file, const QString &id);

  signals:
    /** e: ready | gone | message (file) | pushed | failed (id) | names (file) */
    void event(const QString &address, const QString &e, const QJsonObject &extra);

  private slots:
    void added(const QDBusMessage &m);
    void removed(const QDBusMessage &m);
    void props(const QString &iface, const QVariantMap &changed, const QStringList &invalidated, const QDBusMessage &m);

  private:
    bool startDaemons();
    void stopDaemons();
    void open(const QString &address, const QString &target);
    QDBusConnection bus() const;

    QString m_run, m_address;
    QProcess *m_dbus = nullptr, *m_obexd = nullptr;
    QJsonArray m_phones;
    QSet<QString> m_inReach;
    QHash<QString, QString> m_sessions;           // session path → address
    QHash<QString, QString> m_mapSession;         // address → MAP session path
    QHash<QString, QJsonObject> m_transfers;      // transfer path → {address, kind: message|push|names, file, id}
    qint64 m_seq = 0;
};
}
