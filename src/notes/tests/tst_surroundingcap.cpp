// What the input method is told of a long line (common/surroundingcap.h):
// make tests APP=surroundingcap
#include "surroundingcap.h"

#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QRandomGenerator>
#include <QtTest>

using namespace zirah::surrounding;

namespace {

QString repeat(const QString &unit, int units)
{
    QString s;
    s.reserve(qsizetype(unit.size()) * units);
    for (int i = 0; i < units; ++i) s += unit;
    return s;
}

int utf8(const QString &s) { return int(s.toUtf8().size()); }

bool splitsPair(const QString &s)
{
    for (qsizetype i = 0; i < s.size(); ++i) {
        const char16_t c = s.at(i).unicode();
        if (QChar::isHighSurrogate(c) && (i + 1 == s.size() || !QChar::isLowSurrogate(s.at(i + 1).unicode()))) return true;
        if (QChar::isLowSurrogate(c) && (i == 0 || !QChar::isHighSurrogate(s.at(i - 1).unicode()))) return true;
    }
    return false;
}

// What every cut must keep: within the limit, a piece of the line itself with
// the cursor at the same letter, a selection stays one and keeps its way round
void checkPiece(const QString &text, int cursor, int anchor, const Piece &p, const char *what)
{
    const int n = int(text.size());
    const int c = int(wholeAt(text, qBound(0, cursor, n))), a = int(wholeAt(text, qBound(0, anchor, n)));
    const int start = c - p.cursor;
    QVERIFY2(utf8(p.text) <= kMaxBytes, what);
    QVERIFY2(start >= 0 && start + p.text.size() <= n, what);
    QVERIFY2(text.mid(start, p.text.size()) == p.text, what);
    QVERIFY2(p.cursor >= 0 && p.cursor <= p.text.size() && p.anchor >= 0 && p.anchor <= p.text.size(), what);
    QVERIFY2((c == a) == (p.cursor == p.anchor), what);
    QVERIFY2((c < a) == (p.cursor < p.anchor), what);
    if (c != a) {
        // the selected part sent is selected in the box too
        const int lo = start + qMin(p.cursor, p.anchor), hi = start + qMax(p.cursor, p.anchor);
        QVERIFY2(lo >= qMin(c, a) && hi <= qMax(c, a), what);
    } else {
        QCOMPARE(start + p.anchor, a);
    }
    QVERIFY2(!splitsPair(p.text) || splitsPair(text), what);
}

// A text box as Qt asks one: counts the questions it answers
class FakeBox : public QObject
{
  public:
    QString line;
    int cursor = 0, anchor = 0, answered = 0;
    bool anchorKnown = true;

  protected:
    bool event(QEvent *e) override
    {
        if (e->type() != QEvent::InputMethodQuery) return QObject::event(e);
        ++answered;
        auto *q = static_cast<QInputMethodQueryEvent *>(e);
        if (q->queries() & Qt::ImEnabled) q->setValue(Qt::ImEnabled, true);
        if (q->queries() & Qt::ImSurroundingText) q->setValue(Qt::ImSurroundingText, line);
        if (q->queries() & Qt::ImCursorPosition) q->setValue(Qt::ImCursorPosition, cursor);
        if (anchorKnown && q->queries() & Qt::ImAnchorPosition) q->setValue(Qt::ImAnchorPosition, anchor);
        if (q->queries() & Qt::ImHints) q->setValue(Qt::ImHints, int(Qt::ImhNone));
        q->accept();
        return true;
    }
};

}   // namespace

class TestSurroundingCap : public QObject
{
    Q_OBJECT
    const QString ascii = repeat(QStringLiteral("abcdefghij"), 10000);   // 100,000 letters on one line

  private slots:
    void initTestCase() { install(true); }

    void aLineThatFitsIsLeftAlone()
    {
        Piece p;
        QVERIFY(!cut(QStringLiteral("hello"), 5, 5, &p));
        QVERIFY(!cut(repeat(QStringLiteral("a"), kMaxBytes), 10, 3000, &p));
        // 2000 Urdu letters are 4000 bytes: still whole
        QVERIFY(!cut(repeat(QString::fromUtf8("ل"), 2000), 0, 0, &p));
        QVERIFY(cut(repeat(QString::fromUtf8("ل"), 2001), 0, 0, &p));
        // positions outside it stay as the box gave them (Qt doesn't cut it)
        QVERIFY(!cut(QStringLiteral("short line"), 0, 100039, &p));
    }

    void theCursorWithoutASelection()
    {
        Piece p;
        QVERIFY(cut(ascii, 100000, 100000, &p));
        checkPiece(ascii, 100000, 100000, p, "at the end");
        QCOMPARE(p.text, ascii.right(kMaxBytes));
        QCOMPARE(p.cursor, kMaxBytes);
        QVERIFY(cut(ascii, 0, 0, &p));
        checkPiece(ascii, 0, 0, p, "at the start");
        QCOMPARE(p.text, ascii.left(kMaxBytes));
        QCOMPARE(p.cursor, 0);
        // in the middle: as much before as after
        QVERIFY(cut(ascii, 50000, 50000, &p));
        checkPiece(ascii, 50000, 50000, p, "in the middle");
        QCOMPARE(p.text.size(), kMaxBytes);
        QCOMPARE(p.cursor, kMaxBytes / 2);
        // near the start: what the start can't use goes after
        QVERIFY(cut(ascii, 300, 300, &p));
        checkPiece(ascii, 300, 300, p, "near the start");
        QCOMPARE(p.cursor, 300);
        QCOMPARE(p.text.size(), kMaxBytes);
    }

    void selectAll()
    {
        // what Qt sent whole (100,000 bytes: the app froze or was ended)
        Piece p;
        QVERIFY(cut(ascii, 100000, 0, &p));
        checkPiece(ascii, 100000, 0, p, "select all");
        QCOMPARE(p.cursor, kMaxBytes);
        QCOMPARE(p.anchor, 0);
        // the other way round (Shift+Home): the cursor at the start
        QVERIFY(cut(ascii, 0, 100000, &p));
        checkPiece(ascii, 0, 100000, p, "select all backwards");
        QCOMPARE(p.cursor, 0);
        QCOMPARE(p.anchor, kMaxBytes);
    }

    void aBigSelectionKeepsTheCursorsSide()
    {
        // selected forwards from 10,000 to 60,000: some text after the cursor, the selection before it
        Piece p;
        QVERIFY(cut(ascii, 60000, 10000, &p));
        checkPiece(ascii, 60000, 10000, p, "forwards");
        QCOMPARE(p.anchor, 0);
        QCOMPARE(p.text.size() - p.cursor, kMaxBytes / 8);
        // backwards: some text before the cursor
        QVERIFY(cut(ascii, 10000, 60000, &p));
        checkPiece(ascii, 10000, 60000, p, "backwards");
        QCOMPARE(p.cursor, kMaxBytes / 8);
        QCOMPARE(p.anchor, int(p.text.size()));
    }

    void aSelectionThatFitsGoesWhole()
    {
        Piece p;
        QVERIFY(cut(ascii, 52000, 50000, &p));
        checkPiece(ascii, 52000, 50000, p, "2000 selected");
        QCOMPARE(p.cursor - p.anchor, 2000);
        QCOMPARE(p.anchor, 1000);   // the other 2000 bytes shared before and after
        QCOMPARE(p.text.size(), kMaxBytes);
    }

    void positionsOutsideTheLine()
    {
        // a selection from an earlier line: the anchor before this one (Qt sliced outside the string)
        Piece p;
        QVERIFY(cut(ascii, 100000, -39, &p));
        checkPiece(ascii, 100000, -39, p, "anchor before the line");
        QVERIFY(p.anchor < p.cursor);
        QVERIFY(cut(ascii, 0, 100039, &p));
        checkPiece(ascii, 0, 100039, p, "anchor after the line");
        QVERIFY(cut(ascii, 200000, 200000, &p));
        checkPiece(ascii, 200000, 200000, p, "cursor after the line");
    }

    void otherScripts_data()
    {
        QTest::addColumn<QString>("unit");
        QTest::newRow("Urdu") << QString::fromUtf8("اردو لکھا ");
        QTest::newRow("Chinese") << QString::fromUtf8("见面见面见面");
        QTest::newRow("emoji") << QString::fromUtf8("😀👍🏽 ");
        QTest::newRow("accents") << QString::fromUtf8("e\u0301te\u0301 ");
        QTest::newRow("mixed") << QString::fromUtf8("a見😀ب ");
    }
    void otherScripts()
    {
        QFETCH(QString, unit);
        const QString line = repeat(unit, 100000 / int(unit.size()));
        const int n = int(line.size());
        for (const auto &[c, a] : {std::pair{n, n}, {0, 0}, {n / 2, n / 2}, {n, 0}, {0, n}, {n / 2, n / 2 - 1500}, {n / 2 - 1501, n / 2}}) {
            Piece p;
            QVERIFY(cut(line, c, a, &p));
            checkPiece(line, c, a, p, qPrintable(QStringLiteral("%1 %2").arg(c).arg(a)));
            // nearly all of the room is used
            QVERIFY(utf8(p.text) > kMaxBytes - 8);
        }
    }

    void anyLineAnyCursor()
    {
        // made-up lines of every kind of letter, cursor and anchor anywhere (outside too)
        QRandomGenerator random(913);
        const QStringList units = {QStringLiteral("a"), QString::fromUtf8("é"), QString::fromUtf8("ب"), QString::fromUtf8("見"),
                                   QString::fromUtf8("😀"), QStringLiteral(" "), QString(QChar(0xD800))};
        for (int round = 0; round < 300; ++round) {
            QString line;
            const int length = int(random.bounded(1000, 30000));
            while (line.size() < length) line += units.at(random.bounded(int(units.size())));
            const int n = int(line.size());
            const int c = int(random.bounded(-50, n + 50)), a = random.bounded(3) == 0 ? c : int(random.bounded(-50, n + 50));
            Piece p;
            if (!cut(line, c, a, &p)) {
                QVERIFY(utf8(line) <= kMaxBytes);
                continue;
            }
            checkPiece(line, c, a, p, qPrintable(QStringLiteral("round %1").arg(round)));
            if (QTest::currentTestFailed()) return;
        }
    }

    void theWatchAnswersOnce()
    {
        FakeBox box;
        box.line = ascii;
        box.cursor = 100000;
        box.anchor = 0;
        QInputMethodQueryEvent q(Qt::ImQueryAll);
        QCoreApplication::sendEvent(&box, &q);
        QCOMPARE(box.answered, 1);
        QCOMPARE(q.value(Qt::ImSurroundingText).toString(), ascii.right(kMaxBytes));
        QCOMPARE(q.value(Qt::ImCursorPosition).toInt(), kMaxBytes);
        QCOMPARE(q.value(Qt::ImAnchorPosition).toInt(), 0);
        QCOMPARE(q.value(Qt::ImEnabled).toBool(), true);   // the rest as the box said
        // questions without the text go straight through
        QInputMethodQueryEvent hints(Qt::ImHints | Qt::ImCursorPosition);
        QCoreApplication::sendEvent(&box, &hints);
        QCOMPARE(box.answered, 2);
        QCOMPARE(hints.value(Qt::ImCursorPosition).toInt(), 100000);
        // a short line is left as it is
        box.line = QStringLiteral("short");
        box.cursor = box.anchor = 5;
        QInputMethodQueryEvent small(Qt::ImQueryInput);
        QCoreApplication::sendEvent(&box, &small);
        QCOMPARE(small.value(Qt::ImSurroundingText).toString(), QStringLiteral("short"));
        QCOMPARE(small.value(Qt::ImCursorPosition).toInt(), 5);
    }

    void theWatchFindsThePositions()
    {
        // the text asked for alone: the positions are asked for too, and put in
        FakeBox box;
        box.line = ascii;
        box.cursor = 50000;
        box.anchorKnown = false;   // a box that keeps no anchor
        QInputMethodQueryEvent q(Qt::ImSurroundingText);
        QCoreApplication::sendEvent(&box, &q);
        QCOMPARE(box.answered, 2);
        QCOMPARE(q.value(Qt::ImSurroundingText).toString().size(), kMaxBytes);
        QCOMPARE(q.value(Qt::ImCursorPosition).toInt(), kMaxBytes / 2);
        QCOMPARE(q.value(Qt::ImAnchorPosition).toInt(), kMaxBytes / 2);
    }

    void qtQuickTextEdit()
    {
        // Qt Quick's own text box (Notes, Mail and every Zirah app's), with a
        // selection from an earlier line: its anchor is before the cursor's line
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\nTextEdit { }", QUrl());
        std::unique_ptr<QObject> edit(component.create());
        QVERIFY2(edit, qPrintable(component.errorString()));
        const QString first = QStringLiteral("short line 0\nshort line 1\n");
        edit->setProperty("text", first + ascii);
        const int end = int(first.size() + ascii.size());
        QMetaObject::invokeMethod(edit.get(), "select", Q_ARG(int, 0), Q_ARG(int, end));
        QInputMethodQueryEvent q(Qt::ImQueryInput);
        QCoreApplication::sendEvent(edit.get(), &q);
        const QString sent = q.value(Qt::ImSurroundingText).toString();
        const int c = q.value(Qt::ImCursorPosition).toInt(), a = q.value(Qt::ImAnchorPosition).toInt();
        QVERIFY(utf8(sent) <= kMaxBytes);
        QCOMPARE(sent, ascii.right(sent.size()));
        QCOMPARE(c, int(sent.size()));
        QCOMPARE(a, 0);
        // the same box, nothing selected and a short line: as Qt Quick says
        QMetaObject::invokeMethod(edit.get(), "deselect");
        edit->setProperty("cursorPosition", 5);
        QInputMethodQueryEvent small(Qt::ImQueryInput);
        QCoreApplication::sendEvent(edit.get(), &small);
        QCOMPARE(small.value(Qt::ImSurroundingText).toString(), QStringLiteral("short line 0"));
        QCOMPARE(small.value(Qt::ImCursorPosition).toInt(), 5);
    }
};

QTEST_MAIN(TestSurroundingCap)
#include "tst_surroundingcap.moc"
