// SPDX-License-Identifier: GPL-3.0-or-later
// Ludo's window, offscreen: the turn card's buttons and the keys on the
// playing page. The user, 31 Dec 2026, on 0.9.12: "the Me player cannot roll
// anymore it always times out". There was no Roll button (the turn card's
// row of buttons showed only while one of them did, and a hidden row's
// buttons all read hidden), and after a seat's menu on the New game page,
// a question or a name typed on another page, Space went to something
// hidden instead of the game.
//
// The computer players don't move by themselves here (ZIRAH_LUDO_PACE=0):
// every turn waits for what the test does.
#include "table.h"
#include "zirahapp.h"

#include <algorithm>
#include <QKeyEvent>
#include <QStyleHints>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

class TestWindow : public QObject
{
    Q_OBJECT

    QQmlApplicationEngine *m_engine = nullptr;
    QQuickWindow *m_win = nullptr;
    Table *m_table = nullptr;

    // Every item in the window, by the items' tree (a Repeater's and the
    // Window's own children aren't QObject children of what holds them)
    QList<QQuickItem *> items() const
    {
        QList<QQuickItem *> all{m_win->contentItem()};
        for (qsizetype i = 0; i < all.size(); ++i) all += all.at(i)->childItems();
        return all;
    }
    QQuickItem *named(const char *name) const
    {
        for (QQuickItem *i : items())
            if (i->objectName() == QLatin1String(name)) return i;
        return nullptr;
    }
    QList<QQuickItem *> typed(const char *type) const
    {
        QList<QQuickItem *> out;
        for (QQuickItem *i : items())
            if (QLatin1String(i->metaObject()->className()).startsWith(QLatin1String(type))) out << i;
        return out;
    }
    QList<QQuickItem *> shown(const char *type) const
    {
        QList<QQuickItem *> out;
        for (QQuickItem *i : typed(type))
            if (i->isVisible()) out << i;
        return out;
    }
    QVariantMap state() const { return m_table->state(); }
    int rolled() const { return state().value(QStringLiteral("stats")).toMap().value(QStringLiteral("rolled")).toInt(); }
    QString phase() const { return state().value(QStringLiteral("phase")).toString(); }
    QString page() const { return m_win->property("page").toString(); }
    // The keys are in something that can be seen (Qt leaves them in a hidden item)
    bool keysShown() const
    {
        QQuickItem *f = m_win->activeFocusItem();
        return f && f != m_win->contentItem() && f->isVisible();
    }
    QObject *menu() const { return m_win->property("menu").value<QObject *>(); }
    void click(QQuickItem *item)
    {
        QTest::mouseClick(m_win, Qt::LeftButton, Qt::NoModifier, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
    }
    // A New game set up as in the user's picture: red here, three computers
    void setUp()
    {
        m_table->newGame();
        m_table->setSeat(0, QStringLiteral("you"));
        m_table->setSeat(1, QStringLiteral("computer"), 0);
        m_table->setSeat(2, QStringLiteral("computer"), 0);
        m_table->setSeat(3, QStringLiteral("computer"), 2);
        QTRY_COMPARE(page(), QStringLiteral("new"));
    }
    void play()
    {
        m_table->playHereOnly();
        QTRY_COMPARE(page(), QStringLiteral("play"));
        QCOMPARE(phase(), QStringLiteral("roll"));
        QCOMPARE(state().value(QStringLiteral("turn")).toInt(), 0);
        QVERIFY(m_table->myTurn());
    }

private slots:
    void initTestCase()
    {
        qputenv("ZIRAH_LUDO_PACE", "0");
        if (!qEnvironmentVariableIsSet("QT_QUICK_BACKEND")) qputenv("QT_QUICK_BACKEND", "software");
        m_engine = new QQmlApplicationEngine(this);
        zirah::registerAppTypes(*m_engine);
        m_engine->loadFromModule("Zirah.Ludo", "Main");
        QVERIFY(!m_engine->rootObjects().isEmpty());
        m_win = qobject_cast<QQuickWindow *>(m_engine->rootObjects().first());
        QVERIFY(m_win);
        m_win->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(m_win));
        m_table = m_engine->singletonInstance<Table *>("Zirah.Ludo", "Ludo");
        QVERIFY(m_table);
        QCOMPARE(page(), QStringLiteral("start"));
    }

    // The Roll button is there on this computer's roll, and rolls
    void rollButton()
    {
        setUp();
        play();
        QQuickItem *roll = named("ludoRoll");
        QVERIFY(roll);
        QTRY_VERIFY(roll->isVisible());
        QVERIFY(roll->width() > 0 && roll->height() > 0);
        // On the window, not cut off by it, also at its smallest
        for (const QSize size : {QSize(980, 700), QSize(1140, 800)}) {
            m_win->resize(size);
            QTRY_COMPARE(m_win->size(), size);
            QTest::qWait(100);
            const QPointF at = roll->mapToScene(QPointF(roll->width(), roll->height()));
            QVERIFY2(at.x() <= m_win->width() && at.y() <= m_win->height(),
                     qPrintable(QStringLiteral("Roll ends at %1,%2 in a %3x%4 window").arg(at.x()).arg(at.y()).arg(size.width()).arg(size.height())));
        }
        // A picture of it, when asked (ZIRAH_LUDO_PICTURE=FILE.png)
        if (const QString to = qEnvironmentVariable("ZIRAH_LUDO_PICTURE"); !to.isEmpty()) {
            QTest::qWait(400);
            QVERIFY(m_win->grabWindow().save(to));
        }
        click(roll);
        QTRY_COMPARE(rolled(), 1);
    }

    // Space rolls, after a seat's menu was used on the New game page
    void spaceAfterSeatMenu()
    {
        setUp();
        const QList<QQuickItem *> dds = shown("Dropdown");
        QVERIFY(dds.size() >= 4);
        // Green: Computer · Easy, picked with the keys (as with the pointer,
        // the menu has the keys while it's open)
        QVERIFY(QMetaObject::invokeMethod(dds.at(1), "open"));
        QTRY_VERIFY(menu()->property("visible").toBool());
        for (int i = 0; i < 4; ++i) QTest::keyClick(m_win, Qt::Key_Down);
        QTest::keyClick(m_win, Qt::Key_Return);
        QTRY_VERIFY(!menu()->property("visible").toBool());
        QTRY_COMPARE(state().value(QStringLiteral("seats")).toList().value(1).toMap().value(QStringLiteral("kind")).toString(), QStringLiteral("computer"));
        QTRY_VERIFY(keysShown());
        // and once more, closed with Escape
        QVERIFY(QMetaObject::invokeMethod(dds.at(2), "open"));
        QTRY_VERIFY(menu()->property("visible").toBool());
        QTest::keyClick(m_win, Qt::Key_Escape);
        QTRY_VERIFY(!menu()->property("visible").toBool());
        QTRY_VERIFY(keysShown());
        m_table->setSeat(0, QStringLiteral("you"));
        for (int c = 1; c < 4; ++c) m_table->setSeat(c, QStringLiteral("computer"), c == 3 ? 2 : 0);
        play();
        QTRY_VERIFY(keysShown());
        QTest::keyClick(m_win, Qt::Key_Space);
        QTRY_COMPARE(rolled(), 1);
    }

    // Space rolls, after a name was typed on a page that's gone (the start
    // page's address, a name for someone here)
    void spaceAfterTyping()
    {
        m_table->endGame();
        QTRY_COMPARE(page(), QStringLiteral("start"));
        QList<QQuickItem *> fields = shown("QQuickTextInput");
        QVERIFY(!fields.isEmpty());
        fields.first()->forceActiveFocus();
        QTRY_VERIFY(fields.first()->hasActiveFocus());
        QTest::keyClick(m_win, Qt::Key_X);
        setUp();
        QTRY_VERIFY(keysShown());
        m_table->setSeat(1, QStringLiteral("here"), 1, QStringLiteral("Amira"));
        QTRY_VERIFY(!(fields = shown("QQuickTextInput")).isEmpty());
        fields.first()->forceActiveFocus();
        QTRY_VERIFY(fields.first()->hasActiveFocus());
        QTest::keyClick(m_win, Qt::Key_A);
        play();
        QTRY_VERIFY(keysShown());
        QTest::keyClick(m_win, Qt::Key_Space);
        QTRY_COMPARE(rolled(), 1);
    }

    // A question answered (End this game? No) leaves the keys with the game
    void keysAfterQuestion()
    {
        setUp();
        play();
        QVERIFY(QMetaObject::invokeMethod(m_win, "endAsk"));
        const QList<QQuickItem *> dialogs = typed("ConfirmDialog");
        QCOMPARE(dialogs.size(), 1);
        QQuickItem *confirm = dialogs.first();
        QTRY_VERIFY(confirm->property("visible").toBool());
        QTest::keyClick(m_win, Qt::Key_Escape);
        QTRY_VERIFY(!confirm->property("visible").toBool());
        QTRY_VERIFY(keysShown());
        QCOMPARE(phase(), QStringLiteral("roll"));   // the game goes on
        QTest::keyClick(m_win, Qt::Key_Space);
        QTRY_COMPARE(rolled(), 1);
    }

    // Space held down rolls once, not again by itself
    void heldSpace()
    {
        setUp();
        play();
        QTRY_VERIFY(keysShown());
        QKeyEvent held(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier, QStringLiteral(" "), true);
        QGuiApplication::sendEvent(m_win, &held);
        QTest::qWait(50);
        QCOMPARE(rolled(), 0);
        QTest::keyClick(m_win, Qt::Key_Space);
        QTRY_COMPARE(rolled(), 1);
    }

    // Wait for someone, then Keep going on the turn card; the computer
    // playing for this computer's seat, then Play again
    void keepGoingAndPlayAgain()
    {
        setUp();
        play();
        m_table->waitFor(0);
        QTRY_VERIFY(state().value(QStringLiteral("paused")).toBool());
        QQuickItem *goOn = named("ludoKeepGoing");
        QVERIFY(goOn);
        QTRY_VERIFY(goOn->isVisible());
        QVERIFY(!named("ludoRoll")->isVisible());   // (paused: nobody rolls)
        click(goOn);
        QTRY_VERIFY(!state().value(QStringLiteral("paused")).toBool());
        QTRY_VERIFY(named("ludoRoll")->isVisible());

        m_table->handOver(0, true);
        QTRY_VERIFY(state().value(QStringLiteral("computer")).toBool());
        QQuickItem *again = named("ludoPlayAgain");
        QVERIFY(again);
        QTRY_VERIFY(again->isVisible());
        click(again);
        QTRY_VERIFY(!state().value(QStringLiteral("computer")).toBool());
        QTRY_VERIFY(m_table->myTurn());
        QTRY_VERIFY(named("ludoRoll")->isVisible());
    }

    // A double-click on a piece moves it once. Red's turn with a 6 and a 3
    // (the demo game "sixes", dice we know), three of red's pieces on their
    // start square: the middle one is double-clicked. Once it's gone, the
    // other two close up under the pointer, and the second click moved one
    // of them with the 3 (31 Dec 2026). Last: the demo game stays.
    void doubleClickMovesOnce()
    {
        m_table->demo(QStringLiteral("sixes"));
        QTRY_COMPARE(page(), QStringLiteral("play"));
        QCOMPARE(phase(), QStringLiteral("move"));
        QCOMPARE(state().value(QStringLiteral("rolls")).toList(), (QVariantList{6, 3}));
        QVERIFY(m_table->myTurn());
        QTest::qWait(600);   // (the pieces slide to the demo game's places first)
        const auto places = [this] { return state().value(QStringLiteral("place")).toList().value(0).toList(); };
        const QVariantList before = places();
        QList<QQuickItem *> stack;
        for (QQuickItem *i : items())
            if (i->property("canMove").toBool() && i->property("colour_").toInt() == 0 && before.value(i->property("pieceNo").toInt()).toInt() == 0) stack << i;
        QVERIFY2(stack.size() == 3, "the demo game no longer has three red pieces on their start square");
        const auto centre = [](QQuickItem *i) { return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)); };
        std::sort(stack.begin(), stack.end(), [&](QQuickItem *a, QQuickItem *b) { return centre(a).x() < centre(b).x(); });
        // (whichever of them the pointer is on: they overlap)
        const QPoint at = centre(stack.at(1)).toPoint();
        QTest::mouseClick(m_win, Qt::LeftButton, Qt::NoModifier, at);
        QTest::mouseClick(m_win, Qt::LeftButton, Qt::NoModifier, at);
        QTest::qWait(100);
        QCOMPARE(state().value(QStringLiteral("rolls")).toList(), (QVariantList{3}));   // one move, the 3 still to use
        QCOMPARE(state().value(QStringLiteral("turn")).toInt(), 0);
        const QVariantList after = places();
        int piece = -1, moved = 0;
        for (int p = 0; p < 4; ++p) {
            if (after.value(p) == before.value(p)) continue;
            ++moved;
            piece = p;
            QCOMPARE(after.value(p).toInt(), before.value(p).toInt() + 6);
        }
        QCOMPARE(moved, 1);
        // A click of its own, later: the 3 moves that piece on
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 400);
        QQuickItem *token = nullptr;
        for (QQuickItem *i : stack)
            if (i->property("pieceNo").toInt() == piece) token = i;
        QVERIFY(token && token->property("canMove").toBool());
        QTest::mouseClick(m_win, Qt::LeftButton, Qt::NoModifier, centre(token).toPoint());
        QTRY_VERIFY(state().value(QStringLiteral("rolls")).toList().isEmpty() || state().value(QStringLiteral("turn")).toInt() != 0);
        QCOMPARE(places().value(piece).toInt(), before.value(piece).toInt() + 9);
    }

    void cleanupTestCase()
    {
        m_table->endGame();
        delete m_engine;
        m_engine = nullptr;
    }
};

QTEST_MAIN(TestWindow)
#include "tst_window.moc"
