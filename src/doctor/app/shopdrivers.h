// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The repair shop's Drivers page (shop.h): Zirah-signed driver add-ons that
// fit this computer, as Control Panel › Drivers knows them (zirah-updated:
// org.zirah.Updates1 Addons(), or the copy it leaves in /run/zirah/addons.json).
// The shop can't be an administrator: Install asks zirah-lendd
// (Lend.installAddon), which installs it the update service's own way. The
// owner keeps or removes it afterwards (the note).
//
//   list  [{ name, title (as the page says it: "NVIDIA graphics add-on"), variant, device,
//            state: none | installing | waiting | ready | on | bad, progress, installed, why }]
//
// Pictures: ZIRAH_DRIVERS_SAMPLE=<file.json> ({"list": [...]}, as Control Panel's).
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>

class ShopDrivers : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(ShopDrivers)
    QML_SINGLETON
    Q_PROPERTY(QVariantList list READ list NOTIFY changed)
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    Q_PROPERTY(QString pending READ pending NOTIFY changed)   // the add-on being asked for
    Q_PROPERTY(QString error READ error NOTIFY changed)
public:
    explicit ShopDrivers(QObject *parent);
    static ShopDrivers *instance();
    static ShopDrivers *create(QQmlEngine *, QJSEngine *) { return instance(); }

    QVariantList list() const { return m_list; }
    bool loaded() const { return m_loaded; }
    QString pending() const { return m_pending; }
    QString error() const { return m_error; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void install(const QString &name);
    Q_INVOKABLE void clearError();

signals:
    void changed();

private slots:
    void serviceChanged();

private:
    void take(const QVariantList &all);
    QVariantList m_all, m_list;
    bool m_loaded = false, m_reading = false;
    QString m_pending, m_error;
    QTimer m_soon;
};
