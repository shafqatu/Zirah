#pragma once
// What each key of a keyboard layout types, for the screen keyboards (the
// shell's, src/shell/OnScreenKeyboard.qml, and the lock screen's): read from
// the layout itself with xkbcommon, both levels, so any layout gets its own
// letters (0.9.6, the board "ScreenKeyboard"; docs/design.md "The screen
// keyboard types the language you chose").
//
//   KeyFaces.faces("pk", "urd-crulp") → { rtl: true, keys: { "AD01": { code: 24,
//       base: "ق", shift: "ْ", baseSym: 1494, shiftSym: …, dead: false }, … } }
//   KeyFaces.layoutOf("keyboard-pk-urd-crulp") → { layout: "pk", variant: "urd-crulp" }
//
// Keys are named as xkb names them (TLDE, AE01…AE12, AD01…AD12, BKSL,
// AC01…AC11, AB01…AB10), by their place on the keyboard, not their letter.
// Dead keys (de, fr) show their accent and are marked dead.
#include <QHash>
#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class KeyFaces : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    explicit KeyFaces(QObject *parent = nullptr);
    ~KeyFaces() override;

    /** The faces of a layout and variant ("us" when it can't be read) */
    Q_INVOKABLE QVariantMap faces(const QString &layout, const QString &variant = QString());
    /** A way of typing's layout: Fcitx's "keyboard-LAYOUT[-VARIANT]"; others type through "us" */
    Q_INVOKABLE QVariantMap layoutOf(const QString &inputMethod) const;
    /** Joins an accent (a dead key's keysym) to a letter, as one character when Unicode has one */
    Q_INVOKABLE QString compose(int deadSym, const QString &letter) const;

private:
    struct xkb_context *m_xkb = nullptr;
    QHash<QString, QVariantMap> m_cache;
};
