#pragma once
// What the shortcut sheet shows (keysheet.h; docs/design.md "The shortcut
// sheet"): which key does what with Super and the modifiers held now, in short
// words for a key cap and in full for a list. Worked out here from
//   - the desktop's shortcuts as this person has them (common/shortcuts.h and
//     wayfire.ini; Control Panel › Shortcuts changes them),
//   - the shortcuts of the app in front (appkeys.json),
//   - the keyboard used: its letters, a Mac's keys (what ⌘ does there is
//     src/input-plugin's plan_for(); macLayers() says the same), one more key
//     beside Shift on most keyboards outside the US.
// No drawing and no shell in here, so tests/tst_sheetkeys.cpp can check it.
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

namespace sheet {

// The modifiers held with Super
enum Mod { Ctrl = 1, Alt = 2, Shift = 4 };

struct Item {
    QString id;      // the shortcut's name (shortcuts.h), or "app/<n>"
    QString word;    // on its key
    QString full;    // in a list, and for the screen reader
    QString pic;     // SheetPic.qml: "app:<desktop id>", "face", "pic:<name>" or ""
    QString group;   // in the list: open, win, all, screen, app; "" not listed
    QString also;    // more words it's found by
    QString does;    // "keys:<super> KEY_T", "action:search", "type:ctrl+c", "keep"
    int rank = 0;    // the list's order; of several keys for one thing the first
};
using Layer = QHash<QString, Item>;   // key ("KEY_T") → what it does
using Layers = QMap<int, Layer>;      // modifiers held → its layer

// The keyboard used, as zirah-input/keyboard tells it
struct Keyboard {
    bool mac = false;                 // ⌘ as on a Mac
    bool iso = false;
    QHash<QString, QString> letters;  // "KEY_Q" → "q"
    static Keyboard fromJson(const QJsonObject &o);
    bool german() const;
    bool french() const;
    // What's written on a key or a modifier ("super", "ctrl", "alt", "shift")
    QString cap(const QString &key) const;
    // The key that types this ("z" is KEY_Y on a German keyboard)
    QString keyFor(const QString &letter) const;
};

// An app's own shortcuts (appkeys.json)
struct AppKey { QString combo, full, word, also; };
struct App { QString title; QList<AppKey> keys; };
QHash<QString, App> readApps(const QByteArray &json, QString *error = nullptr);
App appFor(const QHash<QString, App> &apps, const QString &appId);
bool isTerminal(const QString &appId);

// The bindings of everything the sheet knows, by id: shortcuts.h's and the
// options below that aren't in Control Panel's list (quarters of the screen …)
QStringList ids();
QString optionOf(const QString &id);   // "grid/slot_tl", "" for an app shortcut

Layers layersFor(const Keyboard &kb, const QHash<QString, QString> &bindings, const App &app, bool terminal);

// The keys drawn, row by row. Widths are in keys; every row is 15 wide.
struct Key {
    QString key;     // "KEY_Q", or "" when it's only drawn
    QString role;    // super, ctrl, alt, shift (the first of each can be clicked: "ctrl", the other is "ctrl2")
    QString cap;
    double width = 1;
};
QList<QList<Key>> rowsFor(const Keyboard &kb);

// Keys for a list: {"⇧", "T"}
QStringList capsFor(const Keyboard &kb, int mods, const QString &key);
QStringList capsForCombo(const Keyboard &kb, const QString &combo);   // "Ctrl+Shift+N"
// The first keys of a binding that don't need Super: Alt+Tab, Print
QStringList withoutSuper(const Keyboard &kb, const QString &binding);

// For Typing::pressKeys: "Ctrl+PageUp" → "ctrl+Page_Up"
QString typed(const QString &combo);

struct Row { Item item; int mods = 0; QString key; };
// Every shortcut once, in the list's order
QList<Row> listOf(const Layers &layers);

// Every word typed starts a word of this one
bool fits(const QString &query, const QString &words);
bool fits(const QString &query, const Item &item);

}   // namespace sheet
