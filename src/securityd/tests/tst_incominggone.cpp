// The card "… wants to accept connections" goes once nothing listens behind
// it (incominggone.h): make tests APP=incominggone
#include "../incominggone.h"

#include <QtTest>

using zirah::incoming::Door;
using zirah::incoming::gone;

class TestIncomingGone : public QObject
{
    Q_OBJECT
    const Door web{QStringLiteral("exe:/home/sam/bin/devserver"), 1000, QStringLiteral("tcp"), 8080};
    const Door chat{QStringLiteral("flatpak:org.example.Chat"), 1000, QStringLiteral("udp"), 5353};

private slots:
    void stillListeningStays()
    {
        QCOMPARE(gone({{"q1", web}}, {}, {web}), QStringList());
        // another copy of the same program (a new process) on the same port: the same door
        QCOMPARE(gone({{"q1", web}}, {}, {chat, web}), QStringList());
    }

    void stoppedListeningGoes()
    {
        QCOMPARE(gone({{"q1", web}, {"q2", chat}}, {}, {chat}), QStringList{"q1"});
        // it quit: nothing of it listens
        QCOMPARE(gone({{"q1", web}, {"q2", chat}}, {}, {}), (QStringList{"q1", "q2"}));
    }

    void onlyTheSameDoorCounts()
    {
        // the same app on another port, the other protocol, or someone else's copy of it: not this door
        Door otherPort = web;
        otherPort.port = 8081;
        Door udp = web;
        udp.proto = QStringLiteral("udp");
        Door someoneElse = web;
        someoneElse.uid = 1001;
        Door otherApp = web;
        otherApp.key = QStringLiteral("exe:/usr/bin/python3.13");
        for (const Door &d : {otherPort, udp, someoneElse, otherApp}) QCOMPARE(gone({{"q1", web}}, {}, {d}), QStringList{"q1"});
    }

    void anAnswerOnItsWayStays()
    {
        // Allow was clicked and polkit checks the person: that answer still counts
        QCOMPARE(gone({{"q1", web}, {"q2", chat}}, {"q1"}, {}), QStringList{"q2"});
    }

    void nothingAskedNothingGoes() { QCOMPARE(gone({}, {}, {web}), QStringList()); }
};

QTEST_GUILESS_MAIN(TestIncomingGone)
#include "tst_incominggone.moc"
