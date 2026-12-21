#include "mic.h"

namespace earbuds
{
namespace
{
QString program()
{
#ifdef ZIRAH_EARBUDS_TESTING
    if (const QString p = qEnvironmentVariable("ZIRAH_EARBUDS_TEST_MIC"); !p.isEmpty()) return p;
#endif
    return QStringLiteral("/usr/libexec/zirah-earbuds-mic");
}
constexpr int kTries = 3;
}

Mic::Mic(QObject *parent) : QObject(parent)
{
    m_answer.setSingleShot(true);
    m_answer.setInterval(2500);
    connect(&m_answer, &QTimer::timeout, this, [this] {
        if (m_state != Starting) return;
        if (m_tries < kTries) { go(); return; }
        emit ask(false);
        qWarning("zirah-earbuds: the AirPods didn't start their microphone after %d tries", kTries);
        stop();
        set(Failed);
        emit failed();
    });
    // Apps close and open a microphone within moments: only a real pause stops it
    m_rest.setSingleShot(true);
    m_rest.setInterval(800);
    connect(&m_rest, &QTimer::timeout, this, [this] {
        if ((m_wanted && m_worn) || (m_state != Starting && m_state != Running)) return;
        m_answer.stop();
        emit ask(false);
        set(Waiting);
        emit rested();
    });
    m_again.setSingleShot(true);
    connect(&m_again, &QTimer::timeout, this, [this] { start(m_name); });
}

Mic::~Mic() { stop(); }

void Mic::set(State s)
{
    if (s == m_state) return;
    m_state = s;
    emit stateChanged();
}

void Mic::start(const QString &name)
{
    if (m_process) return;
    m_name = name;
    m_wanted = false;
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    connect(m_process, &QProcess::readyReadStandardOutput, this, &Mic::read);
    connect(m_process, &QProcess::finished, this, [this, p = m_process](int code) {
        p->deleteLater();
        if (p != m_process) return;
        m_process = nullptr;
        m_wanted = false;
        if (m_state == Starting || m_state == Running) emit ask(false);
        // PipeWire itself started anew (Security Center's camera level does that): so does this
        const bool again = code == 3 && ++m_ended <= 5;
        qWarning("zirah-earbuds: the microphone's program stopped (%d)%s", code, again ? "; starting it again" : "");
        set(again ? Waiting : Failed);
        if (again) m_again.start(3000);
    });
    m_process->start(program(), {name.left(80)});
    set(Waiting);
}

void Mic::stop()
{
    m_answer.stop();
    m_rest.stop();
    m_again.stop();
    if (m_state == Running || m_state == Starting) emit ask(false);
    if (QProcess *p = std::exchange(m_process, nullptr)) {
        p->disconnect(this);
        p->setParent(nullptr);              // it may outlive this a moment
        p->closeWriteChannel();             // it ends when its input does
        connect(p, &QProcess::finished, p, &QObject::deleteLater);
        QTimer::singleShot(2000, p, &QProcess::kill);
    }
    m_wanted = false;
    set(Off);
}

void Mic::read()
{
    while (m_process && m_process->canReadLine()) {
        const QByteArray line = m_process->readLine(64).trimmed();
        if (line == "open") { m_wanted = true; m_tries = 0; if (m_worn && m_state == Waiting) go(); }
        else if (line == "closed") { m_wanted = false; m_rest.start(); }
    }
}

void Mic::go()
{
    ++m_tries;
    set(Starting);
    emit ask(true);
    m_answer.start();
}

void Mic::worn(bool yes)
{
    if (yes == m_worn) return;
    m_worn = yes;
    if (!yes) { m_rest.start(); return; }
    if (m_wanted && m_state == Waiting) { m_tries = 0; go(); }
}

void Mic::sound(std::span<const uint8_t> piece)
{
    if (!m_process || piece.empty() || piece.size() > 1024) return;
    if (m_state == Starting) { m_answer.stop(); set(Running); }
    if (m_state != Running || m_process->bytesToWrite() > 64 * 1024) return;     // (it fell behind: old sound helps nobody)
    const char head[2] = {char(piece.size() & 0xff), char(piece.size() >> 8)};
    m_process->write(head, 2);
    m_process->write(reinterpret_cast<const char *>(piece.data()), qint64(piece.size()));
}
}
