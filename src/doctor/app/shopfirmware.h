// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The repair shop's Firmware page (shop.h): the makers' firmware for this
// computer's parts through fwupd (src/firmware/fwupdbus.h), read without a
// password. Update downloads the file fwupd's signed list names, checks it
// against that list, and hands it to fwupd's own Install as the shop's account:
// fwupd's polkit actions decide, and while it's lent with "Firmware updates"
// on, Zirah's rule lets the shop's group do them (src/lend/CONTRACT.md).
// Firmware can't be undone, and the owner sees every update afterwards.
//
//   parts  [{ id, name, vendor, version, update: { version, size, summary } | null,
//             live (it updates without a restart), state: upd | ok | run | done | fail, error }]
//   job    { id, kind: look | download | install, percent, error, done }
//
// Pictures without fwupd: ZIRAH_FIRMWARE_SAMPLE=<file.json> ({"parts": [...]}, as Control Panel's).
#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>
#include <QVariantMap>

class ShopFirmware : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(ShopFirmware)
    QML_SINGLETON
    Q_PROPERTY(bool service READ service NOTIFY changed)   // fwupd is here
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    Q_PROPERTY(bool reading READ reading NOTIFY changed)
    Q_PROPERTY(QVariantList parts READ parts NOTIFY changed)
    Q_PROPERTY(QString listProblem READ listProblem NOTIFY changed)   // fwupd's words when it has no makers' list
    Q_PROPERTY(QVariantMap job READ job NOTIFY changed)
public:
    explicit ShopFirmware(QObject *parent);
    static ShopFirmware *instance();
    static ShopFirmware *create(QQmlEngine *, QJSEngine *) { return instance(); }

    bool service() const { return m_service; }
    bool loaded() const { return m_loaded; }
    bool reading() const { return m_reading; }
    QVariantList parts() const { return m_parts; }
    QString listProblem() const { return m_listProblem; }
    QVariantMap job() const { return m_job; }

    Q_INVOKABLE void refresh();
    /** fwupd fetches the makers' list again (fwupdmgr refresh), then the parts are read again */
    Q_INVOKABLE void look();
    /** The newest update fwupd offers for that part */
    Q_INVOKABLE void update(const QString &id);
    Q_INVOKABLE void clearJob();

signals:
    void changed();

private slots:
    void fwupdChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated);

private:
    struct Read
    {
        bool service = false;
        QVariantList parts;
        QHash<QString, QVariantMap> releases, remotes, devices;
        QString problem;
    };
    static Read readAll();
    void setJob(const QVariantMap &job);
    void install(const QString &id, const QByteArray &cab);
    bool m_service = false, m_loaded = false, m_reading = false, m_again = false;
    QVariantList m_parts;
    QString m_listProblem;
    QVariantMap m_job;
    QHash<QString, QVariantMap> m_releases, m_remotes, m_devices;
    QNetworkAccessManager m_net;
};
