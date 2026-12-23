// SPDX-License-Identifier: GPL-3.0-or-later
#include "hardware.h"
#include "health.h"
#include "healthread.h"
#include "memtest.h"
#include "shop.h"

#include <QCoreApplication>
#include <QFile>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QLocale>
#include <QStandardPaths>
#include <QtConcurrent>
#include <QtEndian>

#include <cmath>

static HardwareTests *g_hardware = nullptr;

namespace
{
constexpr int kRate = 48000;
constexpr int kEchoSeconds = 3;
constexpr int kBars = 30;

QString readText(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.read(256)).trimmed();
}

QString hoursWords(int minutes)
{
    const int h = minutes / 60, m = minutes % 60;
    return h > 0 ? HardwareTests::tr("%1 h %2 min").arg(h).arg(m) : HardwareTests::tr("%1 min").arg(qMax(1, m));
}

QString number(qint64 n) { return QLocale().toString(n); }

// The same name PipeWire shows in the top bar's sound and microphone lights
QString streamWords(const char *what)
{
    // (no quotes from a translation inside PipeWire's quotes)
    const QString app = HardwareTests::tr("Zirah Doctor").remove(u'"'), name = QCoreApplication::translate("HardwareTests", what).remove(u'"');
    return QStringLiteral("{ application.name = \"%1\" media.name = \"%2\" }").arg(app, name);
}

QVariantMap fromKept(const QJsonObject &o)
{
    QVariantMap m = o.toVariantMap();
    m.remove(QStringLiteral("before"));
    m.insert(QStringLiteral("done"), true);
    return m;
}

QJsonObject keep(const QVariantMap &m)
{
    QJsonObject o = QJsonObject::fromVariantMap(m);
    o.remove(QStringLiteral("done"));
    o.remove(QStringLiteral("running"));
    o.remove(QStringLiteral("fraction"));
    return o;
}

// A tone on one side: three short beeps, faded in and out so they don't click
QByteArray tone(bool left)
{
    const int beep = kRate / 4, gap = kRate * 3 / 20, fade = kRate / 100;
    QByteArray out;
    out.reserve((beep + gap) * 3 * 4);
    for (int b = 0; b < 3; ++b) {
        for (int i = 0; i < beep + gap; ++i) {
            double v = 0;
            if (i < beep) {
                const double edge = qMin(1.0, qMin(i, beep - i) / double(fade));
                v = 0.35 * edge * std::sin(2 * M_PI * 660.0 * i / kRate);
            }
            const qint16 s = qint16(v * 32767), none = 0;
            char frame[4];
            qToLittleEndian<qint16>(left ? s : none, frame);
            qToLittleEndian<qint16>(left ? none : s, frame + 2);
            out.append(frame, 4);
        }
    }
    return out;
}
}

HardwareTests::HardwareTests(QObject *parent) : QObject(parent)
{
    m_memTick.setInterval(250);
    connect(&m_memTick, &QTimer::timeout, this, &HardwareTests::changed);
    m_recordFor.setSingleShot(true);
    connect(&m_recordFor, &QTimer::timeout, this, &HardwareTests::playBack);
    connect(&m_record, &QProcess::readyReadStandardOutput, this, &HardwareTests::takeMic);
    connect(&m_record, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) setStep(QString()); });
    connect(&m_play, &QProcess::finished, this, [this] { if (m_step != QLatin1String("listening")) setStep(QString()); });
    connect(&m_play, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) setStep(QString()); });
    connect(HealthCheck::instance(), &HealthCheck::changed, this, [this] {
        if (!HealthCheck::instance()->busy() && HealthCheck::instance()->isRead()) readDisk(m_diskKeep);
    });
    readKept();
}

HardwareTests::~HardwareTests()
{
    m_memStop = true;
    for (QProcess *p : {&m_record, &m_play}) {
        p->disconnect(this);
        if (p->state() == QProcess::NotRunning) continue;
        p->terminate();
        if (!p->waitForFinished(500)) p->kill();
    }
}

HardwareTests *HardwareTests::instance()
{
    if (!g_hardware) g_hardware = new HardwareTests(qApp);
    QJSEngine::setObjectOwnership(g_hardware, QJSEngine::CppOwnership);
    return g_hardware;
}

bool HardwareTests::soundTools() const
{
    return !QStandardPaths::findExecutable(QStringLiteral("pw-play")).isEmpty() && !QStandardPaths::findExecutable(QStringLiteral("pw-record")).isEmpty();
}

QString HardwareTests::list(const QStringList &items) const { return QLocale().createSeparatedList(items); }

// What this lending's tests found before (the Doctor opened again)
void HardwareTests::readKept()
{
    const QJsonObject kept = RepairShop::instance()->results();
    if (kept.contains(QLatin1String("keyboard"))) m_keyboard = fromKept(kept.value(QLatin1String("keyboard")).toObject());
    if (kept.contains(QLatin1String("memory"))) m_memory = fromKept(kept.value(QLatin1String("memory")).toObject());
    if (kept.contains(QLatin1String("screen"))) m_screen = fromKept(kept.value(QLatin1String("screen")).toObject());
    if (kept.contains(QLatin1String("sound"))) m_sound = fromKept(kept.value(QLatin1String("sound")).toObject());
}

void HardwareTests::refresh(bool keepIt)
{
    readBattery(keepIt);
    // The disk's report comes through HealthCheck (in a thread): readDisk when it's read
    m_diskKeep = m_diskKeep || keepIt;
    HealthCheck::instance()->refreshGlance();
}

// ---- the battery ----------------------------------------------------------------------------

void HardwareTests::readBattery(bool keepIt)
{
    const QString root = qEnvironmentVariable("ZIRAH_POWER_TEST_ROOT");
    const doctor::health::Battery b = doctor::health::readBattery(root);
    QVariantMap m{{QStringLiteral("done"), true}, {QStringLiteral("here"), b.here}};
    if (!b.here) {
        m.insert(QStringLiteral("tone"), QStringLiteral("none"));
        m.insert(QStringLiteral("value"), tr("No battery"));
        m.insert(QStringLiteral("text"), tr("It runs on mains power."));
    } else {
        const int health = b.health() >= 0 ? qMin(100, b.health()) : -1;
        // How long a full charge lasts at the draw now: only while it runs on the battery
        int minutes = -1;
        if (b.status == QLatin1String("discharging") && b.full > 0) {
            const QString d = root + QStringLiteral("/sys/class/power_supply/") + b.name + u'/';
            const double draw = readText(d + (b.energy ? QStringLiteral("power_now") : QStringLiteral("current_now"))).toDouble();
            if (draw > 0) minutes = int(std::lround(b.full / draw * 60));
            if (minutes > 48 * 60) minutes = -1;
        }
        QStringList parts;
        if (b.cycles == 1) parts << tr("1 cycle");
        else if (b.cycles >= 0) parts << tr("%1 cycles").arg(number(b.cycles));
        if (minutes > 0) parts << tr("%1 on a charge").arg(hoursWords(minutes));
        else parts << tr("unplug it to time a charge");
        m.insert(QStringLiteral("health"), health);
        m.insert(QStringLiteral("cycles"), b.cycles);
        m.insert(QStringLiteral("minutes"), minutes);
        m.insert(QStringLiteral("tone"), health < 0 ? QStringLiteral("none") : health >= 80 ? QStringLiteral("ok") : QStringLiteral("warn"));
        m.insert(QStringLiteral("value"), health >= 0 ? tr("%1% health").arg(health) : tr("Health not reported"));
        m.insert(QStringLiteral("text"), parts.join(QStringLiteral(" · ")));
    }
    const bool first = !RepairShop::instance()->results().contains(QLatin1String("battery"));
    m_battery = m;
    emit changed();
    // What it came in with is written down at the first look; later only as a test
    if (keepIt || first) {
        QJsonObject o = keep(m);
        o.remove(QStringLiteral("here"));
        if (o.value(QLatin1String("minutes")).toInt() < 0) o.remove(QStringLiteral("minutes"));
        RepairShop::instance()->recordTest(QStringLiteral("battery"), tr("Battery"), o);
    }
}

// ---- the disk ---------------------------------------------------------------------------------

void HardwareTests::readDisk(bool keepIt)
{
    m_diskKeep = false;
    const HealthCheck *h = HealthCheck::instance();
    const QVariantList all = h->disks();
    QVariantMap d;
    for (const QVariant &v : all)
        if (v.toMap().value(QStringLiteral("system")).toBool()) { d = v.toMap(); break; }
    if (d.isEmpty() && !all.isEmpty()) d = all.first().toMap();
    QVariantMap m{{QStringLiteral("done"), true}};
    const QString tone = d.value(QStringLiteral("tone"), QStringLiteral("none")).toString();
    const QString name = d.value(QStringLiteral("name")).toString();
    const int lifeLeft = d.contains(QStringLiteral("lifeLeft")) ? d.value(QStringLiteral("lifeLeft")).toInt() : -1;
    m.insert(QStringLiteral("tone"), tone);
    if (d.isEmpty()) {
        m.insert(QStringLiteral("value"), tr("Not reported"));
        m.insert(QStringLiteral("text"), h->reportRead() ? tr("No disk here reports its health") : tr("Disk health hasn’t reported yet"));
    } else if (tone == QLatin1String("ok")) {
        m.insert(QStringLiteral("value"), tr("Healthy"));
        m.insert(QStringLiteral("text"), lifeLeft >= 0 ? tr("%1 · %2% worn").arg(name).arg(100 - lifeLeft) : name);
    } else if (tone == QLatin1String("warn") || tone == QLatin1String("bad")) {
        m.insert(QStringLiteral("value"), tone == QLatin1String("bad") ? tr("May fail soon") : tr("Keep an eye on it"));
        m.insert(QStringLiteral("text"), tr("%1 · %2").arg(name, d.value(QStringLiteral("pill")).toString()));
    } else {
        m.insert(QStringLiteral("value"), tr("Not reported"));
        m.insert(QStringLiteral("text"), name);
    }
    if (!d.isEmpty()) {
        m.insert(QStringLiteral("disk"), name);
        if (lifeLeft >= 0) m.insert(QStringLiteral("worn"), 100 - lifeLeft);
    }
    const bool first = !RepairShop::instance()->results().contains(QLatin1String("disk"));
    m_disk = m;
    emit changed();
    if (keepIt || (first && h->reportRead())) RepairShop::instance()->recordTest(QStringLiteral("disk"), tr("Disk"), keep(m));
}

// ---- memory -------------------------------------------------------------------------------------

QVariantMap HardwareTests::memory() const
{
    QVariantMap m = m_memory;
    m.insert(QStringLiteral("running"), m_memRunning);
    m.insert(QStringLiteral("fraction"), m_memPermille.load() / 1000.0);
    if (m_memRunning) m.insert(QStringLiteral("tested"), tr("%1 MB").arg(m_memBytes >> 20));
    return m;
}

void HardwareTests::startMemory()
{
    if (m_memRunning) return;
    const qint64 total = doctor::memtest::total();
    const qint64 bytes = doctor::memtest::sizeFor(doctor::memtest::available());
    if (bytes <= 0) {
        m_memory = {{QStringLiteral("done"), true}, {QStringLiteral("tone"), QStringLiteral("none")}, {QStringLiteral("value"), tr("Not tested")},
                    {QStringLiteral("text"), tr("Too little memory is free to test now")}};
        emit changed();
        return;
    }
    m_memStop = false;
    m_memPermille = 0;
    m_memRunning = true;
    m_memBytes = bytes;
    m_memTick.start();
    emit changed();
    auto *w = new QFutureWatcher<doctor::memtest::Result>(this);
    connect(w, &QFutureWatcher<doctor::memtest::Result>::finished, this, [this, w, total] {
        w->deleteLater();
        const doctor::memtest::Result r = w->result();
        m_memRunning = false;
        m_memTick.stop();
        const QString installed = tr("%1 GB").arg(qMax<qint64>(1, qRound64(total / 1073741824.0)));
        const QString tested = tr("%1 MB").arg(r.bytes >> 20);
        QVariantMap m{{QStringLiteral("done"), true}, {QStringLiteral("testedBytes"), r.bytes}, {QStringLiteral("totalBytes"), total},
                      {QStringLiteral("passes"), r.passes}, {QStringLiteral("seconds"), r.seconds}, {QStringLiteral("errors"), r.errors}};
        const QString time = r.seconds < 60 ? tr("under a minute") : tr("%1 min").arg(qRound64(r.seconds / 60.0));
        if (!r.allocated) {
            m.insert(QStringLiteral("tone"), QStringLiteral("none"));
            m.insert(QStringLiteral("value"), tr("Not tested"));
            m.insert(QStringLiteral("text"), tr("The system didn’t give the memory to test"));
        } else if (r.stopped && r.errors == 0) {
            // Stopped before a pass: nothing to say yet, and what was there before stays
            emit changed();
            emit memoryFinished();
            return;
        } else if (r.errors > 0) {
            m.insert(QStringLiteral("tone"), QStringLiteral("bad"));
            m.insert(QStringLiteral("value"), tr("Errors found"));
            m.insert(QStringLiteral("text"), r.errors == 1 ? tr("1 word came back wrong · %1").arg(installed)
                                                           : tr("%1 words came back wrong · %2").arg(number(r.errors), installed));
            m.insert(QStringLiteral("honest"), tr("Tested %1, what the system gave it").arg(tested));
        } else {
            m.insert(QStringLiteral("tone"), QStringLiteral("ok"));
            m.insert(QStringLiteral("value"), tr("Passed"));
            m.insert(QStringLiteral("text"), tr("%1 · %2 · %3").arg(installed, r.passes == 1 ? tr("1 pass") : tr("%1 passes").arg(r.passes), time));
            m.insert(QStringLiteral("honest"), tr("Tested %1, what the system gave it").arg(tested));
        }
        m_memory = m;
        emit changed();
        emit memoryFinished();
        RepairShop::instance()->recordTest(QStringLiteral("memory"), tr("Memory test"), keep(m));
    });
    std::atomic<bool> *stop = &m_memStop;
    std::atomic<int> *permille = &m_memPermille;
    w->setFuture(QtConcurrent::run([bytes, stop, permille] {
        return doctor::memtest::run(bytes, 1, *stop, [permille](double f) { permille->store(int(f * 1000)); });
    }));
}

void HardwareTests::stopMemory() { m_memStop = true; }

// ---- the keyboard and the screen ------------------------------------------------------------------

void HardwareTests::keyboardDone(const QStringList &missed, const QStringList &repeating, int keys)
{
    QStringList stuck = missed;
    for (const QString &k : repeating)
        if (!stuck.contains(k)) stuck << k;
    const int n = int(stuck.size());
    QStringList parts;
    if (missed.size() == 1) parts << tr("%1 misses presses").arg(missed.first());
    else if (missed.size() > 1) parts << tr("%1 miss presses").arg(list(missed));
    if (repeating.size() == 1) parts << tr("%1 repeats by itself").arg(repeating.first());
    else if (repeating.size() > 1) parts << tr("%1 repeat by themselves").arg(list(repeating));
    if (n == 0) parts << tr("Each of the %1 keys came once").arg(keys);
    m_keyboard = {{QStringLiteral("done"), true},
                  {QStringLiteral("tone"), n == 0 ? QStringLiteral("ok") : QStringLiteral("warn")},
                  {QStringLiteral("value"), n == 0 ? tr("All keys work") : n == 1 ? tr("1 key sticks") : tr("%1 keys stick").arg(n)},
                  {QStringLiteral("text"), parts.join(QStringLiteral(" · "))},
                  {QStringLiteral("stuck"), stuck}, {QStringLiteral("missed"), missed}, {QStringLiteral("repeating"), repeating},
                  {QStringLiteral("keys"), keys}};
    emit changed();
    RepairShop::instance()->recordTest(QStringLiteral("keyboard"), tr("Keyboard"), keep(m_keyboard));
}

void HardwareTests::screenDone(bool deadPixels, int width, int height)
{
    m_screen = {{QStringLiteral("done"), true},
                {QStringLiteral("tone"), deadPixels ? QStringLiteral("warn") : QStringLiteral("ok")},
                {QStringLiteral("value"), deadPixels ? tr("Dead pixels seen") : tr("No dead pixels")},
                {QStringLiteral("text"), tr("%1 × %2 · colours test").arg(width).arg(height)},
                {QStringLiteral("deadPixels"), deadPixels}, {QStringLiteral("width"), width}, {QStringLiteral("height"), height}};
    emit changed();
    RepairShop::instance()->recordTest(QStringLiteral("screen"), tr("Screen"), keep(m_screen));
}

// ---- speakers and the microphone -------------------------------------------------------------------

void HardwareTests::setStep(const QString &step)
{
    if (m_step == step) return;
    m_step = step;
    emit soundChanged();
}

void HardwareTests::stopSound()
{
    m_recordFor.stop();
    for (QProcess *p : {&m_record, &m_play})
        if (p->state() != QProcess::NotRunning) p->terminate();
    setStep(QString());
}

void HardwareTests::playSide(const QString &side)
{
    stopSound();
    for (QProcess *p : {&m_record, &m_play}) p->waitForFinished(300);
    const bool left = side != QLatin1String("right");
    setStep(left ? QStringLiteral("left") : QStringLiteral("right"));
    m_play.start(QStringLiteral("pw-play"), {QStringLiteral("--raw"), QStringLiteral("--rate"), QString::number(kRate), QStringLiteral("--channels"), QStringLiteral("2"),
                                             QStringLiteral("--channel-map"), QStringLiteral("FL,FR"), QStringLiteral("--format"), QStringLiteral("s16"),
                                             QStringLiteral("-P"), streamWords(QT_TRANSLATE_NOOP("HardwareTests", "Speaker test")), QStringLiteral("-")});
    m_play.write(tone(left));
    m_play.closeWriteChannel();
}

void HardwareTests::echo()
{
    stopSound();
    for (QProcess *p : {&m_record, &m_play}) p->waitForFinished(300);
    m_recorded.clear();
    m_bars.clear();
    m_heard = false;
    setStep(QStringLiteral("listening"));
    m_record.start(QStringLiteral("pw-record"), {QStringLiteral("--raw"), QStringLiteral("--rate"), QString::number(kRate), QStringLiteral("--channels"), QStringLiteral("1"),
                                                 QStringLiteral("--format"), QStringLiteral("s16"), QStringLiteral("-P"), streamWords(QT_TRANSLATE_NOOP("HardwareTests", "Microphone test")),
                                                 QStringLiteral("-")});
    // A microphone that needs a moment to start (a headset changing mode) gets it
    m_recordFor.start((kEchoSeconds + 3) * 1000);
}

void HardwareTests::takeMic()
{
    const QByteArray more = m_record.readAllStandardOutput();
    if (m_step != QLatin1String("listening")) return;
    m_recorded += more;
    const qsizetype whole = qsizetype(kRate) * 2 * kEchoSeconds, piece = whole / kBars / 2 * 2;
    bool grew = false;
    while (m_bars.size() < kBars && m_recorded.size() >= (m_bars.size() + 1) * piece) {
        const char *d = m_recorded.constData() + m_bars.size() * piece;
        double sum = 0;
        for (qsizetype i = 0; i + 1 < piece; i += 2) {
            const double v = qFromLittleEndian<qint16>(d + i) / 32768.0;
            sum += v * v;
        }
        // −50 dB is empty, −8 dB is full
        const double db = 10 * std::log10(sum / double(piece / 2) + 1e-10);
        m_bars << qBound(0.0, (db + 50) / 42, 1.0);
        grew = true;
    }
    if (grew) emit soundChanged();
    if (m_recorded.size() >= whole) {
        m_recorded.truncate(whole);
        playBack();
    }
}

void HardwareTests::playBack()
{
    m_recordFor.stop();
    if (m_record.state() != QProcess::NotRunning) m_record.terminate();
    for (const QVariant &b : std::as_const(m_bars)) m_heard = m_heard || b.toDouble() > 0.02;
    if (!m_heard) {
        m_recorded.clear();
        setStep(QString());
        emit soundChanged();
        return;
    }
    setStep(QStringLiteral("playing"));
    m_play.start(QStringLiteral("pw-play"), {QStringLiteral("--raw"), QStringLiteral("--rate"), QString::number(kRate), QStringLiteral("--channels"), QStringLiteral("1"),
                                             QStringLiteral("--format"), QStringLiteral("s16"), QStringLiteral("-P"), streamWords(QT_TRANSLATE_NOOP("HardwareTests", "Echo test")),
                                             QStringLiteral("-")});
    m_play.write(m_recorded);
    m_play.closeWriteChannel();
    m_recorded.fill('\0');
    m_recorded.clear();
}

void HardwareTests::soundDone(bool left, bool right, bool echoHeard)
{
    stopSound();
    const bool mic = echoHeard;
    const bool all = left && right && mic;
    QString value;
    if (all) value = tr("Both work");
    else if (left && right) value = tr("Speakers work, the mic doesn’t");
    else if (left || right) value = tr("One speaker is silent");   // (and the line under it says if the mic is too)
    else if (mic) value = tr("The speakers are silent");
    else value = tr("Neither works");
    QStringList parts;
    if (all) parts << tr("Left, right, echo test");
    if (!left) parts << tr("Left speaker silent");
    if (!right) parts << tr("Right speaker silent");
    if (!mic) parts << (m_heard ? tr("Echo not heard") : tr("The mic heard nothing"));
    m_sound = {{QStringLiteral("done"), true}, {QStringLiteral("tone"), all ? QStringLiteral("ok") : QStringLiteral("warn")},
               {QStringLiteral("value"), value}, {QStringLiteral("text"), parts.join(QStringLiteral(" · "))},
               {QStringLiteral("left"), left}, {QStringLiteral("right"), right}, {QStringLiteral("mic"), mic}};
    emit changed();
    RepairShop::instance()->recordTest(QStringLiteral("sound"), tr("Speakers, mic"), keep(m_sound));
}
