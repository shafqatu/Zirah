#pragma once
// Control Panel › Phones (canvas board PhoneSettings): the linked phones,
// what each shares, where the link works, how long messages stay. All of it
// is Zirah Phone's service (org.zirah.Phone, src/phone); nothing is kept
// here. ZIRAH_PHONE_SAMPLE=FILE shows made-up data (the page's renders).
#include <QObject>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class PhoneSettings : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Phones)
    QML_SINGLETON
    // The service's Status: {name, keep, store, kept{…}, network{…}, hotspots[…], phones[…]}
    Q_PROPERTY(QVariantMap status READ status NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)

  public:
    explicit PhoneSettings(QObject *parent = nullptr);
    QVariantMap status() const { return m_status; }
    bool running() const { return m_running; }
    QString error() const { return m_error; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setShare(const QString &phone, const QString &key, bool on);
    Q_INVOKABLE void setApp(const QString &phone, const QString &app, bool on);
    Q_INVOKABLE void setKeep(const QString &mode);
    Q_INVOKABLE void setName(const QString &name);
    Q_INVOKABLE void unlink(const QString &phone);
    Q_INVOKABLE void forget(const QString &phone);
    Q_INVOKABLE void useHere();
    Q_INVOKABLE void forgetHotspot(const QString &network);
    /** The Phone window, on a page (link, messages…) */
    Q_INVOKABLE void openApp(const QString &page = {}, const QString &phone = {});

  signals:
    void changed();

  private:
    void call(const QString &method, const QVariantList &args);
    QVariantMap m_status;
    bool m_running = false, m_sample = false;
    QString m_error;
    QTimer m_refresh;
};
