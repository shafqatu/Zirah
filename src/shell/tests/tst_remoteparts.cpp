// Zirah Remote's rules on the shell's side, and the pages a print carries
// (remoteparts.h; make tests APP=remoteparts)
#include "remoteparts.h"

#include <QTest>

class TestRemoteParts : public QObject
{
    Q_OBJECT
private:
    static int pagesIn(const QByteArray &pdf, int piece)
    {
        remoteparts::PageCount c;
        for (qsizetype i = 0; i < pdf.size(); i += piece) c.add(pdf.constData() + i, std::min<qsizetype>(piece, pdf.size() - i));
        return c.pages;
    }

private slots:
    void onlyPartsOnce()
    {
        const QVariant off = QVariantList{QStringLiteral("files"), QStringLiteral("send"), QStringLiteral("keys"), QStringLiteral("files"), 7,
                                          QStringLiteral("mic"), QStringLiteral("pointer")};
        QCOMPARE(remoteparts::offOf(off), (QStringList{QStringLiteral("files"), QStringLiteral("send"), QStringLiteral("mic")}));
        QVERIFY(remoteparts::offOf(QVariant()).isEmpty());
        QVERIFY(remoteparts::offOf(QStringLiteral("files")).isEmpty());
    }

    void deskLessTheRules()
    {
        const QStringList desk = {QStringLiteral("keys"), QStringLiteral("files"), QStringLiteral("send"), QStringLiteral("print"),
                                  QStringLiteral("sound"), QStringLiteral("mic"), QStringLiteral("layout")};
        QCOMPARE(remoteparts::allowed(desk, {QStringLiteral("files"), QStringLiteral("send"), QStringLiteral("mic")}),
                 (QStringList{QStringLiteral("keys"), QStringLiteral("print"), QStringLiteral("sound"), QStringLiteral("layout")}));
        QCOMPARE(remoteparts::allowed(desk, {}), desk);
        QCOMPARE(remoteparts::newlyOff({QStringLiteral("print")}, {QStringLiteral("print"), QStringLiteral("sound")}), QStringList{QStringLiteral("sound")});
        QVERIFY(remoteparts::newlyOff({QStringLiteral("print"), QStringLiteral("sound")}, {QStringLiteral("sound")}).isEmpty());
    }

    // Copying, each way its own (the board A13); "clipboard" is both
    void copyingEachWay()
    {
        const QStringList to = {QStringLiteral("copy-to")}, from = {QStringLiteral("copy-from")}, both = {QStringLiteral("clipboard")};
        QCOMPARE(remoteparts::offOf(QVariantList{QStringLiteral("copy-to"), QStringLiteral("copy-from"), QStringLiteral("copy")}),
                 (QStringList{QStringLiteral("copy-to"), QStringLiteral("copy-from")}));
        QVERIFY(remoteparts::copyOff(to, true) && !remoteparts::copyOff(to, false));
        QVERIFY(!remoteparts::copyOff(from, true) && remoteparts::copyOff(from, false));
        QVERIFY(remoteparts::copyOff(both, true) && remoteparts::copyOff(both, false));
        QVERIFY(!remoteparts::copyOff({QStringLiteral("files"), QStringLiteral("send")}, true));
        // One way, then both: only the other way is new, and the clipboard (as named, then the ways)
        QCOMPARE(remoteparts::newlyOff(to, both), (QStringList{QStringLiteral("clipboard"), QStringLiteral("copy-from")}));
        // Both, then one way on again: nothing new is off
        QVERIFY(remoteparts::newlyOff(both, to).isEmpty());
        QVERIFY(remoteparts::newlyOff(both, from).isEmpty());
        // Nothing, then both: each way and the clipboard
        QCOMPARE(remoteparts::newlyOff({}, both), (QStringList{QStringLiteral("clipboard"), QStringLiteral("copy-to"), QStringLiteral("copy-from")}));
        QCOMPARE(remoteparts::newlyOff({}, from), from);
    }

    // Each connection's own parts: never fewer than at let-in (the review's L9)
    void offForAConnection()
    {
        const QStringList atLetIn = {QStringLiteral("print"), QStringLiteral("copy-from")};
        QCOMPARE(remoteparts::offFor(atLetIn, {}), atLetIn);
        QCOMPARE(remoteparts::offFor(atLetIn, {QStringLiteral("mic"), QStringLiteral("print")}),
                 (QStringList{QStringLiteral("print"), QStringLiteral("copy-from"), QStringLiteral("mic")}));
        QVERIFY(remoteparts::copyOff(remoteparts::offFor(atLetIn, {QStringLiteral("copy-to")}), true));
        QVERIFY(remoteparts::copyOff(remoteparts::offFor(atLetIn, {QStringLiteral("copy-to")}), false));
    }

    // Turned off while it's let in, then on again before it's live: still off
    // for it at "live", and its parts with it (the review's low 4)
    void offWhileLetIn()
    {
        QStringList own;                                              // let in with nothing off
        own = remoteparts::offFor(own, {QStringLiteral("print")});    // rulesNow, while Letting
        const QStringList rulesNow;                                   // print on again
        const QStringList atLive = remoteparts::offFor(own, rulesNow);
        QCOMPARE(atLive, QStringList{QStringLiteral("print")});
        QVERIFY(!remoteparts::allowed({QStringLiteral("print"), QStringLiteral("send")}, atLive).contains(QStringLiteral("print")));
        QVERIFY(remoteparts::allowed({QStringLiteral("print"), QStringLiteral("send")}, atLive).contains(QStringLiteral("send")));
        // (a new one, nothing kept: the rules as they are)
        QCOMPARE(remoteparts::offFor({}, {QStringLiteral("mic")}), QStringList{QStringLiteral("mic")});
    }

    // Said "off" as it finished, then the app's word that it had it whole
    // (the review's low 3): passed on once, and only for those kept
    void wordAfterOff()
    {
        remoteparts::AfterOff<QString> a;
        QVERIFY(a.empty());
        a.add(5, QStringLiteral("report.pdf"), 1000);
        a.add(6, QStringLiteral("photo.jpg"), 1000);
        QString what;
        bool known = false;
        QVERIFY(!a.word(7, true, &what, &known) && !known);
        QVERIFY(a.word(5, true, &what, &known) && known);
        QCOMPARE(what, QStringLiteral("report.pdf"));
        QVERIFY(!a.word(5, true, &what, &known) && !known);   // once
        QVERIFY(!a.word(6, false, &what, &known) && known);   // not whole: gone, nothing to say
        QVERIFY(a.empty());
        // (kept 10 minutes, 16 at most: the oldest goes)
        a.add(1, QStringLiteral("a"), 0);
        a.expire(remoteparts::AfterOff<QString>::kKeepMs);
        QVERIFY(!a.empty());
        a.expire(remoteparts::AfterOff<QString>::kKeepMs + 1);
        QVERIFY(a.empty());
        for (uint32_t n = 10; n < 30; ++n) a.add(n, QString::number(n), 0);
        QCOMPARE(a.kept.size(), remoteparts::AfterOff<QString>::kMost);
        QVERIFY(!a.word(10, true, &what));
        QVERIFY(a.word(29, true, &what));
    }

    // One connection's clipboard, each way (the review's M2 and L9): a copy
    // from the app goes on this clipboard only while copying to here is on;
    // one made here goes to the app only while copying from here is on, and
    // those waiting go when it's turned off
    void clipboardEachWay()
    {
        using remoteparts::ClipWays;
        auto message = [](uint8_t kind, const QByteArray &body) {
            QByteArray m(4, '\0');
            const quint32 len = quint32(body.size() + 1);
            for (int i = 0; i < 4; ++i) m[i] = char(len >> (24 - 8 * i));
            return m + char(kind) + body;
        };
        // (one not known: neither way)
        const ClipWays unknown;
        QVERIFY(!unknown.mayPut() && !unknown.mayCopy());

        ClipWays c;
        c.toHere = true;
        c.fromHere = true;
        QVERIFY(c.mayPut() && c.mayCopy());
        // What came, in pieces: two copies put, a word that isn't one, half of a third
        const QByteArray a = QByteArray("\0\0\0\x07", 4) + char(1) + "hi";
        const QByteArray b = QByteArray("\0\0\0\x08", 4) + char(1) + "two";
        c.in = message(ClipWays::kPut, a) + message(0x7f, "x") + message(ClipWays::kPut, b).left(6);
        QList<QByteArray> puts;
        QVERIFY(c.whole(&puts));
        QCOMPARE(puts, QList<QByteArray>{a});
        c.in += message(ClipWays::kPut, b).mid(6);
        puts.clear();
        QVERIFY(c.whole(&puts));
        QCOMPARE(puts, QList<QByteArray>{b});
        QVERIFY(c.in.isEmpty());
        // (a length that can't be: the connection goes)
        c.in = QByteArray("\xff\xff\xff\xff\x01", 5);
        QVERIFY(!c.whole(&puts));
        c.in.clear();

        // To the app: copies made here and the words on copies put, in order
        QVERIFY(c.queue(ClipWays::kCopied, QByteArray(1, char(1)) + "one"));
        QVERIFY(c.queue(ClipWays::kSet, QByteArray("\0\0\0\x07\x01", 5)));
        QVERIFY(c.queue(ClipWays::kCopied, QByteArray(1, char(1)) + "two"));
        QCOMPARE(c.waiting(), qsizetype(9 + 10 + 9));
        c.sent(3);   // (part of the first gone)
        QCOMPARE(c.nextSize(), qsizetype(6));

        // Copying to here off: nothing of theirs goes on this clipboard; copies
        // made here still go
        ClipWays to = c;
        to.turnOff(true, false);
        QVERIFY(!to.mayPut() && to.mayCopy());
        QCOMPARE(to.waiting(), c.waiting());

        // Copying from here off: none to the app from now, and those waiting
        // go, but the word on a copy put stays, and so does the one partly gone
        ClipWays from = c;
        from.turnOff(false, true);
        QVERIFY(from.mayPut() && !from.mayCopy());
        QCOMPARE(from.out.size(), 2);
        QCOMPARE(uint8_t(from.out.at(0).at(4)), ClipWays::kCopied);
        QCOMPARE(uint8_t(from.out.at(1).at(4)), ClipWays::kSet);
        QCOMPARE(from.nextSize(), qsizetype(6));
        from.sent(6);
        QCOMPARE(from.nextSize(), qsizetype(10));
        QCOMPARE(uint8_t(from.next()[4]), ClipWays::kSet);
        from.sent(10);
        QCOMPARE(from.waiting(), qsizetype(0));
        QVERIFY(from.next() == nullptr);
        // (nothing partly gone: every copy waiting goes)
        ClipWays fresh;
        fresh.toHere = fresh.fromHere = true;
        fresh.queue(ClipWays::kCopied, "x");
        fresh.queue(ClipWays::kCopied, "y");
        fresh.turnOff(false, true);
        QCOMPARE(fresh.waiting(), qsizetype(0));

        // No more than so much waits for a screen's program that isn't reading
        ClipWays full;
        full.fromHere = true;
        const QByteArray big(8 << 20, 'x');
        int taken = 0;
        while (full.queue(ClipWays::kCopied, big) && taken < 100) ++taken;
        QVERIFY(taken > 0 && taken < 100);
        QVERIFY(full.waiting() <= ClipWays::kMostWaiting + big.size() + 5);
    }

    void pagesOfAPrint()
    {
        QByteArray pdf = "%PDF-1.7\n1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
                         "2 0 obj << /Type /Pages /Kids [3 0 R 4 0 R 5 0 R] /Count 3 >> endobj\n"
                         "3 0 obj << /Type /Page /Parent 2 0 R >> endobj\n"
                         "4 0 obj <</Type/Page/Parent 2 0 R>> endobj\n"
                         "5 0 obj << /Type\n/Page\r/Parent 2 0 R >> endobj\n"
                         "6 0 obj << /Type /PageLabel >> endobj\n%%EOF\n";
        // (the same however it's cut: a "/Type /Page" across two pieces counts once)
        for (int piece : {1, 2, 3, 5, 7, 11, 64, 4096}) QCOMPARE(pagesIn(pdf, piece), 3);
        // Packed pages say nothing plainly
        QCOMPARE(pagesIn("%PDF-1.7\n1 0 obj << /Type /ObjStm /N 40 /Filter /FlateDecode >> stream\nxx\nendstream\n", 16), 0);
        // A page of spaces doesn't grow what's kept between pieces
        remoteparts::PageCount c;
        const QByteArray spaces(65536, ' ');
        c.add("/Type", 5);
        for (int i = 0; i < 100; ++i) c.add(spaces.constData(), spaces.size());
        QVERIFY(c.tail.size() <= 70);
        c.add("/Page ", 6);
        QCOMPARE(c.pages, 0);
    }
};

QTEST_GUILESS_MAIN(TestRemoteParts)
#include "tst_remoteparts.moc"
