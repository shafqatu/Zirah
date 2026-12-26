// What turns round in a window for languages read from the right, and what
// doesn't (turner.h): words, pictures, icons, and ticks, which are known by
// their shape. Nothing is drawn: where a part's left edge lands says it all.
#include "turner.h"

#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

using zirah::language::Turner;

class TurnerTests : public QObject
{
    Q_OBJECT

    QQmlEngine m_engine;
    std::unique_ptr<QQuickWindow> m_window;

    /** Whether a part of the window is seen from behind. */
    static bool mirrored(const QQuickItem *item)
    {
        return item->mapToScene({0, 0}).x() > item->mapToScene({item->width(), 0}).x();
    }
    QQuickItem *part(const char *name) const { return m_window->findChild<QQuickItem *>(QLatin1String(name)); }

private slots:
    void initTestCase()
    {
        QQmlComponent c(&m_engine);
        c.setData(R"(
import QtQuick
Window {
    id: win
    width: 400; height: 200
    property string now: "M9 5l7 7-7 7"
    Text { objectName: "words"; x: 10; text: "سلام" }
    Item { objectName: "icon"; x: 40; width: 16; height: 16; property string path: win.now; Rectangle { anchors.fill: parent } }
    Item { objectName: "own"; x: 70; width: 16; height: 16; property bool upright: false; property string path: "M5 12l5 5 9-10"; Rectangle { anchors.fill: parent } }
    Item { objectName: "held"; x: 100; width: 16; height: 16; property bool upright: true; property string path: "M9 5l7 7-7 7"; Rectangle { anchors.fill: parent } }
    Item { width: 200; height: 40; Item { objectName: "deep"; x: 130; width: 16; height: 16; property string path: "M5 12.5l4.5 4.5L19 7.5"; Rectangle { anchors.fill: parent } } }
}
)", QUrl(QStringLiteral("qrc:/turner-test.qml")));
        m_window.reset(qobject_cast<QQuickWindow *>(c.create()));
        QVERIFY2(m_window, qPrintable(c.errorString()));
        static Turner turner;
        m_window->show();
        turner.start();
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
        QTRY_COMPARE(m_window->contentItem()->width(), 400.);
    }

    void whatTurns()
    {
        QVERIFY(!mirrored(part("words")));
        QVERIFY(mirrored(part("icon")));     // an arrow to the right points to the left
        QVERIFY(mirrored(part("own")));      // it says so itself
        QVERIFY(!mirrored(part("held")));
        QVERIFY(!mirrored(part("deep")));    // a tick, inside something else
        QCOMPARE(m_window->contentItem()->childItems().size(), 5);
        // It's still in the mirrored place, 40 from the right
        QCOMPARE(part("icon")->mapRectToScene(QRectF(0, 0, 16, 16)).x(), 400. - 40 - 16);
    }

    void shapes_data()
    {
        QTest::addColumn<QString>("path");
        QTest::addColumn<bool>("stays");
        QTest::newRow("tick") << "M5 12l5 5 9-10" << true;
        QTest::newRow("tick, two lines") << "M5 12l5 5l9-10" << true;
        QTest::newRow("tick, halves") << "M5 12.5l4.5 4.5L19 7.5" << true;
        QTest::newRow("tick, a place at the end") << "M5 12l5 5L20 7" << true;
        QTest::newRow("small tick") << "M8.5 10l2.4 2.4 4.6-4.6" << true;
        QTest::newRow("tick in a circle") << "M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18z M8 12l3 3 5-6" << true;
        QTest::newRow("tick in a shield") << "M12 2.5l8.5 3.2v6.1c0 5-3.6 9-8.5 10-4.9-1-8.5-5-8.5-10V5.7z M8 12l3 3 5-6" << true;
        QTest::newRow("arrow down") << "M6 9l6 6 6-6" << false;
        QTest::newRow("arrow down, two lines") << "M6 9.5l6 6l6-6" << false;
        QTest::newRow("arrow up") << "M6 15l6-6l6 6" << false;
        QTest::newRow("arrow right") << "M9 5l7 7-7 7" << false;
        QTest::newRow("arrow left") << "M15 5l-7 7 7 7" << false;
        QTest::newRow("cross") << "M6 6l12 12 M18 6L6 18" << false;
        QTest::newRow("warning") << "M12 4l9 16H3z M12 10v4 M12 17h.01" << false;
        QTest::newRow("wave") << "M2 16l5-8 5 8 5-8 5 8" << false;
        QTest::newRow("a file's place") << "/home/sara/Music/5 12 5 5 9.ogg" << false;
        QTest::newRow("nothing") << "" << false;
    }

    /** An icon is asked again when its drawing changes, both ways. */
    void shapes()
    {
        QFETCH(QString, path);
        QFETCH(bool, stays);
        m_window->setProperty("now", QStringLiteral("M9 5l7 7-7 7"));
        QVERIFY(mirrored(part("icon")));
        m_window->setProperty("now", path);
        QCOMPARE(!mirrored(part("icon")), stays);
        QCOMPARE(part("icon")->mapRectToScene(QRectF(0, 0, 16, 16)).x(), 400. - 40 - 16);
    }

    /** A page's own variant of a card that's a file of its own turns round like the card. */
    void variants()
    {
        QTemporaryDir folder;
        const auto write = [&folder](const char *name, const char *what) {
            QFile f(folder.filePath(QLatin1String(name)));
            return f.open(QIODevice::WriteOnly) && f.write(what) > 0;
        };
        QVERIFY(write("Card.qml", R"(
import QtQuick
Rectangle { width: 100; height: 40; property string title: ""; default property alias drawing: inner.data; Item { id: inner; x: 10; width: 16; height: 16 } }
)"));
        QVERIFY(write("Page.qml", R"(
import QtQuick
import QtQuick.Shapes
Window {
    width: 400; height: 200
    component Plain: Rectangle { width: 100; height: 40 }
    component Way: Card { title: "way" }
    component Answer: Card { property string answer }
    component Glyph: Shape { property string d; width: 24; height: 24; ShapePath { PathSvg { path: d } } }
    Card { Item { objectName: "card"; width: 8; height: 8 } }
    Plain { Item { objectName: "plain"; width: 8; height: 8 } }
    Way { Item { objectName: "way"; width: 8; height: 8 } }
    Answer { Item { objectName: "answer"; width: 8; height: 8 } }
    Glyph { objectName: "arrow"; d: "M9 5l7 7-7 7" }
    Glyph { objectName: "tick"; d: "M5 12l5 5 9-10" }
}
)"));
        QQmlComponent c(&m_engine, QUrl::fromLocalFile(folder.filePath(QStringLiteral("Page.qml"))));
        std::unique_ptr<QQuickWindow> w(qobject_cast<QQuickWindow *>(c.create()));
        QVERIFY2(w, qPrintable(c.errorString()));
        w->show();
        QVERIFY(QTest::qWaitForWindowExposed(w.get()));
        for (const char *name : {"card", "plain", "way", "answer", "arrow"}) {
            const auto *i = w->findChild<QQuickItem *>(QLatin1String(name));
            QVERIFY(i);
            QStringList kinds;
            for (const QQuickItem *p = i; p; p = p->parentItem()) kinds << QLatin1String(p->metaObject()->className());
            QVERIFY2(mirrored(i), qPrintable(QString::fromLatin1(name) + QStringLiteral(": ") + kinds.join(QStringLiteral(" in "))));
        }
        QVERIFY(!mirrored(w->findChild<QQuickItem *>(QStringLiteral("tick"))));
    }

    /** The arrow keys go the way they point: swapped in a turned window (right is back
     *  in a mirrored row), as they are in an upright one and in an upright part. */
    void arrows()
    {
        QQmlComponent c(&m_engine);
        c.setData(R"(
import QtQuick
Window {
    width: 300; height: 100
    property bool upright: false
    property var heard: []
    Item { objectName: "row"; width: 100; height: 40; Keys.onPressed: (e) => heard.push(e.key) }
    Item { objectName: "held"; y: 50; width: 100; height: 40; property bool upright: true; Keys.onPressed: (e) => heard.push(e.key) }
}
)", QUrl(QStringLiteral("qrc:/turner-arrows.qml")));
        for (const bool upright : {false, true}) {
            QVariantMap initial{{QStringLiteral("upright"), upright}};
            std::unique_ptr<QQuickWindow> w(qobject_cast<QQuickWindow *>(c.createWithInitialProperties(initial)));
            QVERIFY2(w, qPrintable(c.errorString()));
            w->show();
            w->requestActivate();
            QVERIFY(QTest::qWaitForWindowActive(w.get()));
            for (const char *name : {"row", "held"}) {
                w->findChild<QQuickItem *>(QLatin1String(name))->forceActiveFocus();
                w->setProperty("heard", QVariantList());
                QTest::keyClick(w.get(), Qt::Key_Left);
                QTest::keyClick(w.get(), Qt::Key_Right);
                const bool swapped = !upright && qstrcmp(name, "row") == 0;
                const QVariantList want{swapped ? Qt::Key_Right : Qt::Key_Left, swapped ? Qt::Key_Left : Qt::Key_Right};
                const QVariantList heard = w->property("heard").toList();
                QCOMPARE(heard.size(), 2);
                QVERIFY2(heard[0].toInt() == want[0].toInt() && heard[1].toInt() == want[1].toInt(),
                         qPrintable(QStringLiteral("%1 in %2 window").arg(QLatin1String(name), upright ? QStringLiteral("an upright") : QStringLiteral("a turned"))));
            }
        }
    }

    void cleanupTestCase() { m_window.reset(); }
};

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "software");
    QGuiApplication app(argc, argv);
    TurnerTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "tst_turner.moc"
