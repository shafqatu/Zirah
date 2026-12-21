#include "testevents.h"

#include <QCoreApplication>
#include <QFile>
#include <QKeySequence>
#include <QPointer>
#include <QQuickWindow>
#include <QTextStream>
#include <QTimer>
#include <QtGui/qpa/qwindowsysteminterface.h>

namespace
{
using Sync = QWindowSystemInterface::SynchronousDelivery;

void mouse(QWindow *w, QPointF p, Qt::MouseButtons state, Qt::MouseButton button, QEvent::Type type)
{
    QWindowSystemInterface::handleMouseEvent<Sync>(w, p, w->mapToGlobal(p), state, button, type);
}

void key(QWindow *w, const QString &seq)
{
    const QKeyCombination combo = QKeySequence(seq)[0];
    const int k = int(combo.key());
    const Qt::KeyboardModifiers mods = combo.keyboardModifiers();
    QString text;
    if (!(mods & Qt::ControlModifier) && k == Qt::Key_Return) text = "\r";
    QWindowSystemInterface::handleKeyEvent<Sync>(w, QEvent::KeyPress, k, mods, text);
    QWindowSystemInterface::handleKeyEvent<Sync>(w, QEvent::KeyRelease, k, mods, text);
}

void play(QPointer<QWindow> w, QStringList steps)
{
    if (!w || steps.isEmpty()) return;
    const QString line = steps.takeFirst().trimmed();
    const QStringList f = line.split(' ', Qt::SkipEmptyParts);
    int next = 200;
    const QString op = f.value(0);
    auto num = [&](int i) { return f.value(i).toDouble(); };
    if (op == "wait") next = f.value(1).toInt();
    else if (op == "click" || op == "rclick") {
        const Qt::MouseButton b = op == "click" ? Qt::LeftButton : Qt::RightButton;
        const QPointF p(num(1), num(2));
        mouse(w, p, Qt::NoButton, Qt::NoButton, QEvent::MouseMove);
        mouse(w, p, b, b, QEvent::MouseButtonPress);
        mouse(w, p, Qt::NoButton, b, QEvent::MouseButtonRelease);
    } else if (op == "dclick") {
        const QPointF p(num(1), num(2));
        for (int i = 0; i < 2; ++i) {
            mouse(w, p, Qt::LeftButton, Qt::LeftButton, QEvent::MouseButtonPress);
            mouse(w, p, Qt::NoButton, Qt::LeftButton, QEvent::MouseButtonRelease);
        }
    } else if (op == "drag") {
        const QPointF a(num(1), num(2)), b(num(3), num(4));
        const int n = f.size() > 5 ? f.value(5).toInt() : 12;
        mouse(w, a, Qt::NoButton, Qt::NoButton, QEvent::MouseMove);
        mouse(w, a, Qt::LeftButton, Qt::LeftButton, QEvent::MouseButtonPress);
        for (int i = 1; i <= n; ++i) {
            // A little wave, so drawings aren't straight lines
            const qreal t = qreal(i) / n;
            const QPointF p = a + (b - a) * t + QPointF(0, f.size() > 6 ? f.value(6).toDouble() * ((i % 2) ? 1 : -1) : 0);
            mouse(w, p, Qt::LeftButton, Qt::NoButton, QEvent::MouseMove);
        }
        mouse(w, b, Qt::NoButton, Qt::LeftButton, QEvent::MouseButtonRelease);
    } else if (op == "key") key(w, f.value(1));
    else if (op == "type") {
        const QString text = line.mid(5);
        for (const QChar ch : text) {
            QWindowSystemInterface::handleKeyEvent<Sync>(w, QEvent::KeyPress, 0, Qt::NoModifier, QString(ch));
            QWindowSystemInterface::handleKeyEvent<Sync>(w, QEvent::KeyRelease, 0, Qt::NoModifier, QString(ch));
        }
    } else if (op == "shot") {
        if (auto *qw = qobject_cast<QQuickWindow *>(w.data())) qw->grabWindow().save(f.value(1));
    } else if (op == "quit") {
        QCoreApplication::quit();
        return;
    }
    QTimer::singleShot(next, [w, steps] { play(w, steps); });
}
}

namespace testevents
{
void playIfAsked(QWindow *window)
{
    const QString path = qEnvironmentVariable("ZIRAH_READER_TEST_EVENTS");
    if (path.isEmpty() || !window) return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return;
    QStringList steps;
    for (const QString &l : QString::fromUtf8(f.readAll()).split('\n'))
        if (!l.trimmed().isEmpty() && !l.trimmed().startsWith('#')) steps << l;
    QTimer::singleShot(1500, [w = QPointer<QWindow>(window), steps] { play(w, steps); });
}
}
