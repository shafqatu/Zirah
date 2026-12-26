#pragma once
// Tips in a whole program (docs/design.md, "Tips"; src/ui/HoverTip.qml):
//  - a click, a key, a touch or the wheel puts every tip away (Theme.tipHush),
//    until the pointer leaves the control and comes back: a tip never stays
//    over the menu or the page a click opened;
//  - words cut short with "…" (a Text that is `truncated`) show in full in the
//    same tip after the pointer rests on them, without each label asking.
//
// Header only, no moc: zirahapp.cpp starts it for the apps, and
// caretrest.cpp for the shell, the lock screen and the sign-in screen.
#include <QCoreApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QHash>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QObject>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTextDocumentFragment>
#include <QTimer>
#include <algorithm>

namespace zirah
{
class TipWatch : public QObject
{
public:
    explicit TipWatch(QObject *parent) : QObject(parent)
    {
        m_rest.setSingleShot(true);
        QObject::connect(&m_rest, &QTimer::timeout, this, [this] { rested(); });
    }

    void start() { qApp->installEventFilter(this); }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        case QEvent::KeyPress:
        case QEvent::Wheel:
        case QEvent::TouchBegin:
        case QEvent::TabletPress:
            // (each window's own: the items' copies of the same event come after it)
            if (object->isWindowType()) hush(qobject_cast<QQuickWindow *>(object));
            break;
        case QEvent::MouseMove:
            if (auto *w = qobject_cast<QQuickWindow *>(object)) {
                const auto *e = static_cast<QMouseEvent *>(event);
                if (e->buttons() != Qt::NoButton) break;
                moved(w, e->scenePosition());
            }
            break;
        case QEvent::Leave:
            if (auto *w = qobject_cast<QQuickWindow *>(object)) {
                if (w == m_window) m_rest.stop();
                if (m_shown && m_shownIn == w) putAway();
            }
            break;
        case QEvent::Hide:
            if (object->isWindowType() && object == m_shownIn.data()) putAway();
            break;
        default:
            break;
        }
        return false;
    }

private:
    static QQmlEngine *engineOf(QQuickWindow *w)
    {
        QQmlEngine *engine = w ? qmlEngine(w) : nullptr;
        if (!engine && w && !w->contentItem()->childItems().isEmpty()) engine = qmlEngine(w->contentItem()->childItems().first());
        return engine;
    }
    // Zirah.Ui's Theme of the window's engine (asked once per engine: this runs on every move)
    QObject *themeOf(QQuickWindow *w)
    {
        QQmlEngine *engine = engineOf(w);
        if (!engine) return nullptr;
        if (engine != m_engine) {
            m_engine = engine;
            m_theme = engine->singletonInstance<QObject *>("Zirah.Ui", "Theme");
        }
        return m_theme;
    }

    void hush(QQuickWindow *w)
    {
        m_rest.stop();
        if (m_shown) putAway();
        QObject *theme = themeOf(w);
        if (theme && theme->property("tipsBusy").toInt() > 0)
            theme->setProperty("tipHush", theme->property("tipHush").toInt() + 1);
    }

    void moved(QQuickWindow *w, QPointF at)
    {
        if (m_shown && m_target) {
            // still on the words: the tip stays
            if (m_shownIn == w && m_target->contains(m_target->mapFromScene(at))) return;
            putAway();
        }
        m_window = w;
        m_at = at;
        QObject *theme = themeOf(w);
        const int wait = theme ? theme->property("tipWait").toInt() : 600;
        // (a little after the controls' own tips: one of those has the say)
        m_rest.start((wait > 0 ? wait : 600) + 40);
    }

    // Under the pointer, from the top: the first truncated Text, unless
    // something drawn (a card, a menu, a picture) covers it there first.
    // 1: found, 0: nothing here, -1: covered (stop looking)
    static int find(QQuickItem *item, QPointF at, QQuickItem **found)
    {
        if (!item->isVisible() || item->opacity() < 0.05) return 0;
        const QPointF p = item->mapFromScene(at);
        const bool inside = item->contains(p);
        if (item->clip() && !inside) return 0;
        QList<QQuickItem *> kids = item->childItems();
        std::stable_sort(kids.begin(), kids.end(), [](QQuickItem *a, QQuickItem *b) { return a->z() < b->z(); });
        for (auto it = kids.crbegin(); it != kids.crend(); ++it) {
            const int r = find(*it, at, found);
            if (r != 0) return r;
        }
        if (!inside) return 0;
        if (item->inherits("QQuickText")) {
            if (item->property("truncated").toBool() && !item->property("text").toString().isEmpty()) {
                *found = item;
                return 1;
            }
            return 0;
        }
        // A filled rectangle or a picture covers what is under it
        if (item->inherits("QQuickRectangle")) {
            const QColor c = item->property("color").value<QColor>();
            if (c.alphaF() > 0.5) return -1;
        } else if (item->inherits("QQuickImage") || item->inherits("QQuickTextEdit") || item->inherits("QQuickTextInput")) {
            return -1;
        }
        return 0;
    }

    void rested()
    {
        QQuickWindow *w = m_window;
        if (!w || !w->isVisible()) return;
        QQuickItem *text = nullptr;
        if (find(w->contentItem(), m_at, &text) != 1 || !text) return;
        // A control's own tip is showing (or shown elsewhere, as the top bar's are): it
        // has the say. A HoverTip is drawn on the window's top layer but stays its
        // control's object, so it's looked for among the drawn children.
        const auto layer = w->contentItem()->childItems();
        for (QQuickItem *t : layer)
            if (t != m_tip && t->objectName() == QLatin1String("zirahTip")
                && t->property("shown").toBool() && t->property("hovered").toBool()) return;
        QQuickItem *tip = tipFor(w);
        if (!tip) return;
        QString words = text->property("text").toString();
        // (formatted words: their letters only)
        if (text->property("textFormat").toInt() != 0 /* Text.PlainText */ && words.contains(QLatin1Char('<')))
            words = QTextDocumentFragment::fromHtml(words).toPlainText();
        words = words.simplified();
        if (words.isEmpty()) return;
        tip->setProperty("target", QVariant::fromValue(text));
        tip->setProperty("text", words);
        tip->setProperty("hovered", true);
        QMetaObject::invokeMethod(tip, "showNow");
        m_shown = true;
        m_shownIn = w;
        m_target = text;
    }

    void putAway()
    {
        if (m_tip) m_tip->setProperty("hovered", false);
        m_shown = false;
        m_target = nullptr;
    }

    // One tip of its own for each window, made the first time it's needed
    QQuickItem *tipFor(QQuickWindow *w)
    {
        if (QQuickItem *have = m_tips.value(w)) return m_tip = have;
        QQmlEngine *engine = engineOf(w);
        if (!engine) return nullptr;
        QQmlComponent component(engine);
        component.loadFromModule("Zirah.Ui", "HoverTip");
        auto *tip = qobject_cast<QQuickItem *>(component.create());
        if (!tip) return nullptr;
        tip->setParent(w->contentItem());
        tip->setParentItem(w->contentItem());
        m_tips.insert(w, tip);
        return m_tip = tip;
    }

    QTimer m_rest;
    QPointer<QQmlEngine> m_engine;
    QPointer<QObject> m_theme;
    QPointer<QQuickWindow> m_window;
    QPointF m_at;
    bool m_shown = false;
    QPointer<QQuickWindow> m_shownIn;
    QPointer<QQuickItem> m_target;
    QPointer<QQuickItem> m_tip;
    QHash<QQuickWindow *, QPointer<QQuickItem>> m_tips;
};

// For Q_COREAPP_STARTUP_FUNCTION: the application object isn't whole yet
// when that runs, so the watch starts with its event loop
inline void watchTipsSoon()
{
    QCoreApplication *app = QCoreApplication::instance();
    QTimer::singleShot(0, app, [app] {
        if (!qobject_cast<QGuiApplication *>(app)) return;   // a program without windows
        (new TipWatch(app))->start();
    });
}
}   // namespace zirah
