#pragma once
// "Try the microphone" (Bluetooth › your earbuds): five seconds from one
// microphone, kept in memory only, played back on the sound output in use and
// then gone. Never written to a file.
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class MicTry : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // idle, listening (recording), playing, silent (it heard nothing), failed
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QVariantList bars READ bars NOTIFY changed)        // 0..1 each, as many as were heard
    Q_PROPERTY(double played READ played NOTIFY changed)          // 0..1 while it plays
    Q_PROPERTY(int count READ count CONSTANT)                     // bars in five seconds

  public:
    explicit MicTry(QObject *parent = nullptr);
    ~MicTry() override;
    QString state() const { return m_state; }
    QVariantList bars() const { return m_bars; }
    double played() const { return m_played; }
    int count() const { return kBars; }

    /** Record from the node @source ("" the microphone in use) and play it back on @sink ("" the output in use) */
    Q_INVOKABLE void start(const QString &source = {}, const QString &sink = {});
    Q_INVOKABLE void stop();

  signals:
    void changed();

  private:
    static constexpr int kRate = 16000, kSeconds = 5, kBars = 44;
    void take();
    void play();
    void finish(const QString &state);
    QString m_state = QStringLiteral("idle");
    QVariantList m_bars;
    double m_played = 0;
    QByteArray m_sound;
    QString m_sink;
    QProcess m_record, m_play;
    QTimer m_limit, m_step;
    qint64 m_playedSince = 0;
};
