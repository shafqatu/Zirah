#pragma once
// The text caret rests: 10 s after the last key, click or touch in a program,
// every caret in it stops blinking and stays lit, and the next one starts the
// blinking again (docs/design.md, "Less power and less memory", option 4).
// Terminal has done the same since 9 December 2026 (terminalview.cpp).
//
// A blinking caret is a redraw twice a second for as long as a field has the
// keyboard: with a graphics card the whole window is redrawn each time, and
// Control Panel's search box alone kept 9 % of a core busy, and Wayfire 10 %
// (measured 25 Dec 2026). Qt's TextInput and TextEdit follow the flash time
// as it changes (QStyleHints::cursorFlashTimeChanged); a caret a program
// draws itself can follow it too, through Qt.styleHints.cursorFlashTime
// (src/calculator's).
//
// Header only, no moc: zirahapp.cpp starts it for the apps, and
// caretrest.cpp for the shell, the lock screen and the sign-in screen.
#include <QCoreApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QObject>
#include <QStyleHints>
#include <QTimer>

namespace zirah
{
class CaretRest : public QObject
{
public:
    static constexpr int kAwakeMs = 10000;

    explicit CaretRest(QObject *parent) : QObject(parent)
    {
        m_rest.setSingleShot(true);
        m_rest.setInterval(kAwakeMs);
        QObject::connect(&m_rest, &QTimer::timeout, this, [this] { rest(); });
    }

    void start()
    {
        m_flash = QGuiApplication::styleHints()->cursorFlashTime();
        if (m_flash <= 0) return;            // the carets don't blink anyway
        qApp->installEventFilter(this);
        m_rest.start();
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::KeyPress:
        case QEvent::MouseButtonPress:
        case QEvent::TouchBegin:
        case QEvent::InputMethod:
        case QEvent::TabletPress:
            wake();
            break;
        default:
            break;
        }
        return false;
    }

private:
    void wake()
    {
        if (m_resting) {
            m_resting = false;
            QGuiApplication::styleHints()->setCursorFlashTime(m_flash);
        }
        m_rest.start();
    }

    void rest()
    {
        m_resting = true;
        QGuiApplication::styleHints()->setCursorFlashTime(0);
    }

    QTimer m_rest;
    int m_flash = 0;
    bool m_resting = false;
};

// For Q_COREAPP_STARTUP_FUNCTION: the application object isn't whole yet
// when that runs, so the rest starts with its event loop
inline void restCaretsSoon()
{
    QCoreApplication *app = QCoreApplication::instance();
    QTimer::singleShot(0, app, [app] {
        if (!qobject_cast<QGuiApplication *>(app)) return;   // a program without windows
        (new CaretRest(app))->start();
    });
}
}   // namespace zirah
