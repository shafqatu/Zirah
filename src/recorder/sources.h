#pragma once
// What can be recorded, for the Sources panel: PipeWire's sources and the
// default output, whose sound is "this computer's sound". They're read from
// PipeWire's registry in the app itself (its nodes, and the "default"
// metadata for the default input and output), live: Zirah Recorder's
// AppArmor profile lets it start no programs, so not with pw-dump as
// Control Panel's Sound page does (src/common/audiocontrol.cpp). While the
// panel shows (metering), each one gets a small capture stream of its own
// and a live level, so the person can see which microphone hears them.
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <memory>
#include <vector>

namespace Rec
{
class Capture;

class Sources : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Sources)
    QML_SINGLETON
    Q_PROPERTY(bool available READ available NOTIFY changed)          // PipeWire answered
    // [{name (node.name), label, detail, kind: mic|usb|bluetooth|line|virtual, channels, rate, bits, isDefault}]
    Q_PROPERTY(QVariantList inputs READ inputs NOTIFY changed)
    Q_PROPERTY(QString defaultInput READ defaultInput NOTIFY changed)
    Q_PROPERTY(QString outputName READ outputName NOTIFY changed)      // the default output's node.name
    Q_PROPERTY(QString outputLabel READ outputLabel NOTIFY changed)
    Q_PROPERTY(int outputBits READ outputBits NOTIFY changed)
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY watchingChanged)   // kept for QML; the list is always live
    Q_PROPERTY(bool metering READ metering WRITE setMetering NOTIFY meteringChanged)   // live levels
    // The computer's sound is listened to for its level only once the person
    // has said yes to recording it ("Always for Zirah Recorder"); otherwise
    // its row shows no level and the top bar stays as it was
    Q_PROPERTY(bool meterComputer READ meterComputer WRITE setMeterComputer NOTIFY meteringChanged)
    // node.name → level in dBFS (−90 … 0); "computer" for this computer's sound
    Q_PROPERTY(QVariantMap levels READ levels NOTIFY levelsChanged)

  public:
    static Sources *instance();
    static Sources *create(QQmlEngine *, QJSEngine *);
    ~Sources() override;

    bool available() const { return m_available; }
    QVariantList inputs() const { return m_inputs; }
    QString defaultInput() const { return m_defaultInput; }
    QString outputName() const { return m_defaultOutput; }
    QString outputLabel() const { return m_outputLabel; }
    int outputBits() const { return m_outputBits; }
    bool watching() const { return m_watching; }
    void setWatching(bool on);
    bool metering() const { return m_metering; }
    void setMetering(bool on);
    bool meterComputer() const { return m_meterComputer; }
    void setMeterComputer(bool on);
    QVariantMap levels() const { return m_levels; }

    Q_INVOKABLE void refresh();
    // The input by node.name ("" = the default one); {} when unknown
    Q_INVOKABLE QVariantMap input(const QString &name) const;
    // Waits until PipeWire has told everything it knows (start-up and tests)
    void refreshNow();
    // Screenshots: made-up sources instead of PipeWire's
    void setDemo(const QVariantList &inputs, const QVariantMap &levels);

    struct Registry;   // PipeWire's side (sources.cpp)

  signals:
    void changed();
    void watchingChanged();
    void meteringChanged();
    void levelsChanged();

  private:
    explicit Sources(QObject *parent = nullptr);
    void startMeters();
    void stopMeters();
    void rebuild();

    bool m_available = false, m_metering = false, m_demo = false, m_meterComputer = false;
    QVariantList m_inputs;
    QString m_defaultInput, m_defaultOutput, m_outputLabel;
    int m_outputBits = 16;
    QVariantMap m_levels;
    bool m_watching = false;
    QTimer m_settle;                     // changes come in bursts: the list is made once they've settled
    std::unique_ptr<Registry> m_registry;
    std::vector<std::unique_ptr<Capture>> m_meters;
};
}
