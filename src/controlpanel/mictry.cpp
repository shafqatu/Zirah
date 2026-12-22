#include "mictry.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QtEndian>

#include <cmath>

MicTry::MicTry(QObject *parent) : QObject(parent)
{
    connect(&m_record, &QProcess::readyReadStandardOutput, this, &MicTry::take);
    connect(&m_record, &QProcess::finished, this, [this] { if (m_state == QLatin1String("listening")) finish(QStringLiteral("failed")); });
    connect(&m_record, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) finish(QStringLiteral("failed")); });
    connect(&m_play, &QProcess::finished, this, [this] { if (m_state == QLatin1String("playing")) finish(QStringLiteral("idle")); });
    connect(&m_play, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) finish(QStringLiteral("failed")); });
    m_limit.setSingleShot(true);
    // A microphone that needs a moment to start (a headset changing mode) gets it
    connect(&m_limit, &QTimer::timeout, this, [this] { if (m_state == QLatin1String("listening")) { if (m_sound.size() > kRate) play(); else finish(QStringLiteral("silent")); } });
    m_step.setInterval(60);
    connect(&m_step, &QTimer::timeout, this, [this] {
        m_played = qBound(0.0, (QDateTime::currentMSecsSinceEpoch() - m_playedSince) / (1000.0 * kSeconds), 1.0);
        emit changed();
    });
}

MicTry::~MicTry()
{
    for (QProcess *p : {&m_record, &m_play}) {
        p->disconnect(this);
        if (p->state() == QProcess::NotRunning) continue;
        p->terminate();
        if (!p->waitForFinished(500)) p->kill();
        p->waitForFinished(200);
    }
}

void MicTry::start(const QString &source, const QString &sink)
{
    if (m_state == QLatin1String("listening") || m_state == QLatin1String("playing")) return;
    m_sound.clear();
    m_bars.clear();
    m_played = 0;
    m_sink = sink;
    m_state = QStringLiteral("listening");
    emit changed();
    QStringList args{QStringLiteral("--raw"), QStringLiteral("--rate"), QString::number(kRate), QStringLiteral("--channels"), QStringLiteral("1"), QStringLiteral("--format"), QStringLiteral("s16"),
                     // Named for the app, so the top bar's microphone light says who listens
                     QStringLiteral("-P"), QStringLiteral("{ application.name = \"%1\" media.name = \"Trying the microphone\" }").arg(QCoreApplication::translate("MicTry", "Control Panel"))};
    if (!source.isEmpty()) args << QStringLiteral("--target") << source;
    args << QStringLiteral("-");
    m_record.start(QStringLiteral("pw-record"), args);
    m_limit.start((kSeconds + 6) * 1000);
}

void MicTry::take()
{
    const QByteArray more = m_record.readAllStandardOutput();
    if (m_state != QLatin1String("listening")) return;
    m_sound += more;
    const qsizetype whole = qsizetype(kRate) * 2 * kSeconds, piece = whole / kBars / 2 * 2;
    bool grew = false;
    while (m_bars.size() < kBars && m_sound.size() >= (m_bars.size() + 1) * piece) {
        const char *d = m_sound.constData() + m_bars.size() * piece;
        double sum = 0;
        for (qsizetype i = 0; i + 1 < piece; i += 2) { const double v = qFromLittleEndian<qint16>(d + i) / 32768.0; sum += v * v; }
        // −50 dB is empty, −8 dB is full
        const double db = 10 * std::log10(sum / (piece / 2) + 1e-10);
        m_bars << qBound(0.0, (db + 50) / 42, 1.0);
        grew = true;
    }
    if (grew) emit changed();
    if (m_sound.size() >= whole) { m_sound.truncate(whole); play(); }
}

void MicTry::play()
{
    m_limit.stop();
    bool heard = false;
    for (const QVariant &b : std::as_const(m_bars)) heard = heard || b.toDouble() > 0.02;
    m_state = QStringLiteral("playing");
    m_record.terminate();
    if (!heard) { finish(QStringLiteral("silent")); return; }
    m_playedSince = QDateTime::currentMSecsSinceEpoch();
    m_step.start();
    emit changed();
    QStringList args{QStringLiteral("--raw"), QStringLiteral("--rate"), QString::number(kRate), QStringLiteral("--channels"), QStringLiteral("1"), QStringLiteral("--format"), QStringLiteral("s16")};
    if (!m_sink.isEmpty()) args << QStringLiteral("--target") << m_sink;
    args << QStringLiteral("-");
    m_play.start(QStringLiteral("pw-play"), args);
    m_play.write(m_sound);
    m_play.closeWriteChannel();
}

void MicTry::finish(const QString &state)
{
    m_state = state;
    m_limit.stop();
    m_step.stop();
    m_played = 0;
    m_sound.fill('\0');
    m_sound.clear();
    if (m_record.state() != QProcess::NotRunning) m_record.terminate();
    emit changed();
}

void MicTry::stop()
{
    if (m_play.state() != QProcess::NotRunning) m_play.terminate();
    finish(QStringLiteral("idle"));
}
