#pragma once
// The app's side of "every command findable" (src/ui/CommandList.qml): each
// window's commands are its own, shown in its slim row (menu words, the menu
// button, F10) since 0.9.7, when the menus left the top bar; nothing goes out
// of the app for them. What's left here is for development:
//
// For the check (scripts/check-commands.py): ZIRAH_COMMANDS_DUMP=/path.json
// writes every list, every keyboard shortcut and every button that names a
// command, ZIRAH_COMMANDS_DELAY ms (2500) after start, then quits. For
// pictures (with ZIRAH_SNAPSHOT): ZIRAH_COMMANDS_SHOW="view" opens the first
// window's card at a menu after a second, "view:zoom" searching for words;
// ZIRAH_COMMANDS_RUN="sidebar" runs that command of its list then, and
// ZIRAH_COMMANDS_KEYS="Down Down Return" (or "Down,Down,Return") presses those keys in that window after
// it, a fifth of a second apart (to the part with the keyboard: not the window's
// Shortcuts, which only the real keyboard reaches).
// And Zirah.Ui's CommandHub is told where Help is (Appearance).
//
// Header only and part of zirahapp.cpp (registerAppTypes), so an app needs
// nothing for it.
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJSValue>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QKeySequence>
#include <QPointer>
#include <QQmlEngine>
#include <QQmlListReference>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSaveFile>
#include <QTimer>
#include <QWindow>

namespace zirah
{
class CommandBridge : public QObject
{
  public:
    /** `host` has openHelp(about) and reportProblem() (Appearance). */
    CommandBridge(QQmlEngine *engine, QObject *host) : QObject(engine), m_engine(engine), m_host(host)
    {
        hub();
        // (once the windows are made, the module is there: Help's place for F1)
        QTimer::singleShot(0, this, [this] { hub(); });
        if (const QString show = qEnvironmentVariable("ZIRAH_COMMANDS_SHOW"); !show.isEmpty()) {
            QTimer::singleShot(1000, this, [this, show] {
                const QList<QObject *> all = lists();
                if (!all.isEmpty())
                    QMetaObject::invokeMethod(all.first(), "open", Q_ARG(QVariant, QVariant::fromValue<QObject *>(nullptr)), Q_ARG(QVariant, true),
                                              Q_ARG(QVariant, show.section(u':', 0, 0)), Q_ARG(QVariant, show.section(u':', 1)));
            });
        }
        if (const QString run = qEnvironmentVariable("ZIRAH_COMMANDS_RUN"); !run.isEmpty()) {
            QTimer::singleShot(1000, this, [this, run] {
                const QList<QObject *> all = lists();
                if (!all.isEmpty()) QMetaObject::invokeMethod(all.first(), "run", Q_ARG(QVariant, run));
            });
        }
        if (const QString keys = qEnvironmentVariable("ZIRAH_COMMANDS_KEYS"); !keys.isEmpty()) {
            const QStringList each = QString(keys).replace(u',', u' ').split(u' ', Qt::SkipEmptyParts);
            for (qsizetype i = 0; i < each.size(); ++i)
                QTimer::singleShot(1300 + 200 * int(i), this, [this, key = each.at(i)] {
                    const QList<QObject *> all = lists();
                    auto *window = all.isEmpty() ? nullptr : qobject_cast<QWindow *>(windowOf(all.first()));
                    const QKeySequence seq(key);
                    if (!window || seq.isEmpty()) return;
                    const QKeyCombination combo = seq[0];
                    QKeyEvent press(QEvent::KeyPress, combo.key(), combo.keyboardModifiers());
                    QKeyEvent release(QEvent::KeyRelease, combo.key(), combo.keyboardModifiers());
                    QGuiApplication::sendEvent(window, &press);
                    QGuiApplication::sendEvent(window, &release);
                });
        }
        if (const QString dump = qEnvironmentVariable("ZIRAH_COMMANDS_DUMP"); !dump.isEmpty()) {
            const int delay = qEnvironmentVariableIntValue("ZIRAH_COMMANDS_DELAY");
            QTimer::singleShot(delay > 0 ? delay : 2500, this, [this, dump] {
                writeDump(dump);
                QCoreApplication::exit(0);   // (not quit(): a window that refuses to close would keep it running)
            });
        }
    }

  private:
    // Zirah.Ui's CommandHub (once the module is there), told where Help is
    QObject *hub()
    {
        if (m_hub || !m_engine) return m_hub;
        m_hub = m_engine->singletonInstance<QObject *>(QStringLiteral("Zirah.Ui"), QStringLiteral("CommandHub"));
        if (!m_hub) return nullptr;
        m_hub->setProperty("host", QVariant::fromValue<QObject *>(m_host));
        // Help › Report a Problem… only once problem reports can go somewhere
        const QFileInfo receiver(QStringLiteral("/usr/share/zirah/problems/receiver"));
        m_hub->setProperty("canReport", receiver.isFile() && receiver.size() > 0);
        return m_hub;
    }
    QList<QObject *> lists()
    {
        QList<QObject *> out;
        if (!hub()) return out;
        QQmlListReference ref(m_hub, "lists");
        for (qsizetype i = 0; i < ref.count(); ++i)
            if (QObject *o = ref.at(i)) out << o;
        return out;
    }
    static QObject *windowOf(QObject *list)
    {
        const QVariant v = list->property("window");
        return v.metaType() == QMetaType::fromType<QJSValue>() ? v.value<QJSValue>().toQObject() : v.value<QObject *>();
    }


    static QVariantMap collect(QObject *list, bool withWindow)
    {
        QVariant got;
        QMetaObject::invokeMethod(list, "collect", Qt::DirectConnection, Q_RETURN_ARG(QVariant, got), Q_ARG(QVariant, withWindow));
        if (got.metaType() == QMetaType::fromType<QJSValue>()) got = got.value<QJSValue>().toVariant();
        return got.toMap();
    }

    // ---- the check's dump ----
    static QJsonArray sequencesOf(const QVariant &v)
    {
        QJsonArray out;
        if (!v.isValid() || v.isNull()) return out;
        if (v.metaType().id() == QMetaType::Int || v.metaType().id() == QMetaType::UInt) {
            for (const QKeySequence &k : QKeySequence::keyBindings(QKeySequence::StandardKey(v.toInt())))
                out.append(k.toString(QKeySequence::PortableText));
        } else if (v.metaType() == QMetaType::fromType<QKeySequence>()) {
            out.append(v.value<QKeySequence>().toString(QKeySequence::PortableText));
        } else if (const QString text = v.toString(); !text.isEmpty()) {
            out.append(QKeySequence(text).toString(QKeySequence::PortableText));
        }
        return out;
    }
    static void walk(QObject *o, QJsonArray &shortcuts, QJsonArray &buttons, QSet<QObject *> &seen)
    {
        if (!o || seen.contains(o)) return;
        seen.insert(o);
        if (o->inherits("QQuickShortcut")) {
            QJsonArray seq;
            auto add = [&seq](const QJsonArray &more) {
                for (const QJsonValue &one : more)
                    if (!one.toString().isEmpty() && !seq.contains(one)) seq.append(one);
            };
            add(sequencesOf(o->property("sequence")));
            for (const QVariant &v : o->property("sequences").toList()) add(sequencesOf(v));
            if (!seq.isEmpty())
                shortcuts.append(QJsonObject{{QStringLiteral("sequences"), seq}, {QStringLiteral("enabled"), o->property("enabled").toBool()}});
        }
        if (auto *item = qobject_cast<QQuickItem *>(o)) {
            const QVariant command = item->property("command");
            if (command.metaType().id() == QMetaType::QString && !command.toString().isEmpty())
                buttons.append(QJsonObject{{QStringLiteral("id"), command.toString()}, {QStringLiteral("visible"), item->isVisible()}});
            for (QQuickItem *c : item->childItems()) walk(c, shortcuts, buttons, seen);
        }
        for (QObject *c : o->children()) walk(c, shortcuts, buttons, seen);
    }
    void writeDump(const QString &path)
    {
        QJsonArray found, shortcuts, buttons;
        int windows = 0;
        for (QWindow *w : QGuiApplication::topLevelWindows()) {
            auto *qw = qobject_cast<QQuickWindow *>(w);
            if (!qw || !qw->isVisible()) continue;
            ++windows;
            QSet<QObject *> seen;
            walk(qw, shortcuts, buttons, seen);
            walk(qw->contentItem(), shortcuts, buttons, seen);
        }
        for (QObject *l : lists()) {
            const QVariantMap all = collect(l, true);
            QJsonArray entries;
            for (const QVariant &v : all.value(QStringLiteral("entries")).toList()) {
                const QVariantMap e = v.toMap();
                QJsonObject o;
                for (const char *key : {"id", "menu", "label", "shortcut", "reason", "words"})
                    if (const QString s = e.value(QLatin1String(key)).toString(); !s.isEmpty()) o.insert(QLatin1String(key), s);
                if (e.value(QStringLiteral("separator")).toBool()) o.insert(QStringLiteral("separator"), true);
                if (e.value(QStringLiteral("checked")).metaType().id() == QMetaType::Bool) o.insert(QStringLiteral("checked"), e.value(QStringLiteral("checked")).toBool());
                o.insert(QStringLiteral("enabled"), e.value(QStringLiteral("enabled"), true).toBool());
                // The keys as Qt reads them (for the check: "Ctrl+−" is Ctrl+-)
                if (QString k = e.value(QStringLiteral("shortcut")).toString(); !k.isEmpty())
                    o.insert(QStringLiteral("keys"), QKeySequence(k.replace(QChar(0x2212), u'-')).toString(QKeySequence::PortableText));
                QJsonArray sub;
                for (const QVariant &sv : e.value(QStringLiteral("submenu")).toList())
                    if (const QString id = sv.toMap().value(QStringLiteral("id")).toString(); !id.isEmpty()) sub.append(id);
                if (!sub.isEmpty()) o.insert(QStringLiteral("submenu"), sub);
                entries.append(o);
            }
            const QJsonArray menus = QJsonArray::fromVariantList(all.value(QStringLiteral("menus")).toList());
            found.append(QJsonObject{{QStringLiteral("app"), all.value(QStringLiteral("app")).toString()},
                                     {QStringLiteral("menus"), menus}, {QStringLiteral("entries"), entries}});
        }
        const QJsonObject out{{QStringLiteral("app"), QGuiApplication::desktopFileName()}, {QStringLiteral("windows"), windows},
                              {QStringLiteral("lists"), found}, {QStringLiteral("shortcuts"), shortcuts}, {QStringLiteral("buttons"), buttons}};
        QSaveFile f(path);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(out).toJson(QJsonDocument::Indented));
            f.commit();
        }
    }

    QPointer<QQmlEngine> m_engine;
    QPointer<QObject> m_host;
    QPointer<QObject> m_hub;
};
}
