#pragma once
// Control Panel › Drivers (and Updates & Recovery's add-on lines): Zirah's
// system add-ons, from its update service (zirah-updated, src/updated:
// org.zirah.Updates1 on the system bus, Addons() and Status()). An add-on is
// a signed piece of the system built for one Zirah version, such as NVIDIA's
// driver (docs/design.md, "System add-ons"). Installing and removing ask for
// an administrator's password (the shell's polkit prompt); either takes
// effect at the next restart.
//
// For pictures of states a computer can't show (an NVIDIA card in a virtual
// machine), ZIRAH_DRIVERS_SAMPLE=<file.json> reads {"list": [...], "held":
// {...}, "current": "…", "load": [...], "loadNow": "…"} from a file instead.
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class AddonsInfo : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Addons)
    QML_SINGLETON
    Q_PROPERTY(bool service READ service NOTIFY changed)          // the update service answered
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)            // the first answer (or none) came
    Q_PROPERTY(QVariantList list READ list NOTIFY changed)        // Addons(): one map per add-on
    Q_PROPERTY(QVariantMap held READ held NOTIFY changed)         // Status().Held: an update waiting for add-ons, or {}
    Q_PROPERTY(QString current READ current NOTIFY changed)       // the running version
    // A call on its way: install:NAME | remove:NAME | retry:NAME | without:VERSION | ""
    Q_PROPERTY(QString pending READ pending NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // The card, last minute (nvidia-smi, while watching): busy % samples, and "38% busy · 61 °C"
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY loadChanged)
    Q_PROPERTY(QVariantList load READ load NOTIFY loadChanged)
    Q_PROPERTY(QString loadNow READ loadNow NOTIFY loadChanged)
    Q_PROPERTY(QString memory READ memory NOTIFY loadChanged)     // "12 GB", once the driver runs
    Q_PROPERTY(bool sample READ sample CONSTANT)

public:
    explicit AddonsInfo(QObject *parent = nullptr);
    bool service() const { return m_service; }
    bool loaded() const { return m_loaded; }
    QVariantList list() const { return m_list; }
    QVariantMap held() const { return m_held; }
    QString current() const { return m_current; }
    QString pending() const { return m_pending; }
    QString error() const { return m_error; }
    bool watching() const { return m_watching; }
    void setWatching(bool on);
    QVariantList load() const { return m_load; }
    QString loadNow() const { return m_loadNow; }
    QString memory() const { return m_memory; }
    bool sample() const { return m_sample; }

    /** The add-on called name, or {} */
    Q_INVOKABLE QVariantMap get(const QString &name) const;
    /** The graphics add-on for a card in this computer (or installed), or {} */
    Q_INVOKABLE QVariantMap graphics() const;
    /** Asks for an administrator's password; the add-on comes in at the next restart */
    Q_INVOKABLE void install(const QString &name);
    /** Asks for an administrator's password; it goes at the next restart */
    Q_INVOKABLE void remove(const QString &name);
    /** Try a held add-on again at the next start */
    Q_INVOKABLE void retry(const QString &name);
    /** A security fix waiting for its add-ons: take it now, with simple graphics until they come (restarts) */
    Q_INVOKABLE void updateWithout(const QString &version);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void clearError();
    /** "310 MB" */
    Q_INVOKABLE QString bytes(double n) const;

signals:
    void changed();
    void loadChanged();
    void done(const QString &what);   // a call came back fine

private slots:
    void serviceChanged();

private:
    void read();
    void readSample();
    void call(const QString &method, const QString &arg, const QString &what);
    void sampleLoad();

    bool m_service = false, m_loaded = false, m_sample = false;
    bool m_reading = false, m_readAgain = false;
    QVariantList m_list;
    QVariantMap m_held;
    QString m_current, m_pending, m_error;
    bool m_watching = false;
    QVariantList m_load;
    QString m_loadNow, m_memory;
    QTimer m_soon, m_loadTimer;
};
