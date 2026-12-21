#include "app.h"
#include "imageversion.h"

#include "basics.h"
#include "editor.h"
#include "library.h"
#include "player.h"
#include "recorder.h"
#include "sources.h"

#include <QDateTime>
#include <cmath>

namespace Rec
{
QByteArray samplePeaks(double seconds, unsigned seed, double loudness)
{
    // Talk in bursts of a few seconds with short pauses between, each burst
    // made of louder and quieter syllables; a faint hiss under it all
    const int pairs = int(seconds / kPeakSeconds);
    QByteArray out(pairs * 2, 0);
    quint32 s = seed * 2654435761u + 1;
    auto rnd = [&s] {
        s = s * 1664525u + 1013904223u;
        return double(s >> 8) / double(1 << 24);
    };
    double nextChange = 0, nextSyllable = 0, syllableStart = 0, syllableLen = 0.2, syllableLevel = 0.5;
    bool talking = false;
    double level = 0.5;
    for (int i = 0; i < pairs; ++i) {
        const double t = i * kPeakSeconds;
        if (t >= nextChange) {
            talking = !talking;
            nextChange = t + (talking ? 1.5 + rnd() * 4.5 : 0.5 + rnd() * 1.8);
            level = 0.25 + rnd() * 0.6;
        }
        if (t >= nextSyllable) {
            syllableStart = t;
            syllableLen = 0.14 + rnd() * 0.16;
            syllableLevel = 0.2 + rnd() * 0.8;
            nextSyllable = t + syllableLen;
        }
        const double x = (t - syllableStart) / syllableLen;
        const double shape = std::pow(std::sin(M_PI * std::clamp(x, 0.0, 1.0)), 1.5);
        // Over minutes: louder and quieter people, and a few quiet minutes
        const double slow = seconds > 120 ? std::clamp(0.35 + 0.65 * std::sin(t / 47.0 + seed) * std::sin(t / 13.0 + 2 * seed), 0.12, 1.0) : 1.0;
        double a = talking ? level * syllableLevel * shape * slow * (0.6 + 0.4 * rnd()) : 0.0;
        a = std::max(a * a * 1.4, 0.0006 + 0.0008 * rnd());   // linear: speech peaks are mostly well under full scale
        a = std::min(1.0, a * loudness);
        out[2 * i] = char(peakByte(float(-a * (0.8 + 0.2 * rnd()))));
        out[2 * i + 1] = char(peakByte(float(a)));
    }
    return out;
}

RecorderApp::RecorderApp(QObject *parent) : QObject(parent), m_editor(new EditorSession(this))
{
}

RecorderApp *RecorderApp::instance()
{
    static RecorderApp *one = new RecorderApp;
    return one;
}

RecorderApp *RecorderApp::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(instance(), QJSEngine::CppOwnership);
    return instance();
}

QString RecorderApp::version() const
{
    return zirahImageVersion();
}

QString RecorderApp::minutes(double seconds) const
{
    const qint64 t = qint64(std::max(0.0, seconds));
    return t >= 3600 ? QStringLiteral("%1:%2:%3").arg(t / 3600).arg((t / 60) % 60, 2, 10, QLatin1Char('0')).arg(t % 60, 2, 10, QLatin1Char('0'))
                     : QStringLiteral("%1:%2").arg(t / 60).arg(t % 60, 2, 10, QLatin1Char('0'));
}

QString RecorderApp::clock(double seconds) const
{
    const qint64 tenths = qint64(std::max(0.0, seconds) * 10);
    return minutes(double(tenths / 10)) + QStringLiteral(".%1").arg(tenths % 10);
}

QStringList RecorderApp::steps()
{
    return {QStringLiteral("Recording"), QStringLiteral("Paused"), QStringLiteral("Sources"), QStringLiteral("Quality & space"),
            QStringLiteral("Edit"), QStringLiteral("Noise"), QStringLiteral("Details & share"), QStringLiteral("Computer sound")};
}

void RecorderApp::setUpDemo(const QString &givenStep)
{
    // File-name spellings of the steps ("Quality-space") work too
    QString step = givenStep;
    for (const QString &s : steps()) {
        QString plain = s;
        plain.replace(QLatin1String(" & "), QLatin1String("-")).replace(u' ', u'-');
        if (givenStep.compare(plain, Qt::CaseInsensitive) == 0 || givenStep.compare(s, Qt::CaseInsensitive) == 0) step = s;
    }
    m_demo.insert(QStringLiteral("step"), step);

    // The list, as the board shows it
    const QDateTime now = QDateTime::currentDateTime();
    struct Row { const char *name; double duration; qint64 size; const char *preset; int markers; int daysAgo; double loud; };
    const Row rows[] = {
        {"Team call, 3 Dec", 872, 1900000, "voice", 2, 0, 1.0},     {"Guitar idea", 185, 2200000, "music", 0, 0, 1.6},
        {"Shopping list", 41, 41000, "voice", 0, 0, 0.9},           {"Lecture: Chemistry 2", 3130, 6600000, "voice", 6, 1, 0.8},
        {"Interview with Ana", 1904, 4000000, "voice", 4, 1, 0.9},  {"Piano practice", 740, 96000000, "lossless", 0, 4, 1.5},
        {"Voice note", 18, 12000, "smallest", 0, 5, 0.9}};
    QList<Entry> entries;
    QList<QByteArray> peaks;
    int i = 0;
    for (const Row &r : rows) {
        Entry e;
        e.name = QString::fromUtf8(r.name);
        e.fileName = e.name + (QLatin1String(r.preset) == QLatin1String("lossless") ? QStringLiteral(".flac") : QStringLiteral(".opus"));
        e.path = recordingsFolder() + u'/' + e.fileName;
        e.duration = r.duration;
        e.size = r.size;
        e.preset = QString::fromLatin1(r.preset);
        e.codec = e.preset == QLatin1String("lossless") ? QStringLiteral("flac") : QStringLiteral("opus");
        e.channels = e.preset == QLatin1String("music") || e.preset == QLatin1String("lossless") ? 2 : 1;
        e.recorded = now.addDays(-r.daysAgo).addSecs(-3600 * i);
        for (int m = 0; m < r.markers; ++m) e.markers << Marker{tr("Marker %1").arg(m + 1), r.duration * (m + 1) / (r.markers + 1)};
        entries << e;
        peaks << samplePeaks(std::min(r.duration, 900.0), unsigned(i + 3), r.loud);
        ++i;
    }
    const Markers callMarkers = {{tr("Dates agreed"), 42}, {tr("Sam's question"), 190}, {tr("Budget"), 595}};
    entries[0].markers = callMarkers;
    const QVariantMap callTags = {{"title", tr("Team call, 3 Dec")}, {"artist", QStringLiteral("Alex")}, {"album", tr("Recordings")},
                       {"comment", tr("Dates for the trip, who brings what")}};
    entries[0].tags = callTags;
    if (step == QLatin1String("Recording") || step == QLatin1String("Paused")) {
        entries.removeFirst();
        peaks.removeFirst();
    }
    Recordings::instance()->setDemo(entries, peaks);

    // The sources, with levels
    Sources::instance()->setDemo(
        {QVariantMap{{"name", "builtin"}, {"label", tr("Built-in microphone")}, {"detail", tr("Laptop · mono")}, {"kind", "mic"}, {"channels", 1}, {"bits", 16}, {"isDefault", true}},
         QVariantMap{{"name", "usb"}, {"label", tr("USB microphone")}, {"detail", tr("Podcast mic · 48 kHz")}, {"kind", "usb"}, {"channels", 1}, {"bits", 24}, {"isDefault", false}},
         QVariantMap{{"name", "headset"}, {"label", tr("Headset microphone")}, {"detail", tr("Bluetooth · lower quality while in use")}, {"kind", "bluetooth"}, {"channels", 1}, {"bits", 16}, {"isDefault", false}}},
        {{"builtin", -14.0}, {"usb", -90.0}, {"headset", -90.0}, {"computer", -30.0}});

    Recorder *rec = Recorder::instance();
    const QByteArray live = samplePeaks(872.6, 11, 1.1);
    const Markers liveMarkers = {{tr("Dates agreed"), 872.6 - 26.5}, {tr("Sam's question"), 872.6 - 17.0}};
    if (step == QLatin1String("Recording")) rec->setDemo(QStringLiteral("recording"), 872.6, 1900000, liveMarkers, live, {-11.0});
    else if (step == QLatin1String("Paused")) rec->setDemo(QStringLiteral("paused"), 872.0, 1900000, liveMarkers, live, {-90.0});
    else rec->setDemo(QStringLiteral("idle"), 0, 0, {}, {}, {-11.0});
    // Ready: the meter shows what the microphone hears, nothing kept
    if (step != QLatin1String("Recording") && step != QLatin1String("Paused")) rec->setListening(true);

    // The open recording for the editing steps
    const QByteArray callPeaks = samplePeaks(872, 3, 1.0);
    m_editor->setDemo(tr("Team call, 3 Dec"), 872, callPeaks, callMarkers, callTags, tr("Opus · mono · 24 kbit/s"), 1900000);
    if (step == QLatin1String("Edit")) m_editor->select(26, 740);
    if (step == QLatin1String("Noise")) {
        // Before: the window as recorded; after: the hiss gone
        // Ten seconds from 2.2 s, with a stretch of hiss at 3.0–3.7 s
        QByteArray before = samplePeaks(10, 41, 1.2);
        for (int k = int(0.8 / kPeakSeconds); k < int(1.5 / kPeakSeconds); ++k) {
            before[2 * k] = char(peakByte(-0.004f));
            before[2 * k + 1] = char(peakByte(0.004f));
        }
        for (int k = 0; k < before.size() / 2; ++k) {
            // The hiss under everything
            const float hiss = 0.003f + 0.002f * float((k * 37) % 11) / 11.0f;
            if (std::abs(peakValue(qint8(before[2 * k + 1]))) < hiss) {
                before[2 * k] = char(peakByte(-hiss));
                before[2 * k + 1] = char(peakByte(hiss));
            }
        }
        QByteArray after = before;
        for (int k = 0; k < after.size() / 2; ++k) {
            const auto lo = qint8(after[2 * k]), hi = qint8(after[2 * k + 1]);
            const bool quiet = std::max(std::abs(int(lo)), std::abs(int(hi))) < 12;
            after[2 * k] = char(quiet ? qint8(lo / 6) : lo);
            after[2 * k + 1] = char(quiet ? qint8(hi / 6) : hi);
        }
        m_editor->setDemoPreview(before, after, 2.2, 3.0, 3.7, {-41, -63, -16, -16});
    }
    Player::instance()->setDemo(m_editor->path(), 314.2, 872);
    Player::instance()->setMarkers(markersToVariant(callMarkers));
    if (step == QLatin1String("Details & share")) Player::instance()->setSkipSilence(true);
    if (step == QLatin1String("Computer sound")) m_demo.insert(QStringLiteral("consent"), true);
}
}
