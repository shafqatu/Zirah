// SPDX-License-Identifier: GPL-3.0-or-later
// One step of a trip, as a program that can be killed (tst_travel.cpp):
//   zirah-travel-trial pack|goon|unpack HOME BASE WORLD STORE PASSWORD [ITEM…]
// The last line is {"ok": …, "kind": …, "words": …, "phase": …}.
#include "fakehelpers.h"

#include <QCoreApplication>
#include <cstdio>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc < 7) return 2;
    const QByteArray op = argv[1];
    FakeHelpers helpers(argv[4]);
    travel::Trip trip(argv[2], argv[3], &helpers);
    trip.load();
    travel::Store store;
    store.repository = QString::fromLocal8Bit(argv[5]);
    store.folder = argv[5];
    if (const QByteArray second = qgetenv("ZIRAH_TRAVEL_SECOND"); !second.isEmpty()) {
        trip.second.repository = QString::fromLocal8Bit(second);
        trip.second.folder = second;
    }
    travel::Outcome o;
    if (op == "pack") {
        if (trip.job.items.isEmpty() || trip.job.phase.isEmpty()) {
            trip.job.items.clear();
            for (int i = 7; i < argc; ++i) {
                const QByteArray a(argv[i]);
                trip.job.items << travel::Item{a.mid(a.startsWith('+') || a.startsWith('.') ? (a.startsWith('+') ? 1 : 0) : 0), !a.startsWith('.'), a.startsWith('+')};
            }
            trip.job.place = {"drive", "Blue drive", "AA-1", "", ""};
            if (!trip.second.folder.isEmpty()) trip.job.extra.insert("second", travel::Place{"drive", "Green drive", "BB-2", "", ""}.toJson());
            trip.job.come = QStringList{"bank", "train"};
            trip.job.folders = int(trip.job.items.size());
        }
        o = trip.pack(store, argv[6]);
    } else if (op == "goon") o = trip.goOn();
    else if (op == "unpack") o = trip.unpack(store, argv[6]);
    else if (op == "other") {                           // home already: once more, from the other drive (as Engine::Unpack)
        if (trip.job.phase == QLatin1String("home")) { trip.job = {}; trip.job.place = {"drive", "Green drive", "BB-2", "", ""}; }
        o = trip.unpack(store, argv[6]);
    }
    else return 2;
    std::printf("%s\n", QJsonDocument(QJsonObject{{"ok", o.ok}, {"kind", o.kind}, {"words", o.words}, {"names", QJsonArray::fromStringList(o.names)}, {"phase", trip.job.phase},
                                                  {"step", trip.job.step}, {"report", trip.job.report}, {"extra", trip.job.extra}, {"bytes", trip.job.bytes}, {"files", trip.job.files}})
                            .toJson(QJsonDocument::Compact).constData());
    return o.ok ? 0 : 1;
}
