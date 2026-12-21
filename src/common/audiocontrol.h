#pragma once
// Sound, for Control Panel › Sound and Quick settings (the canvas board
// "Network, Bluetooth and Sound"): PipeWire, read with pw-dump and changed
// with wpctl and pw-cli. Outputs and inputs (and which is in use), their
// volume, mute and balance, each app's own volume, a level meter for the
// microphone (while the page shows it) and a test sound.
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class AudioControl : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Audio)
    QML_SINGLETON
    Q_PROPERTY(bool present READ present NOTIFY changed)
    // [{id, name, desc, kind: speakers|headphones|hdmi|bluetooth|usb|mic|other, current, volume 0-150, muted, balance -1..1;
    //   Bluetooth: codec (aac, ldac, sbc…), address}]
    Q_PROPERTY(QVariantList outputs READ outputs NOTIFY changed)
    Q_PROPERTY(QVariantList inputs READ inputs NOTIFY changed)
    // Apps playing now: [{id, name, app, volume, muted}]
    Q_PROPERTY(QVariantList apps READ apps NOTIFY changed)
    Q_PROPERTY(QVariantMap output READ output NOTIFY changed)       // the one in use
    Q_PROPERTY(QVariantMap input READ input NOTIFY changed)
    Q_PROPERTY(double level READ level NOTIFY levelChanged)         // the input's level, 0..1, while metering
    // Followed as PipeWire changes while something shows the lists (a page or
    // Quick settings): one `pw-dump -m` that stays running, not one a second
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY changed)

public:
    explicit AudioControl(QObject *parent = nullptr);
    ~AudioControl() override;

    bool present() const { return !m_outputs.isEmpty() || !m_inputs.isEmpty(); }
    QVariantList outputs() const { return m_outputs; }
    QVariantList inputs() const { return m_inputs; }
    QVariantList apps() const { return m_apps; }
    QVariantMap output() const;
    QVariantMap input() const;
    double level() const { return m_level; }
    bool watching() const { return m_watching; }
    void setWatching(bool on);

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setDefault(int id);
    Q_INVOKABLE void setVolume(int id, int percent);
    Q_INVOKABLE void setMuted(int id, bool muted);
    // The output in use: -1 left … 0 even … 1 right
    Q_INVOKABLE void setBalance(int id, double balance);
    Q_INVOKABLE void startMeter();
    Q_INVOKABLE void stopMeter();
    Q_INVOKABLE void testSound();

signals:
    void changed();
    void levelChanged();

private:
    void read(const QByteArray &json);
    void read(const QJsonArray &all);
    void readMeter();
    void startMonitor();
    void stopMonitor();
    void readMonitor();
    bool takeMonitor(const QByteArray &array, bool first);

    bool m_watching = false;
    // The running `pw-dump -m`: the nodes, devices and metadata it has told
    // of so far (by id, in pw-dump's own order), read again soon after a change
    QProcess *m_monitor = nullptr;
    QByteArray m_monitorBuffer;
    bool m_monitorFirst = true;   // the next array is the whole picture
    bool m_live = false;          // its first picture is in
    int m_restarts = 0;
    QMap<int, QJsonObject> m_objects;
    QTimer m_soon;
    QProcess *m_dump = nullptr;
    QProcess m_meter;
    QVariantList m_outputs, m_inputs, m_apps;
    QString m_defaultSink, m_defaultSource;   // node names
    double m_level = 0;
    QString m_testFile;
};
