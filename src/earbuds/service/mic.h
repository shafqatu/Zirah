#pragma once
// The stereo-safe microphone: AirPods send the voice over their own channel
// while music stays in stereo. The sound is taken apart by a program of its
// own (zirah-earbuds-mic, behind its own walls), which shows up as a
// microphone in PipeWire. This starts and stops the stream as apps need it.
#include <QObject>
#include <QProcess>
#include <QTimer>

#include <cstdint>
#include <span>

namespace earbuds
{
class Mic : public QObject
{
    Q_OBJECT
  public:
    enum State { Off, Waiting, Starting, Running, Failed };
    explicit Mic(QObject *parent = nullptr);
    ~Mic() override;
    /** A microphone called @name appears; nothing is sent until an app uses it */
    void start(const QString &name);
    void stop();
    State state() const { return m_state; }
    /** An app has it open */
    bool wanted() const { return m_wanted; }
    /** One piece of sound from the AirPods */
    void sound(std::span<const uint8_t> piece);
    /** Whether a bud is in an ear: nothing is started otherwise */
    void worn(bool yes);

  signals:
    /** Ask the AirPods to start or stop sending */
    void ask(bool on);
    void stateChanged();
    /** Three tries and no sound: the ordinary way has to do */
    void failed();
    /** The stream ended: music may open its own again */
    void rested();

  private:
    void read();
    void go();
    void set(State s);
    QProcess *m_process = nullptr;
    State m_state = Off;
    bool m_wanted = false, m_worn = false;
    int m_tries = 0, m_ended = 0;
    QString m_name;
    QTimer m_answer, m_rest, m_again;
};
}
