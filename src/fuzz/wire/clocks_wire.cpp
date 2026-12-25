// fuzz-clocks-wire: what any local app can send to zirah-clocks-agent's socket
// (src/clocks/common/clockswire.h). The bytes go into the real
// clocks::takeFrames, whole and in pieces (the agent has no guard before it:
// agent.cpp, onConnection()); then each request's alarm goes through what
// Agent::handle() does with it that is pure arithmetic (clockscore.h):
// Alarm::fromJson, onceDate for a one-off, nextRing (saveAlarm, skipNext and
// state()), daysWords, soundName and soundFile, and toJson. The rest of
// handle() writes the agent's files, plays sounds and talks to the wake helper,
// so it isn't run. The reply goes through clocks::frame and back.
//
// The time zone (TZ) is one of a few with odd summer-time rules, picked by the
// input; "now" is the request's own "now" (ms) when it has one, so the
// fuzzer can land on a transition, else the clock's.
#include "clockscore.h"
#include "clockswire.h"
#include "wirefeed.h"

#include <QCoreApplication>
#include <QJsonArray>

#include <ctime>

namespace
{
bool take(QByteArray &buffer, auto onFrame) { return clocks::takeFrames(buffer, onFrame); }

const char *const kZones[] = {"UTC0", "Europe/London", "America/New_York", "Australia/Lord_Howe", "Asia/Tehran",
                              "Pacific/Apia", "America/Santiago", "Pacific/Chatham", "Africa/Casablanca"};

QJsonObject alarmAnswer(const QJsonObject &req, const QDateTime &now)
{
    const QJsonObject given = req.value(QLatin1String("alarm")).toObject();
    // As read back from alarms.json (no clean-up of its date or skip)
    const clocks::Alarm raw = clocks::Alarm::fromJson(given);
    const QDateTime rawNext = clocks::nextRing(raw, now);

    // saveAlarm
    clocks::Alarm a = clocks::Alarm::fromJson(given);
    if (a.once()) a.date = clocks::onceDate(a.hour, a.minute, now);
    a.on = true;
    a.skip.clear();
    const QDateTime next = clocks::nextRing(a, now);
    // A one-off saved now rings once, in the next two days
    if (a.once() && (!next.isValid() || next <= now || next > now.addDays(2).addSecs(4 * 3600))) {
        std::fprintf(stderr, "==fuzz== a one-off alarm saved now doesn't ring soon\n");
        std::abort();
    }
    // skipNext: that ring's day left out
    clocks::Alarm skipped = a;
    skipped.skip = next.isValid() ? next.date().toString(Qt::ISODate) : QString();
    const QDateTime afterSkip = clocks::nextRing(skipped, now);
    // state(): the next ring after the last one rung, and its words
    QJsonObject o = a.toJson();
    o.insert("next", next.isValid() ? double(next.toMSecsSinceEpoch()) : 0.0);
    o.insert("soundName", clocks::soundName(a.sound));
    o.insert("soundFile", clocks::soundFile(a.sound));
    o.insert("daysWords", clocks::daysWords(a.days));
    o.insert("afterSkip", afterSkip.isValid() ? double(afterSkip.toMSecsSinceEpoch()) : 0.0);
    o.insert("raw", rawNext.isValid() ? double(rawNext.toMSecsSinceEpoch()) : 0.0);
    // What the agent writes it reads back the same
    if (clocks::Alarm::fromJson(a.toJson()).toJson() != a.toJson()) {
        std::fprintf(stderr, "==fuzz== an alarm doesn't read back as it was written\n");
        std::abort();
    }
    // onTime(): each ring after the one before, a few in a row
    QDateTime after = now;
    for (int i = 0; i < 8; ++i) {
        const QDateTime at = clocks::nextRing(a, after);
        if (!at.isValid()) break;
        if (at <= after) {
            std::fprintf(stderr, "==fuzz== nextRing went back in time\n");
            std::abort();
        }
        after = at;
    }
    return o;
}

void onFrame(const QJsonObject &req)
{
    const QString op = req.value("op").toString();
    QDateTime now = QDateTime::currentDateTime();
    if (req.value("now").isDouble()) {
        // from 1971 to 2400: the clocks' own range of interest
        const double ms = std::clamp(req.value("now").toDouble(), 3.2e10, 1.3e13);
        now = QDateTime::fromMSecsSinceEpoch(qint64(ms));
    }
    QJsonObject answer;
    if (op == QLatin1String("saveAlarm") || op == QLatin1String("skipNext") || req.contains("alarm")) answer = alarmAnswer(req, now);
    else answer = {{"error", QStringLiteral("Clocks doesn’t know “%1”.").arg(op.left(40))}};
    // A timer's length and "add" as the agent clamps them
    if (op == QLatin1String("saveTimer") || op == QLatin1String("timer")) {
        const int secs = std::clamp(req.value("timer").toObject().value("seconds").toInt(300), 1, 99 * 3600);
        const qint64 add = qint64(std::clamp(req.value("seconds").toInt(60), 1, 3600)) * 1000;
        answer.insert("ends", double(now.toMSecsSinceEpoch() + qint64(secs) * 1000 + add));
    }
    answer.insert("id", req.value("id"));
    fuzzwire::replyComesBack(answer, [](const QJsonObject &o) { return clocks::frame(o); },
                             [](QByteArray &b, auto fn) { return take(b, fn); });
}
}   // namespace

extern "C" int LLVMFuzzerInitialize(int *argc, char ***argv)
{
    static QCoreApplication app(*argc, *argv);
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    ::setenv("TZ", kZones[fuzzwire::hashOf(data, std::min<size_t>(size, 8)) % (sizeof kZones / sizeof *kZones)], 1);
    ::tzset();
    const auto t = [](QByteArray &b, auto fn) { return take(b, fn); };
    const fuzzwire::Outcome whole = fuzzwire::stream(data, size, false, 0, t);
    const fuzzwire::Outcome pieces = fuzzwire::stream(data, size, true, 0, t);
    fuzzwire::sameEitherWay(whole, pieces);
    for (const QJsonObject &req : pieces.frames) onFrame(req);
    return 0;
}
