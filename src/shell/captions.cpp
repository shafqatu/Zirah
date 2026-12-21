#include "captions.h"
#include "pwwatch.h"
#include "shell.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSaveFile>
#include <QStandardPaths>

namespace {

const char *kListener = "/usr/libexec/zirah/zirah-captions-listen";
const char *kModels = "/var/lib/zirah-captions";
const char *kList = "/usr/share/zirah/captions/models.json";

QString settingsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/captions.json");
}

// id → bytes, from the list that ships in /usr
QHash<QString, qint64> modelSizes()
{
    static QHash<QString, qint64> sizes;
    if (sizes.isEmpty()) {
        QFile f(QString::fromLatin1(kList));
        if (f.open(QIODevice::ReadOnly))
            for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("models")).toArray())
                sizes.insert(v.toObject().value(QLatin1String("id")).toString(), qint64(v.toObject().value(QLatin1String("bytes")).toDouble()));
    }
    return sizes;
}

void runThen(QObject *ctx, const QString &program, const QStringList &args, std::function<void(const QByteArray &)> then = {})
{
    auto *p = new QProcess(ctx);
    QObject::connect(p, &QProcess::finished, ctx, [p, then] {
        p->deleteLater();
        if (then) then(p->readAllStandardOutput());
    });
    p->start(program, args);
}

}   // namespace

LiveCaptions::LiveCaptions(QObject *parent) : QObject(parent)
{
    readSettings();
    m_watch = new QFileSystemWatcher(this);
    const QString dir = QFileInfo(settingsPath()).absolutePath();
    QDir().mkpath(dir);
    m_watch->addPath(dir);
    connect(m_watch, &QFileSystemWatcher::directoryChanged, this, [this] {
        const QString source = m_source, model = m_model;
        readSettings();
        if (m_listener && (source != m_source || model != m_model)) { stop(); start(); }
        emit changed();
    });

    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &LiveCaptions::start);
    // Waiting for the model (Control Panel is downloading it)
    m_modelCheck.setInterval(3000);
    connect(&m_modelCheck, &QTimer::timeout, this, [this] {
        if (!m_on) { m_modelCheck.stop(); return; }
        if (modelPresent(model())) { m_modelCheck.stop(); start(); }
    });
    m_fade.setSingleShot(true);
    m_fade.setInterval(12000);
    connect(&m_fade, &QTimer::timeout, this, [this] {
        m_previous.clear();
        m_current.clear();
        emit textChanged();
    });
    // Mono sound follows the output in use (headphones plugged in…): told by
    // the shell's PipeWire watch when outputs change, else looked at every 5 s
    m_monoCheck.setInterval(5000);
    connect(&m_monoCheck, &QTimer::timeout, this, &LiveCaptions::applyMono);
    connect(PipeWireWatch::instance(), &PipeWireWatch::changed, this, [this] { if (m_mono) applyMono(); });
    connect(PipeWireWatch::instance(), &PipeWireWatch::liveChanged, this, [this] {
        if (m_mono && !PipeWireWatch::instance()->live()) m_monoCheck.start(); else m_monoCheck.stop();
    });

    // Pictures of the shell (main.cpp's ZIRAH_SHELL_PICTURE): the board's
    // call, with no engine; ZIRAH_SHELL_PICTURE_CAPTIONS=mic|model|error for the others
    if (!qEnvironmentVariableIsEmpty("ZIRAH_SHELL_PICTURE") && !qEnvironmentVariableIsEmpty("ZIRAH_SHELL_PICTURE_CAPTIONS")) {
        const QString kind = qEnvironmentVariable("ZIRAH_SHELL_PICTURE_CAPTIONS");
        m_on = true;
        m_ready = true;
        m_picture = kind == QLatin1String("model") ? QStringLiteral("needs-model") : QStringLiteral("listening");
        if (kind == QLatin1String("mic")) m_source = QStringLiteral("mic");
        if (kind == QLatin1String("error")) { m_error = tr("The speech engine stopped."); m_picture = QStringLiteral("error"); }
        m_app = QStringLiteral("Huddle Meet");
        m_previous = QStringLiteral("…so the slides are nearly done.");
        m_current = QStringLiteral("We could move the review to Thursday, if that works for everyone");
        return;
    }
    if (ShellController *shell = ShellController::instance())
        connect(shell, &ShellController::settingsChanged, this, &LiveCaptions::followPrefs);
    QTimer::singleShot(0, this, &LiveCaptions::followPrefs);
}

LiveCaptions::~LiveCaptions()
{
    stop();
}

QString LiveCaptions::state() const
{
    if (!m_on) return QStringLiteral("off");
    if (!m_picture.isEmpty()) return m_picture;
    if (!modelPresent(model())) return QStringLiteral("needs-model");
    if (!m_error.isEmpty()) return QStringLiteral("error");
    return m_ready ? QStringLiteral("listening") : QStringLiteral("starting");
}

QString LiveCaptions::language() const
{
    QString lang;
    if (ShellController *shell = ShellController::instance())
        lang = shell->prefs().value(QStringLiteral("region.languages")).toString().section(QLatin1Char(':'), 0, 0);
    if (lang.isEmpty()) lang = QLocale::system().name();
    return lang.section(QLatin1Char('_'), 0, 0).toLower();
}

QString LiveCaptions::model() const
{
    if (!m_model.isEmpty() && modelSizes().contains(m_model)) return m_model;
    const bool english = language() == QLatin1String("en");
    const QString base = english ? QStringLiteral("base.en") : QStringLiteral("base");
    const QString tiny = english ? QStringLiteral("tiny.en") : QStringLiteral("tiny");
    if (modelPresent(base)) return base;
    if (modelPresent(tiny)) return tiny;
    return base;
}

bool LiveCaptions::modelPresent(const QString &id) const
{
    const qint64 want = modelSizes().value(id, -1);
    return want > 0 && QFileInfo(QStringLiteral("%1/ggml-%2.bin").arg(QString::fromLatin1(kModels), id)).size() == want;
}

void LiveCaptions::readSettings()
{
    QFile f(settingsPath());
    QJsonObject o;
    if (f.open(QIODevice::ReadOnly)) o = QJsonDocument::fromJson(f.readAll()).object();
    const QString source = o.value(QLatin1String("source")).toString();
    m_source = source == QLatin1String("mic") ? source : QStringLiteral("output");
    m_model = o.value(QLatin1String("model")).toString();
    const QString size = o.value(QLatin1String("size")).toString();
    m_size = (size == QLatin1String("S") || size == QLatin1String("L")) ? size : QStringLiteral("M");
    const QJsonObject bar = o.value(QLatin1String("bar")).toObject();
    m_bar = QVariantMap{{"x", bar.value(QLatin1String("x")).toInt(-1)}, {"y", bar.value(QLatin1String("y")).toInt(96)},
                        {"w", qBound(420, bar.value(QLatin1String("w")).toInt(700), 1400)}};
}

void LiveCaptions::writeSettings()
{
    QFile in(settingsPath());
    QJsonObject o;
    if (in.open(QIODevice::ReadOnly)) o = QJsonDocument::fromJson(in.readAll()).object();
    in.close();
    o.insert(QStringLiteral("source"), m_source);
    o.insert(QStringLiteral("size"), m_size);
    o.insert(QStringLiteral("bar"), QJsonObject::fromVariantMap(m_bar));
    QSaveFile f(settingsPath());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    f.commit();
}

void LiveCaptions::followPrefs()
{
    ShellController *shell = ShellController::instance();
    if (!shell) return;
    const QVariantMap prefs = shell->prefs();
    const bool on = prefs.value(QStringLiteral("a11y.captions")).toBool();
    const bool mono = prefs.value(QStringLiteral("a11y.mono")).toBool();
    if (mono != m_mono) {
        m_mono = mono;
        if (m_mono && !PipeWireWatch::instance()->live()) m_monoCheck.start(); else m_monoCheck.stop();
        applyMono();
    }
    if (on == m_on) return;
    m_on = on;
    m_tries = 0;
    if (m_on) start(); else stop();
    emit changed();
}

void LiveCaptions::start()
{
    if (!m_on || m_listener) return;
    m_error.clear();
    m_ready = false;
    if (!modelPresent(model())) {
        m_modelCheck.start();
        emit changed();
        return;
    }
    m_listener = new QProcess(this);
    m_listener->setProcessChannelMode(QProcess::SeparateChannels);
    // (setgid: it asks the kernel itself to be ended with the desktop, src/captions/listen.cpp)
    connect(m_listener, &QProcess::readyReadStandardOutput, this, &LiveCaptions::readListener);
    connect(m_listener, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
        QProcess *p = m_listener;
        m_listener = nullptr;
        if (p) {
            const QByteArray err = p->readAllStandardError().trimmed();
            if (!err.isEmpty()) qWarning("zirah-shell: captions: %s", err.constData());
            p->deleteLater();
        }
        m_ready = false;
        if (!m_on) { emit changed(); return; }
        // Gone while still on: say why, and try again a few times
        if (m_error.isEmpty()) m_error = tr("Captions stopped (%1).").arg(code);
        if (++m_tries <= 3) m_retry.start(3000 * m_tries);
        emit changed();
    });
    const QString lang = model().endsWith(QLatin1String(".en")) ? QStringLiteral("en") : language();
    m_listener->start(QString::fromLatin1(kListener),
                      {QStringLiteral("--source"), m_source, QStringLiteral("--model"), model(), QStringLiteral("--language"), lang});
    emit changed();
}

void LiveCaptions::stop()
{
    m_retry.stop();
    m_modelCheck.stop();
    if (m_listener) {
        QProcess *p = m_listener;
        m_listener = nullptr;
        p->disconnect(this);
        p->terminate();
        if (!p->waitForFinished(1500)) p->kill();
        p->deleteLater();
    }
    m_ready = false;
    m_app.clear();
    if (!m_previous.isEmpty() || !m_current.isEmpty()) {
        m_previous.clear();
        m_current.clear();
        emit textChanged();
    }
}

void LiveCaptions::readListener()
{
    if (!m_listener) return;
    m_pending += m_listener->readAllStandardOutput();
    bool text = false, other = false;
    int nl;
    while ((nl = m_pending.indexOf('\n')) >= 0) {
        const QJsonObject o = QJsonDocument::fromJson(m_pending.left(nl)).object();
        m_pending.remove(0, nl + 1);
        if (o.contains(QLatin1String("ready"))) { m_ready = true; m_tries = 0; m_error.clear(); other = true; }
        if (o.contains(QLatin1String("error"))) { m_error = o.value(QLatin1String("error")).toString(); other = true; }
        if (o.contains(QLatin1String("app"))) { m_app = o.value(QLatin1String("app")).toString(); other = true; }
        if (o.contains(QLatin1String("text"))) {
            const QString t = o.value(QLatin1String("text")).toString();
            if (o.value(QLatin1String("final")).toBool()) { m_previous = t; m_current.clear(); }
            else m_current = t;
            text = true;
        }
    }
    if (other) emit changed();
    if (text) { m_fade.start(); emit textChanged(); }
}

void LiveCaptions::setSource(const QString &source)
{
    const QString s = source == QLatin1String("mic") ? source : QStringLiteral("output");
    if (s == m_source) return;
    m_source = s;
    writeSettings();
    if (m_listener) { stop(); start(); }
    emit changed();
}

void LiveCaptions::cycleSize()
{
    m_size = m_size == QLatin1String("S") ? QStringLiteral("M") : m_size == QLatin1String("M") ? QStringLiteral("L") : QStringLiteral("S");
    writeSettings();
    emit changed();
}

void LiveCaptions::setBar(int x, int y, int w)
{
    m_bar = QVariantMap{{"x", x}, {"y", qMax(0, y)}, {"w", qBound(420, w, 1400)}};
    writeSettings();
    emit changed();
}

void LiveCaptions::turnOff()
{
    if (ShellController *shell = ShellController::instance()) shell->setPref(QStringLiteral("a11y.captions"), false);
}

void LiveCaptions::retry()
{
    m_tries = 0;
    stop();
    start();
}

void LiveCaptions::openSettings()
{
    if (ShellController *shell = ShellController::instance()) shell->openSettingsPage(QStringLiteral("accessibility/hearing"));
}

// Mono sound: the output in use is given one channel (PipeWire mixes every
// app's sound down to it) and plays it on both sides; off gives it back its
// own channels. Checked again every few seconds while on, since a new output
// (headphones, HDMI) comes with its own channels.
void LiveCaptions::applyMono()
{
    const bool want = m_mono;
    if (!want && m_monoSink.isEmpty()) return;   // never changed anything
    const auto handle = [this, want](const QJsonArray &all) {
        QString sinkName;
        for (const QJsonValue &v : all) {
            const QJsonObject o = v.toObject();
            if (o.value(QLatin1String("type")).toString() != QLatin1String("PipeWire:Interface:Metadata")) continue;
            if (o.value(QLatin1String("props")).toObject().value(QLatin1String("metadata.name")).toString() != QLatin1String("default")) continue;
            for (const QJsonValue &m : o.value(QLatin1String("metadata")).toArray()) {
                const QJsonObject e = m.toObject();
                if (e.value(QLatin1String("key")).toString() == QLatin1String("default.audio.sink"))
                    sinkName = e.value(QLatin1String("value")).toObject().value(QLatin1String("name")).toString();
            }
        }
        for (const QJsonValue &v : all) {
            const QJsonObject o = v.toObject();
            const QJsonObject props = o.value(QLatin1String("info")).toObject().value(QLatin1String("props")).toObject();
            if (props.value(QLatin1String("media.class")).toString() != QLatin1String("Audio/Sink")) continue;
            const QString name = props.value(QLatin1String("node.name")).toString();
            if (want ? name != sinkName : name != m_monoSink) continue;
            const int id = o.value(QLatin1String("id")).toInt();
            const QString key = name + QLatin1Char('#') + QString::number(id);
            if (want && key == m_monoSinkKey) return;   // done already
            QStringList position;
            int channels = 1;
            if (want) {
                position << QStringLiteral("\"MONO\"");
            } else {
                channels = qMax(1, props.value(QLatin1String("audio.channels")).toInt(2));
                for (const QString &p : props.value(QLatin1String("audio.position")).toString().split(QLatin1Char(','), Qt::SkipEmptyParts))
                    position << QLatin1Char('"') + p.trimmed() + QLatin1Char('"');
                if (position.size() != channels) { position = {QStringLiteral("\"FL\""), QStringLiteral("\"FR\"")}; channels = 2; }
            }
            const int rate = props.value(QLatin1String("audio.rate")).toInt(48000);
            const QString config = QStringLiteral("{ \"direction\": \"Input\", \"mode\": \"dsp\", \"monitor\": true, \"format\": "
                                                  "{ \"mediaType\": \"audio\", \"mediaSubtype\": \"raw\", \"format\": \"F32P\", "
                                                  "\"rate\": %1, \"channels\": %2, \"position\": [ %3 ] } }")
                                       .arg(rate).arg(channels).arg(position.join(QStringLiteral(", ")));
            runThen(this, QStringLiteral("pw-cli"), {QStringLiteral("set-param"), QString::number(id), QStringLiteral("PortConfig"), config});
            if (want) { m_monoSink = name; m_monoSinkKey = key; }
            else { m_monoSink.clear(); m_monoSinkKey.clear(); }
            return;
        }
    };
    // The shell's PipeWire watch already knows the outputs (no pw-dump to start)
    if (PipeWireWatch::instance()->live()) { handle(PipeWireWatch::instance()->objects()); return; }
    runThen(this, QStringLiteral("pw-dump"), {}, [handle](const QByteArray &out) { handle(QJsonDocument::fromJson(out).array()); });
}
