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
