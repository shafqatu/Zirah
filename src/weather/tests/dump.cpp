// zirah-weather-dump: what the app and the shell make of the cache, as JSON
// (tests/run-tests.sh). Reads ~/.config/zirah/weather and ~/.cache/zirah/weather.
#include "wxcore.h"
#include "wxforecast.h"
#include "wxwarn.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cstdio>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    using namespace wx;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    QJsonArray out;
    for (const Place &p : loadPlaces()) {
        Forecast f;
        f.load(p);
        QJsonObject o{{"name", p.name}, {"key", p.key()}, {"loaded", f.loaded()}};
        if (f.loaded()) {
            const Step s = f.at(now);
            o.insert("temp", s.temp);
            o.insert("sym", s.sym);
            o.insert("kind", kindOf(s.sym));
            o.insert("words", wordsOf(s.sym));
            o.insert("hours", int(f.hours(now, 24).size()));
            QJsonArray days;
            for (const Day &d : f.days(now, 9)) days.append(QJsonObject{{"date", d.date.toString(Qt::ISODate)}, {"hi", d.hi}, {"lo", d.lo}, {"mm", d.mm}, {"sym", d.sym}});
            o.insert("days", days);
            o.insert("rain", f.rainSentence(now, true));
            o.insert("nowcast", f.nowcastSentence(now, true));
            o.insert("stale", f.stale(now));
        }
        QJsonArray ws;
        for (const Warning &w : warningsFor(p, now)) ws.append(QJsonObject{{"level", w.level}, {"event", w.event}, {"source", w.source}, {"description", w.description}, {"issuer", w.issuer}});
        o.insert("warnings", ws);
        const SunDay sd = sunOn(p.lat, p.lon, QDateTime::fromSecsSinceEpoch(now, p.zone()).date(), p.zone());
        o.insert("sunrise", sd.rise.isValid() ? sd.rise.toTimeZone(p.zone()).toString("HH:mm") : QString());
        o.insert("sunset", sd.set.isValid() ? sd.set.toTimeZone(p.zone()).toString("HH:mm") : QString());
        out.append(o);
    }
    std::printf("%s\n", QJsonDocument(out).toJson(QJsonDocument::Indented).constData());
    return 0;
}
