// SPDX-License-Identifier: GPL-3.0-or-later
// English's counting texts (englishcounts.h): "%n file(s)" says 1 file and
// 2 files once Qt has the translator; texts that count nothing stay as written.
#include "englishcounts.h"
#include <QCoreApplication>
#include <QTest>

using namespace zirah::language;

class Counts : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase() { QCoreApplication::installTranslator(new EnglishCounts(this)); }
    void endings_data()
    {
        QTest::addColumn<QString>("source");
        QTest::addColumn<int>("n");
        QTest::addColumn<QString>("said");
        QTest::newRow("one") << "%n notification(s)" << 1 << "1 notification";
        QTest::newRow("two") << "%n notification(s)" << 2 << "2 notifications";
        QTest::newRow("none") << "%n notification(s)" << 0 << "0 notifications";
        QTest::newRow("es") << "%n match(es)" << 1 << "1 match";
        QTest::newRow("es, many") << "%n match(es)" << 5 << "5 matches";
        QTest::newRow("two endings") << "%n file(s) in %n folder(s)" << 3 << "3 files in 3 folders";
        QTest::newRow("in a sentence") << "%n update(s) ready to install" << 1 << "1 update ready to install";
        QTest::newRow("no ending") << "Nothing new, %n in the list" << 4 << "Nothing new, 4 in the list";
        QTest::newRow("brackets of its own") << "%n left (about an hour)" << 2 << "2 left (about an hour)";
        QTest::newRow("in the digits people read") << "%Ln file(s), %1, in the folder" << 1 << "1 file, %1, in the folder";
        QTest::newRow("in the digits people read, two") << "%Ln file(s), %1, in the folder" << 2 << "2 files, %1, in the folder";
        QTest::newRow("after a word") << "Didn’t start, %n attempt(s)" << 1 << "Didn’t start, 1 attempt";
        QTest::newRow("in the middle") << "%1 min left · fell over %n time(s) so far" << 1 << "%1 min left · fell over 1 time so far";
    }
    void endings()
    {
        QFETCH(QString, source);
        QFETCH(int, n);
        QFETCH(QString, said);
        QCOMPARE(QCoreApplication::translate("Bar", source.toUtf8().constData(), nullptr, n), said);
    }
    void notCounting()
    {
        // a text that counts nothing is left alone, brackets and all
        QCOMPARE(QCoreApplication::translate("Bar", "Name(s) of the files"), QStringLiteral("Name(s) of the files"));
    }
};

QTEST_GUILESS_MAIN(Counts)
#include "tst_englishcounts.moc"
