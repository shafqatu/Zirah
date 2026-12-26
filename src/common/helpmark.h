#pragma once
// Help inside every Zirah app (docs/design.md "Zirah Help"): F1 opens
// Zirah Help at the app's own page, and "Show me on my screen" draws the
// professor's ring around the real button, in the app itself.
//
// The shell (src/shell/guide.h) says what to mark in ~/.config/zirah/mark.json,
// beside its settings, which every app already follows; the sealed apps, which
// have no session bus, read it there too:
//   {"app": "org.zirah.Files", "find": ["Older Versions…"], "kind": "ring", "n": 7, "until": 1765560000}
// `find`: words on the thing, most exact first. The app looks for them among
// what its windows show (a button's text, a row's title, the name a screen
// reader says), and keeps looking, so a menu is marked as soon as it opens.
// "Give it back@@the lent computer" is words the app shows with that note
// (qsTr("Give it back", "the lent computer")): looked for in their own translation.
// "#name" is an item by its objectName, for what has no words of its own (the
// chosen file in Files). Nothing is pressed or changed from here: it only draws. The file goes when
// the person is done; `until` ends a mark whose file stayed behind.
//
// Header only and part of zirahapp.cpp, so an app needs nothing for it. Three
// things it may set on its window:
//   property string helpFor: "page:displays"   what F1 is about, instead of the app
//   property bool helpLast: true               on an item: look in here last (Control Panel's sidebar)
//   property bool helpOff: true                F1 belongs to what's in the window (Terminal)
#include "askopener.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QObject>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#ifdef QT_DBUS_LIB
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#endif

namespace zirah
{
class HelpMark : public QObject
{
  public:
    explicit HelpMark(QQmlEngine *engine) : QObject(engine), m_engine(engine)
    {
        m_path = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/zirah/mark.json");
        m_tick.setInterval(300);
        connect(&m_tick, &QTimer::timeout, this, [this] { look(); });
        if (qGuiApp) qGuiApp->installEventFilter(this);
        QTimer::singleShot(0, this, [this] { read(); });
        // For tests (src/help/tests/marks.sh): says which of these the window has, then quits.
        // ZIRAH_MARKS='[["Text size"],["Output","Speakers"]]' ZIRAH_MARKS_DELAY=ms
        if (const QByteArray asked = qgetenv("ZIRAH_MARKS"); !asked.isEmpty())
            QTimer::singleShot(qMax(1500, qEnvironmentVariableIntValue("ZIRAH_MARKS_DELAY")), this, [asked] {
                for (const QJsonValue &one : QJsonDocument::fromJson(asked).array()) {
                    QStringList words;
                    for (const QJsonValue &w : one.toArray()) words << w.toString();
                    QQuickItem *got = nullptr;
                    int at = 0;
                    for (QWindow *w : QGuiApplication::topLevelWindows())
                        if (!got) got = find(qobject_cast<QQuickWindow *>(w), words, nullptr, &at);
                    const QRectF r = got ? got->mapRectToScene(QRectF(0, 0, got->width(), got->height())) : QRectF();
                    fprintf(stderr, "MARK %s | %s | %s %dx%d at %d,%d\n", got ? "yes" : "NO", qPrintable(words.join(QStringLiteral(" / "))),
                            got ? got->metaObject()->className() : "-", int(r.width()), int(r.height()), int(r.x()), int(r.y()));
                }
                QCoreApplication::exit(0);
            });
    }

    /** The settings folder changed (Appearance watches it). */
    void read()
    {
        QFile f(m_path);
        QJsonObject o;
        if (f.open(QIODevice::ReadOnly)) o = QJsonDocument::fromJson(f.read(4096)).object();
        if (o.value(QLatin1String("app")).toString() != QGuiApplication::desktopFileName()
            || o.value(QLatin1String("until")).toDouble() < double(QDateTime::currentSecsSinceEpoch())) {
            if (m_n != kOwn) stop();      // (the app's own ring isn't the shell's to end)
            return;
        }
        QStringList find;
        for (const QJsonValue &v : o.value(QLatin1String("find")).toArray())
            if (const QString word = v.toString().left(120); !word.isEmpty()) find << word;
        const int n = o.value(QLatin1String("n")).toInt();
        m_until = o.value(QLatin1String("until")).toDouble();
        if (n == m_n && find == m_find) return;
        stop();
        if (find.isEmpty()) return;
        m_n = n;
        m_find = find;
        m_kind = o.value(QLatin1String("kind")).toString(QStringLiteral("ring"));
        m_tick.start();
        look();
    }

    /** The app's own ring (Appearance.point, Files' guide), for a minute; none for no words. */
    void point(const QStringList &words)
    {
        stop();
        if (words.isEmpty()) return;
        m_n = kOwn;
        m_find = words;
        m_kind = QStringLiteral("ring");
        m_until = double(QDateTime::currentSecsSinceEpoch()) + 60;
        m_tick.start();
        look();
    }

  protected:
    bool eventFilter(QObject *object, QEvent *e) override
    {
        if (e->type() == QEvent::KeyPress) {
            auto *k = static_cast<QKeyEvent *>(e);
            if (k->key() == Qt::Key_F1 && k->modifiers() == Qt::NoModifier && !k->isAutoRepeat() && qobject_cast<QWindow *>(object)) {
                const QString app = QGuiApplication::desktopFileName();
                // Before anyone has a desktop there's no Help to open
                static const QStringList none{QStringLiteral("org.zirah.Help"), QStringLiteral("org.zirah.Terminal"), QStringLiteral("org.zirah.Welcome"),
                                              QStringLiteral("org.zirah.InstallZirah"), QStringLiteral("org.zirah.Greeter"), QStringLiteral("org.zirah.Lock")};
                if (app.startsWith(QLatin1String("org.zirah.")) && !none.contains(app) && !object->property("helpOff").toBool()) {
                    const QString own = object->property("helpFor").toString();
                    openHelp(own.isEmpty() ? QStringLiteral("app:") + app : own);
                    return true;
                }
            }
        } else if (e->type() == QEvent::MouseButtonRelease && m_item && m_at == 0 && object == m_item->window()) {
            const QPointF at = static_cast<QMouseEvent *>(e)->position();
            if (m_rect.contains(at)) pressed();
        }
        return QObject::eventFilter(object, e);
    }

  public:
    /** The first of these words a window shows: what to go around, or null. `at`: which word. */
    static QQuickItem *find(QQuickWindow *window, const QStringList &words, const QQuickItem *but = nullptr, int *at = nullptr, int upTo = -1)
    {
        if (!window || !window->isVisible()) return nullptr;
        if (QQuickItem *menu = openMenu(window->contentItem()))
            if (QQuickItem *in = findIn(menu, words, but, at, upTo)) return in;
        return findIn(window->contentItem(), words, but, at, upTo);
    }

  private:
    // A menu that's open (ui/ContextMenu.qml) comes before anything behind it with the same words
    static QQuickItem *openMenu(QQuickItem *root, int deep = 0)
    {
        for (QQuickItem *i : root->childItems()) {
            if (!i->isVisible()) continue;
            if (i->property("helpFirst").toBool()) return i;
            if (deep < 4)
                if (QQuickItem *in = openMenu(i, deep + 1)) return in;
        }
        return nullptr;
    }
    static QQuickItem *findIn(QQuickItem *root, const QStringList &words, const QQuickItem *but, int *at, int upTo)
    {
        for (int i = 0; i < words.size() && (upTo < 0 || i < upTo); ++i) {
            // "#name": an item its app named for this (a file in Files)
            const bool named = words.at(i).startsWith(u'#');
            // Help's pages have the words in English: in Urdu or Pashto the
            // app shows its translation of them (src/language), looked for first.
            // "Give it back@@the lent computer": words the app shows with that
            // note (qsTr's second argument) have a translation of their own
            const qsizetype note = named ? -1 : words.at(i).indexOf(QLatin1String("@@"));
            const QString english = note < 0 ? words.at(i) : words.at(i).left(note);
            QStringList forms{named ? english.mid(1) : plain(english)};
            if (!named) {
                const QByteArray source = english.toUtf8(), meaning = note < 0 ? QByteArray() : words.at(i).mid(note + 2).toUtf8();
                const QString shown = plain(QCoreApplication::translate("help", source.constData(), note < 0 ? nullptr : meaning.constData()));
                if (!shown.isEmpty() && shown != forms.first()) forms.prepend(shown);
            }
            for (const QString &word : std::as_const(forms)) {
                // A list of pages beside the page has the page's own words in it: last
                for (const bool all : {false, true}) {
                    for (const bool exact : {true, false}) {
                        int best = 0;
                        if (QQuickItem *in = search(root, word, named, exact, all, best, but)) {
                            if (at) *at = i;
                            return named ? in : whole(in);
                        }
                        if (named) break;
                    }
                }
            }
        }
        return nullptr;
    }

    static QString plain(const QString &text)
    {
        QString s = text.simplified();
        while (s.endsWith(u'…') || s.endsWith(u'.') || s.endsWith(u':') || s.endsWith(u'۔')) s.chop(1);
        return s.remove(u'&').replace(u'’', u'\'').toCaseFolded();
    }
    static bool seen(const QQuickItem *i) { return i->isVisible() && i->width() > 2 && i->height() > 2 && i->opacity() > 0.02; }

    static bool pressable(const QQuickItem *i)
    {
        const QMetaObject *m = i->metaObject();
        if (i->inherits("QQuickMouseArea") || m->indexOfSignal("clicked()") >= 0 || m->indexOfSignal("toggled()") >= 0 || m->indexOfSignal("toggled(bool)") >= 0
            || i->activeFocusOnTab())
            return true;
        for (const QQuickItem *c : i->childItems())
            if (c->inherits("QQuickMouseArea") && c->width() >= i->width() * 0.6 && c->isEnabled()) return true;
        return false;
    }

    // Every word a person can see or hear on it
    static bool says(const QQuickItem *i, const QString &word, bool exact)
    {
        auto same = [&](const QString &s) {
            if (s.isEmpty() || s.size() > 120) return false;
            const QString p = plain(s);
            // (its beginning: "Eject" for "Eject USB stick", never "Install" for "Installed")
            return exact ? p == word : word.size() > 3 && p.size() > word.size() && p.startsWith(word) && !p.at(word.size()).isLetterOrNumber();
        };
        const QMetaObject *m = i->metaObject();
        const bool typed = i->inherits("QQuickTextInput") || i->inherits("QQuickTextEdit");   // what the person wrote isn't a label
        for (const char *name : {"title", "label", "text", "tip", "name", "placeholder"}) {
            if (typed && qstrcmp(name, "text") == 0) continue;
            if (const int at = m->indexOfProperty(name); at >= 0 && m->property(at).metaType().id() == QMetaType::QString && same(m->property(at).read(i).toString()))
                return true;
        }
        for (const QObject *o : i->children())
            if (o->inherits("QQuickAccessibleAttached") && same(o->property("name").toString())) return true;
        return false;
    }

    static QQuickItem *search(QQuickItem *root, const QString &word, bool named, bool exact, bool all, int &best, const QQuickItem *but)
    {
        QQuickItem *found = nullptr;
        const QList<QQuickItem *> kids = root->childItems();
        for (QQuickItem *i : kids) {
            if (i == but || !i->isVisible() || i->opacity() < 0.02) continue;
            if (!all && i->property("helpLast").toBool()) continue;
            if (seen(i) && named && i->objectName() == word) { best = 2; return i; }
            if (seen(i) && !named && says(i, word, exact)) {
                const int score = pressable(i) ? 2 : 1;
                if (score > best) {
                    best = score;
                    found = i;
                    if (best == 2) return found;
                }
            }
            if (QQuickItem *in = search(i, word, named, exact, all, best, but)) {
                found = in;
                if (best == 2) return found;
            }
        }
        return found;
    }

    // What to go around: the control of a settings row, or the button a label is on
    static QQuickItem *whole(QQuickItem *i)
    {
        if (QByteArray(i->metaObject()->className()).startsWith("SettingRow")) {
            QQuickItem *control = nullptr;
            std::function<void(QQuickItem *)> in = [&](QQuickItem *p) {
                for (QQuickItem *c : p->childItems()) {
                    if (control) return;
                    if (seen(c) && !c->inherits("QQuickText") && pressable(c) && c->width() < i->width() * 0.7) control = c;
                    else in(c);
                }
            };
            in(i);
            return control ? control : i;
        }
        if (i->inherits("QQuickMouseArea") || pressable(i)) return i;
        const qreal room = i->window() ? i->window()->width() * i->window()->height() * 0.25 : 0;
        QQuickItem *p = i->parentItem();
        for (int up = 0; p && up < 4; ++up, p = p->parentItem()) {
            if (p->width() * p->height() > room || p->height() > 180) break;
            if (pressable(p)) return p;
        }
        return i;
    }

    void look()
    {
        if (m_until < double(QDateTime::currentSecsSinceEpoch())) { stop(); return; }
        if (m_item && (!m_item->window() || !m_item->window()->isVisible() || !seen(m_item))) letGo();
        // Nothing yet, or only a later choice: a menu that has opened since comes first
        if (!m_item || m_at > 0) {
            for (QWindow *w : QGuiApplication::topLevelWindows()) {
                int at = 0;
                if (QQuickItem *found = find(qobject_cast<QQuickWindow *>(w), m_find, m_mark, &at, m_item ? m_at : -1)) {
                    letGo();
                    m_at = at;
                    take(found);
                    break;
                }
            }
        } else if (QQuickItem *menu = openMenu(m_item->window()->contentItem()); menu && !menu->isAncestorOf(m_item)) {
            int at = 0;
            if (QQuickItem *found = findIn(menu, m_find, m_mark, &at, -1)) {
                letGo();
                m_at = at;
                take(found);
            }
        }
        place();
        tell();
    }

    // Where it is in the window, for the professor's card to keep off it (GuideHost.qml)
    void tell()
    {
        if (m_n == kOwn || m_rect == m_told) return;
        m_told = m_rect;
#ifdef QT_DBUS_LIB
        if (!qEnvironmentVariableIsSet("DBUS_SESSION_BUS_ADDRESS")) return;
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"),
                                                        QStringLiteral("org.zirah.Shell"), QStringLiteral("MarkPlaced"));
        m << m_n << int(m_rect.x()) << int(m_rect.y()) << int(m_rect.width()) << int(m_rect.height());
        QDBusConnection::sessionBus().asyncCall(m);
#endif
    }

    void take(QQuickItem *item)
    {
        m_item = item;
        m_view = nullptr;
        m_fresh = true;
        // Scrolled out of sight: into it, once
        for (QQuickItem *p = item->parentItem(); p; p = p->parentItem()) {
            if (!p->inherits("QQuickFlickable")) continue;
            auto *inside = p->property("contentItem").value<QQuickItem *>();
            const qreal tall = p->property("contentHeight").toReal(), top = p->property("contentY").toReal();
            if (inside && tall > p->height()) {
                const QRectF r = item->mapRectToItem(inside, QRectF(0, 0, item->width(), item->height()));
                if (r.top() < top + 16 || r.bottom() > top + p->height() - 16)
                    p->setProperty("contentY", qBound(0.0, r.center().y() - p->height() / 2, tall - p->height()));
                m_view = p;
                connect(p, SIGNAL(contentYChanged()), &m_soon, SLOT(start()));
            }
            break;
        }
        m_soon.setSingleShot(true);
        m_soon.setInterval(0);
        m_soon.disconnect(this);
        connect(&m_soon, &QTimer::timeout, this, [this] { place(); });
        if (!m_mark) {
            QQmlComponent c(m_engine);
            // (upright: false: in a language read from the right it turns round with
            // the window, as the window's own coordinates do (src/language/turner.cpp);
            // as a drawing it would be turned back)
            c.setData("import Zirah.Ui\nInkMark { property bool upright: false }", QUrl());
            m_mark = qobject_cast<QQuickItem *>(c.create());
            if (!m_mark) { qWarning("helpmark: %s", qPrintable(c.errorString())); stop(); return; }
            QQmlEngine::setObjectOwnership(m_mark, QQmlEngine::CppOwnership);
            m_mark->setZ(1e6);
            m_mark->setProperty("kind", m_kind);
        }
        m_mark->setParentItem(item->window()->contentItem());
    }

    void place()
    {
        if (!m_mark) return;
        QRectF r;
        if (m_item && m_item->window()) {
            r = m_item->mapRectToScene(QRectF(0, 0, m_item->width(), m_item->height()));
            // (a button has room around its words; words alone need some)
            if (m_item->inherits("QQuickText")) r.adjust(-9, -3, 9, 3);
            if (m_view) {
                // Scrolled away by the person: no ring over what's above or below the list
                const QRectF view = m_view->mapRectToScene(QRectF(0, 0, m_view->width(), m_view->height()));
                if (r.center().y() < view.top() || r.center().y() > view.bottom()) r = {};
            }
        }
        if (r == m_rect) return;
        m_rect = r;   // (where it is on the screen, for the shell)
        // In the window's own coordinates, turned round in a language read from the right
        const QQuickItem *room = m_mark->parentItem();
        m_mark->setProperty("target", r.isEmpty() || !room ? QRectF() : room->mapRectFromScene(r));
        if (m_fresh) { m_fresh = false; QMetaObject::invokeMethod(m_mark, "draw"); }
    }

    void letGo()
    {
        if (m_view) disconnect(m_view, nullptr, &m_soon, nullptr);
        m_view = nullptr;
        m_item = nullptr;
    }

    void stop()
    {
        m_tick.stop();
        letGo();
        m_n = 0;
        m_find.clear();
        m_rect = {};
        m_told = {};
        if (m_mark) {
            m_mark->setVisible(false);
            m_mark->deleteLater();
            m_mark = nullptr;
        }
    }

    // The person pressed what was marked: the shell's card moves on (apps on the
    // session bus; beside a sealed app the card waits for Next)
    void pressed()
    {
        if (m_n == kOwn) { QTimer::singleShot(0, this, [this] { if (m_n == kOwn) stop(); }); return; }
#ifdef QT_DBUS_LIB
        if (qEnvironmentVariableIsSet("DBUS_SESSION_BUS_ADDRESS")) {
            QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"),
                                                            QStringLiteral("org.zirah.Shell"), QStringLiteral("MarkPressed"));
            m << m_n;
            QDBusConnection::sessionBus().asyncCall(m);
        }
#endif
    }

    static constexpr int kOwn = -1;
    QQmlEngine *m_engine;
    QString m_path, m_kind = QStringLiteral("ring");
    QStringList m_find;
    int m_n = 0, m_at = 0;
    double m_until = 0;
    QTimer m_tick, m_soon;
    QPointer<QQuickItem> m_item, m_view, m_mark;
    QRectF m_rect, m_told;
    bool m_fresh = false;
};
}
