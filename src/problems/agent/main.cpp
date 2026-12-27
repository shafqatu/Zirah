// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-problems-agent: the problem reports' quiet part, as the person
// (zirah-problems.service, started by its timer and by the desktop after a
// crash). It never goes online itself: zirah-problems-send does that.
//
//   zirah-problems-agent          make the reports that go by themselves (the desktop's asks),
//                                 send what's waiting, ask once a day how the sent ones are,
//                                 delete what is too old
//   zirah-problems-agent check    the same, and ask how they are even if asked today
//
// A crash that goes by itself goes only when the person chose that (with the
// date and the words of their yes), only for Zirah's own programs, at most
// five a day and the same crash once a day; it carries no words and no log.
#include "make.h"
#include "sender.h"
#include "store.h"

#include <QCoreApplication>
#include <QJsonDocument>

#include <cstdio>

namespace
{
void makeReport(const QJsonObject &ask, const problems::Scrubber &scrubber)
{
    using namespace problems;
    // Only what goes by itself, and only while the person still wants that. A report the
    // person sends always goes from the report window, which shows it first: an ask
    // for one ("person", written by the card's Send before 0.9.10) makes nothing here
    if (ask.value(QLatin1String("sentBy")).toString() != QLatin1String("itself")) return;
    const Choice chosen = choice();
    if (chosen.mode != QLatin1String("itself")) return;
    Draft d;
    d.kind = QStringLiteral("crash");
    d.sentBy = QStringLiteral("itself");
    d.crash = ask.value(QLatin1String("desktop")).toBool() ? readDesktopCrash() : readCrash(ask.value(QLatin1String("pid")).toInteger());
    if (!d.crash.found) {
        std::fprintf(stderr, "zirah-problems-agent: no crash written down for %lld\n", ask.value(QLatin1String("pid")).toInteger());
        return;
    }
    d.appId = ask.value(QLatin1String("appId")).toString();
    d.appName = ask.value(QLatin1String("appName")).toString();
    if (ask.value(QLatin1String("desktop")).toBool()) { d.appId = QStringLiteral("org.zirah.Desktop"); d.appName = QStringLiteral("Zirah desktop"); }
    if (!ownProgram(d.crash.exe, d.appId)) return;     // others' programs: by hand only
    d.consent = chosen;
    d.withLog = false;
    if (!itselfAllowed(signature(d))) return;
    d.then = versionsAt(d.crash, d.appId);
    d.appVersion = d.then.app;
    d.facts = facts();
    const QString t = text(d, scrubber);
    QJsonObject r{{"id", newId()}, {"made", QDateTime::currentDateTime().toString(Qt::ISODate)}, {"sentBy", d.sentBy}, {"kind", d.kind},
                  {"appId", d.appId}, {"appName", d.appName.isEmpty() ? d.crash.exe.section(u'/', -1) : d.appName},
                  {"size", int(QJsonDocument(body(d, t, scrubber)).toJson(QJsonDocument::Compact).size())},
                  {"state", QStringLiteral("waiting")}, {"body", body(d, t, scrubber)},
                  // (the desktop's card follows it by its ask: "sent" only once the receiver has it)
                  {"ask", ask.value(QLatin1String("ask")).toString()}};
    if (save(r)) itselfSent(signature(d));
}
}   // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments().mid(1);
    if (!args.isEmpty() && args != QStringList{QStringLiteral("check")}) {
        std::fprintf(stderr, "usage: zirah-problems-agent [check]\n");
        return 2;
    }
    if (!problems::available()) {
        // Off: nothing is made or kept, and what the desktop asked goes too
        problems::takeAsks();
        return 0;
    }
    problems::makeFolders();     // only the person's (0700), an older one's mode put right
    // Each ask is dropped once its report is made, or none will be: never before
    const QList<QJsonObject> asks = problems::asksWaiting();
    if (!asks.isEmpty()) {
        const problems::Scrubber scrubber = problems::Scrubber::here();
        for (const QJsonObject &a : asks) {
            makeReport(a, scrubber);
            problems::doneAsk(a.value(QLatin1String("ask")).toString());
        }
    }
    bool offline = false;
    problems::sendWaiting(&offline);
    if (!offline) problems::checkStatus(args.contains(QStringLiteral("check")));
    problems::tidy();
    return 0;
}
