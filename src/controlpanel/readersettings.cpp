#include "readersettings.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

#include <array>

namespace {
QString configPath() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/reader.json"); }

// The defaults the shell uses too (src/shell/reader.cpp)
QVariantMap defaults()
{
    return QVariantMap{{"rate", 50}, {"pitch", 50}, {"key", "capslock"}, {"typing", "words"}, {"punctuation", "some"}, {"panel", true}};
}

// USB vendors of braille displays (BRLTTY's own list, the common ones)
const char *const kBrailleVendors[] = {"0f4e", "1c71", "0904", "0798", "0921", "1fe4", "045e", "0403", "c251", "6189"};
}   // namespace

ReaderSettings::ReaderSettings(QObject *parent) : QObject(parent)
{
    read();
    m_braille = findBraille();
    // Asked again every 2 s only while the page is open (watching): each ask
    // wakes the shell
    m_poll.setInterval(2000);
    connect(&m_poll, &QTimer::timeout, this, &ReaderSettings::askShell);
    askShell();
}

void ReaderSettings::setWatching(bool on)
{
    if (on == m_poll.isActive()) return;
    if (on) m_poll.start(); else m_poll.stop();
    emit watchingChanged();
}

bool ReaderSettings::installed() const
{
    // Pictures: ZIRAH_READER_SAMPLE=1 shows the page as with the add-on here
    return QFileInfo(QStringLiteral("/usr/libexec/zirah-orca")).isExecutable() || qEnvironmentVariableIsSet("ZIRAH_READER_SAMPLE");
}

void ReaderSettings::read()
{
    QVariantMap s = defaults();
    QFile f(configPath());
    if (f.open(QIODevice::ReadOnly)) {
        const QVariantMap mine = QJsonDocument::fromJson(f.readAll()).object().toVariantMap();
        for (auto it = mine.constBegin(); it != mine.constEnd(); ++it) s.insert(it.key(), it.value());
    }
    m_settings = s;
}

void ReaderSettings::refresh()
{
    read();
    m_braille = findBraille();
    askShell();
    emit changed();
}

void ReaderSettings::set(const QString &key, const QVariant &value)
{
    static const QStringList keys{"voice", "rate", "pitch", "key", "typing", "punctuation", "panel"};
    if (!keys.contains(key)) return;
    QVariant v = value;
    if (key == QLatin1String("rate") || key == QLatin1String("pitch")) v = qBound(0, value.toInt(), 100);
    if (key == QLatin1String("key") && v != QLatin1String("insert")) v = QStringLiteral("capslock");
    if (key == QLatin1String("typing") && !QStringList{"letters", "words", "both", "nothing"}.contains(v.toString())) return;
    if (key == QLatin1String("punctuation") && !QStringList{"none", "some", "most", "all"}.contains(v.toString())) return;
    if (key == QLatin1String("panel")) v = value.toBool();
    if (key == QLatin1String("voice")) {
        const QVariantMap in = value.toMap();
        QVariantMap out;
        for (const char *k : {"name", "lang", "dialect", "variant", "label"})
            if (in.contains(QLatin1String(k))) out.insert(QLatin1String(k), in.value(QLatin1String(k)).toString().left(120));
        v = out;
    }
    m_settings.insert(key, v);
    QDir().mkpath(QFileInfo(configPath()).absolutePath());
    QSaveFile f(configPath());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(QJsonObject::fromVariantMap(m_settings)).toJson());
        f.commit();
    }
    emit changed();
}

// The shell's reader (org.zirah.Shell.Reader on the session bus)
void ReaderSettings::askShell()
{
    if (qEnvironmentVariableIsSet("ZIRAH_READER_SAMPLE")) {
        if (m_state == QLatin1String("on")) return;
        m_state = QStringLiteral("on");
        m_voices.clear();
        for (const auto &v : {std::array<const char *, 4>{"English (Great Britain)", "en", "GB", ""}, {"English (Great Britain)", "en", "GB", "female2"},
                              {"English (America)", "en", "US", ""}, {"German", "de", "", ""}, {"French (France)", "fr", "FR", ""}}) {
            QVariantMap m{{"name", v[0]}, {"lang", v[1]}, {"dialect", v[2]}, {"variant", v[3]}};
            m.insert(QStringLiteral("label"), voiceLabel(m));
            m_voices << m;
        }
        emit voicesChanged();
        emit changed();
        return;
    }
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell/Reader"),
                                                    QStringLiteral("org.zirah.Shell.Reader"), QStringLiteral("State"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, 3000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        QDBusPendingReply<QString> r = *w;
        const QJsonObject o = r.isError() ? QJsonObject{{"state", "off"}} : QJsonDocument::fromJson(r.value().toUtf8()).object();
        const QString st = o.value(QLatin1String("state")).toString(QStringLiteral("off")), er = o.value(QLatin1String("error")).toString();
        const int pc = o.value(QLatin1String("progress")).toInt();
        if (st == m_state && er == m_error && pc == m_progress) return;
        const bool cameOn = st == QLatin1String("on") && m_state != QLatin1String("on");
        m_state = st; m_error = er; m_progress = pc;
        emit changed();
        if (cameOn && m_voices.isEmpty()) loadVoices();
    });
}

QString ReaderSettings::voiceLabel(const QVariantMap &voice) const
{
    const QString name = voice.value(QStringLiteral("name")).toString();
    if (name.isEmpty()) return tr("The language’s own voice");
    QString l = name;
    l.replace(QLatin1String("(Great Britain)"), QLatin1String("(UK)")).replace(QLatin1String("(America)"), QLatin1String("(US)"));
    const QString variant = voice.value(QStringLiteral("variant")).toString();
    if (!variant.isEmpty() && variant != QLatin1String("none")) {
        QString v = variant;
        v.remove(QRegularExpression(QStringLiteral("[0-9]+$")));
        l += QStringLiteral(" · ") + v.toLower();
    }
    return l;
}

// speech-dispatcher's voices for eSpeak NG, through its Python client (in the add-on)
void ReaderSettings::loadVoices()
{
    if (!installed() || m_voiceProc) return;
    m_voiceProc = new QProcess(this);
    connect(m_voiceProc, &QProcess::finished, this, [this] {
        const QJsonArray list = QJsonDocument::fromJson(m_voiceProc->readAllStandardOutput()).array();
        m_voiceProc->deleteLater();
        m_voiceProc = nullptr;
        const QString mine = QLocale().name().replace(QLatin1Char('_'), QLatin1Char('-'));
        const QString myLang = mine.section(QLatin1Char('-'), 0, 0);
        QVariantList first, rest;
        for (const QJsonValue &v : list) {
            const QJsonArray a = v.toArray();
            if (a.size() < 2) continue;
            const QString lang = a.at(1).toString();
            QVariantMap voice{{"name", a.at(0).toString()}, {"lang", lang.section(QLatin1Char('-'), 0, 0)}, {"dialect", lang.section(QLatin1Char('-'), 1)},
                              {"variant", a.size() > 2 ? a.at(2).toString() : QString()}};
            voice.insert(QStringLiteral("label"), voiceLabel(voice));
            const bool near = lang.compare(mine, Qt::CaseInsensitive) == 0 || lang.startsWith(myLang + QLatin1Char('-'), Qt::CaseInsensitive)
                              || lang.compare(myLang, Qt::CaseInsensitive) == 0 || lang.startsWith(QLatin1String("en"), Qt::CaseInsensitive);
            (near ? first : rest) << voice;
        }
        auto byLabel = [](const QVariant &a, const QVariant &b) { return a.toMap().value(QStringLiteral("label")).toString() < b.toMap().value(QStringLiteral("label")).toString(); };
        std::sort(first.begin(), first.end(), byLabel);
        std::sort(rest.begin(), rest.end(), byLabel);
        m_voices = first + rest;
        emit voicesChanged();
    });
    QProcess::execute(QStringLiteral("/usr/libexec/zirah-speechd"), {});
    m_voiceProc->start(QStringLiteral("python3"), {QStringLiteral("-I"), QStringLiteral("-c"),
        QStringLiteral("import json, speechd\n"
                       "c = speechd.SSIPClient('zirah-control-panel')\n"
                       "c.set_output_module('espeak-ng')\n"
                       "print(json.dumps([list(v) for v in c.list_synthesis_voices()]))\n"
                       "c.close()\n")});
}

// The sample, said with the settings Orca will use (the same mapping as Orca's
// speech-dispatcher driver)
void ReaderSettings::playSample(const QString &text, const QString &english)
{
    if (!installed()) return;
    if (m_sample) { m_sample->kill(); return; }
    const int orcaRate = qMin(99, m_settings.value(QStringLiteral("rate")).toInt() * 99 / 100);
    const double pitch = qMin(9.0, m_settings.value(QStringLiteral("pitch")).toInt() / 10.0);
    QStringList args{QStringLiteral("-w"), QStringLiteral("-o"), QStringLiteral("espeak-ng"),
                     QStringLiteral("-r"), QString::number(2 * orcaRate - 98), QStringLiteral("-p"), QString::number(int(20 * pitch - 90))};
    const QVariantMap voice = m_settings.value(QStringLiteral("voice")).toMap();
    QString said = text;
    if (!voice.value(QStringLiteral("lang")).toString().isEmpty()) {
        const QString d = voice.value(QStringLiteral("dialect")).toString();
        args << QStringLiteral("-l") << voice.value(QStringLiteral("lang")).toString() + (d.isEmpty() ? QString() : QLatin1Char('-') + d);
    } else {
        // No voice picked: the sample is in Zirah's language, so say it in that
        // language's voice; eSpeak NG has Urdu, but nothing for Pashto (then English)
        const QString ui = qEnvironmentVariable("LANGUAGE").section(u':', 0, 0).section(u'_', 0, 0);
        if (ui == QLatin1String("ur")) args << QStringLiteral("-l") << QStringLiteral("ur");
        else if (ui == QLatin1String("ps") && !english.isEmpty()) said = english;
    }
    if (!voice.value(QStringLiteral("name")).toString().isEmpty()) args << QStringLiteral("-y") << voice.value(QStringLiteral("name")).toString();
    args << QStringLiteral("--") << said.left(300);
    m_sample = new QProcess(this);
    connect(m_sample, &QProcess::finished, this, [this] { m_sample->deleteLater(); m_sample = nullptr; m_playing = false; emit playingChanged(); });
    connect(m_sample, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        m_sample->deleteLater(); m_sample = nullptr; m_playing = false; emit playingChanged();
    });
    m_playing = true;
    emit playingChanged();
    // speech-dispatcher with the add-on's settings first (the add-on's zirah-speechd)
    QProcess::execute(QStringLiteral("/usr/libexec/zirah-speechd"), {});
    m_sample->start(QStringLiteral("spd-say"), args);
}

QString ReaderSettings::findBraille() const
{
    const QDir usb(QStringLiteral("/sys/bus/usb/devices"));
    for (const QString &d : usb.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        QFile f(usb.filePath(d + QStringLiteral("/idVendor")));
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QByteArray v = f.readAll().trimmed();
        for (const char *b : kBrailleVendors) {
            if (v != b) continue;
            // FTDI and Microsoft's IDs are shared with other things: only by name
            QFile p(usb.filePath(d + QStringLiteral("/product")));
            const QString product = p.open(QIODevice::ReadOnly) ? QString::fromUtf8(p.readAll()).trimmed() : QString();
            if ((v == "0403" || v == "045e") && !product.contains(QLatin1String("raille"), Qt::CaseInsensitive)) continue;
            return product.isEmpty() ? tr("A braille display") : product;
        }
    }
    return {};
}
