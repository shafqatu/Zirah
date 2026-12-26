#pragma once
// Where sound goes, through PipeWire's own small programs (wpctl, pw-dump):
// is it the earbuds, away from them to the speakers, back again, and quieter
// for a moment while the wearer talks.
#include <QJsonArray>
#include <QObject>

#include <functional>

namespace earbuds
{
class Sound : public QObject
{
    Q_OBJECT
  public:
    using QObject::QObject;
    /** Does sound go to the device with this address? Asked each time: nothing runs in between */
    void isHere(const QString &address, std::function<void(bool)> answer);
    /** Sound goes to the computer's own speakers (or whatever is best besides these) */
    void leave(const QString &address);
    /** … and to the earbuds again, unless the person chose another place meanwhile */
    void comeBack(const QString &address);
    /** Choose them, whatever was chosen before */
    void choose(const QString &address);
    /** Quieter while the wearer talks (Conversation Awareness) … */
    void quieter(const QString &address);
    /** … and as loud as before: at once if sound goes to them, else when it does again (ask
     *  again then), unless the person changed the volume meanwhile */
    void normal(const QString &address);
    /** What it does to the volume goes to the log too (ZIRAH_EARBUDS_DEBUG) */
    bool debug = false;
    /** Music in stereo over AAC and friends again, after the microphone's stream ran */
    void reopen(const QString &address);

    /** The outputs in what pw-dump said: for the tests */
    struct Output { int id = 0; QString name; double priority = 0; bool suspendedAway = false; };
    static QList<Output> outputs(const QJsonArray &dump, QString *current);

  private:
    void run(const QString &program, const QStringList &args, std::function<void(int, const QByteArray &)> done);
    void dump(std::function<void(const QList<Output> &, const QString &)> done);
    static bool isFrom(const QString &node, const QString &address);
    QString m_movedTo;          // where leave() put it
    // Quieter: how loud it was and is, for whom, and whether it still should be (the
    // programs answer later: a "back to normal" may come before the quieter is done)
    double m_loud = -1, m_quiet = -1;
    QString m_for;
    bool m_wantQuiet = false;
};
}
