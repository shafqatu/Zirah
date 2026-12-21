#include "sound.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>
#include <cmath>

namespace earbuds
{
void Sound::run(const QString &program, const QStringList &args, std::function<void(int, const QByteArray &)> done)
{
    auto *p = new QProcess(this);
    p->setProcessChannelMode(QProcess::SeparateChannels);
    p->setStandardErrorFile(QProcess::nullDevice());
    const auto finished = std::make_shared<bool>(false);
    const auto end = [p, done, finished](int code) {
        if (std::exchange(*finished, true)) return;
        const QByteArray out = p->readAllStandardOutput();
        p->deleteLater();
        if (done) done(code, out);
    };
    connect(p, &QProcess::finished, this, [end](int code, QProcess::ExitStatus s) { end(s == QProcess::NormalExit ? code : -1); });
    connect(p, &QProcess::errorOccurred, this, [end](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) end(-1); });
    QTimer::singleShot(5000, p, &QProcess::kill);
    p->start(program, args);
}

// BlueZ's nodes are named after the address: bluez_output.AA_BB_CC_DD_EE_FF.1
bool Sound::isFrom(const QString &node, const QString &address)
{
    return node.startsWith(QLatin1String("bluez_output.")) && node.contains(QString(address).replace(QLatin1Char(':'), QLatin1Char('_')), Qt::CaseInsensitive);
}

void Sound::isHere(const QString &address, std::function<void(bool)> answer)
{
    run(QStringLiteral("wpctl"), {QStringLiteral("inspect"), QStringLiteral("@DEFAULT_AUDIO_SINK@")}, [address, answer](int code, const QByteArray &out) {
        static const QRegularExpression name(QStringLiteral("node\\.name\\s*=\\s*\"([^\"]*)\""));
        answer(code == 0 && isFrom(name.match(QString::fromUtf8(out)).captured(1), address));
    });
}

QList<Sound::Output> Sound::outputs(const QJsonArray &all, QString *current)
{
    QList<Output> l;
    for (const QJsonValue &v : all) {
        const QJsonObject o = v.toObject();
        const QString type = o.value(QLatin1String("type")).toString();
        if (type == QLatin1String("PipeWire:Interface:Metadata")) {
            for (const QJsonValue &m : o.value(QLatin1String("metadata")).toArray())
                if (m.toObject().value(QLatin1String("key")).toString() == QLatin1String("default.audio.sink") && current)
                    *current = m.toObject().value(QLatin1String("value")).toObject().value(QLatin1String("name")).toString();
            continue;
        }
        if (type != QLatin1String("PipeWire:Interface:Node")) continue;
        const QJsonObject p = o.value(QLatin1String("info")).toObject().value(QLatin1String("props")).toObject();
        if (p.value(QLatin1String("media.class")).toString() != QLatin1String("Audio/Sink")) continue;
        l << Output{o.value(QLatin1String("id")).toInt(), p.value(QLatin1String("node.name")).toString(), p.value(QLatin1String("priority.session")).toVariant().toDouble(), false};
    }
    std::stable_sort(l.begin(), l.end(), [](const Output &a, const Output &b) { return a.priority > b.priority; });
    return l;
}

void Sound::dump(std::function<void(const QList<Output> &, const QString &)> done)
{
    run(QStringLiteral("pw-dump"), {QStringLiteral("--no-colors")}, [done](int code, const QByteArray &out) {
        QString current;
        const QList<Output> l = code == 0 ? outputs(QJsonDocument::fromJson(out).array(), &current) : QList<Output>();
        done(l, current);
    });
}

void Sound::leave(const QString &address)
{
    dump([this, address](const QList<Output> &l, const QString &current) {
        if (!isFrom(current, address)) return;
        for (const Output &o : l) {
            if (o.name.startsWith(QLatin1String("bluez_output."))) continue;
            m_movedTo = o.name;
            run(QStringLiteral("wpctl"), {QStringLiteral("set-default"), QString::number(o.id)}, {});
            return;
        }
    });
}

void Sound::comeBack(const QString &address)
{
    dump([this, address](const QList<Output> &l, const QString &current) {
        if (m_movedTo.isEmpty() || current != m_movedTo) { m_movedTo.clear(); return; }
        m_movedTo.clear();
        for (const Output &o : l) if (isFrom(o.name, address)) { run(QStringLiteral("wpctl"), {QStringLiteral("set-default"), QString::number(o.id)}, {}); return; }
    });
}

void Sound::choose(const QString &address)
{
    m_movedTo.clear();
    dump([this, address](const QList<Output> &l, const QString &current) {
        if (isFrom(current, address)) return;
        for (const Output &o : l) if (isFrom(o.name, address)) { run(QStringLiteral("wpctl"), {QStringLiteral("set-default"), QString::number(o.id)}, {}); return; }
    });
}

static double volumeIn(const QByteArray &out)
{
    // "Volume: 0.55" or "Volume: 0.55 [MUTED]"
    static const QRegularExpression v(QStringLiteral("Volume:\\s*([0-9.]+)"));
    const auto m = v.match(QString::fromUtf8(out));
    return m.hasMatch() ? m.captured(1).toDouble() : -1;
}

void Sound::quieter(const QString &address)
{
    isHere(address, [this](bool here) {
        if (!here || m_loud >= 0) return;
        run(QStringLiteral("wpctl"), {QStringLiteral("get-volume"), QStringLiteral("@DEFAULT_AUDIO_SINK@")}, [this](int code, const QByteArray &out) {
            const double v = code == 0 ? volumeIn(out) : -1;
            if (v <= 0.05 || m_loud >= 0) return;
            m_loud = v;
            m_quiet = std::round(v * 35) / 100;
            run(QStringLiteral("wpctl"), {QStringLiteral("set-volume"), QStringLiteral("@DEFAULT_AUDIO_SINK@"), QString::number(m_quiet, 'f', 2)}, {});
        });
    });
}

void Sound::normal(const QString &address)
{
    const double loud = std::exchange(m_loud, -1), quiet = m_quiet;
    if (loud < 0) return;
    isHere(address, [this, loud, quiet](bool here) {
        if (!here) return;
        run(QStringLiteral("wpctl"), {QStringLiteral("get-volume"), QStringLiteral("@DEFAULT_AUDIO_SINK@")}, [this, loud, quiet](int code, const QByteArray &out) {
            // Changed by the person meanwhile: theirs stays
            if (code != 0 || std::abs(volumeIn(out) - quiet) > 0.08) return;
            run(QStringLiteral("wpctl"), {QStringLiteral("set-volume"), QStringLiteral("@DEFAULT_AUDIO_SINK@"), QString::number(loud, 'f', 2)}, {});
        });
    });
}

void Sound::reopen(const QString &address)
{
    dump([this, address](const QList<Output> &l, const QString &) {
        for (const Output &o : l) {
            if (!isFrom(o.name, address)) continue;
            const QString id = QString::number(o.id);
            run(QStringLiteral("pw-cli"), {QStringLiteral("send-command"), id, QStringLiteral("Suspend"), QStringLiteral("{}")}, {});
            return;                       // (the next sound opens it again)
        }
    });
}
}
