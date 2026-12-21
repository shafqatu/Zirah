#pragma once
// Password boxes stay password boxes for the typing service (docs/design.md
// "Typing"). Qt 6.8's text-input-v3 (qwaylandtextinputv3.cpp) sends a text
// box's content type only when it differs from the last one it sent, but the
// compositor resets it each time a text box is entered (the protocol's
// enable). So a second password box in a row (the shell's administrator card
// asked twice, a dialog's password after another) reached Fcitx as plain
// text: with Pinyin or Mozc on, the password was composed in the clear, with
// candidates, and the first Enter only committed it (sealed test 8 Dec).
// Each time a password box (hidden or sensitive text) takes the focus, one
// hint that changes nothing for a password (prefer Latin) flips, so its
// content type differs from the last one sent and Qt sends it again; Fcitx
// then types plain letters there (AllowInputMethodForPassword=False).
// Call once, after the QGuiApplication exists.
#include <QCoreApplication>
#include <QGuiApplication>
#include <QInputMethodQueryEvent>
#include <QVariant>

namespace zirah {

inline void keepPasswordBoxesPrivate()
{
    static bool done = false;
    if (done || !qGuiApp || qGuiApp->platformName() != QLatin1String("wayland"))
        return;
    done = true;
    QObject::connect(qGuiApp, &QGuiApplication::focusObjectChanged, qGuiApp, [](QObject *object) {
        if (!object)
            return;
        QInputMethodQueryEvent query(Qt::ImEnabled | Qt::ImHints);
        QCoreApplication::sendEvent(object, &query);
        if (!query.value(Qt::ImEnabled).toBool())
            return;
        const auto hints = Qt::InputMethodHints(query.value(Qt::ImHints).toInt());
        if (!(hints & (Qt::ImhHiddenText | Qt::ImhSensitiveData)))
            return;
        // Text items in Qt Quick and Widgets both call it inputMethodHints
        const QVariant own = object->property("inputMethodHints");
        if (!own.isValid())
            return;
        static bool flip = false;
        flip = !flip;
        auto set = own.value<Qt::InputMethodHints>();
        set.setFlag(Qt::ImhPreferLatin, flip);
        object->setProperty("inputMethodHints", QVariant::fromValue(set));
    });
}

}   // namespace zirah
