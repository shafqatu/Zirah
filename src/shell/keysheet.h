#pragma once
// The shortcut sheet (docs/design.md "The shortcut sheet"; ShortcutSheet.qml): hold
// Super five seconds and a drawn keyboard comes up, each key showing what it would
// do now; let go and it's gone. Super+/ keeps it open, to look one up by what
// it does.
//
//   - src/input-plugin counts the seconds and says what's held; nothing is kept
//     from apps or from Wayfire, so every key does what it always does, and
//     the sheet goes when one of its keys was pressed.
//   - With sticky keys Super is latched by a tap (a11ykeys.h): the seconds are
//     counted here then.
//   - What each key does is sheetkeys.h's: this person's own shortcuts, the
//     app's in front (appkeys.json) and the letters of the keyboard used.
//   - Held, the sheet doesn't take the keyboard. A click on a key does it too
//     (zirah-input/press; an app's own keys through the virtual keyboard).
//   - The view (a keyboard, or a list), how long to hold and whether it comes
//     at all are Control Panel › Keyboard & Mouse › Shortcuts
//     (sheet.view, sheet.hold in shell.json).
#include "sheetkeys.h"

#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

class KeySheet : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // "" away, "held" while Super is down, "kept" without it
    Q_PROPERTY(QString up READ up NOTIFY upChanged)
    // "keys" or "list"
    Q_PROPERTY(QString view READ view NOTIFY viewChanged)
    Q_PROPERTY(bool mac READ mac NOTIFY boardChanged)
    // The drawn keyboard: rows of { key, role, cap, width }
    Q_PROPERTY(QVariantList rows READ rows NOTIFY boardChanged)
    // What the keys do with the modifiers held: key → { word, full, pic, at }
    Q_PROPERTY(QVariantMap lit READ lit NOTIFY litChanged)
    Q_PROPERTY(QStringList mods READ mods NOTIFY litChanged)            // "ctrl", "alt", "shift"
    Q_PROPERTY(QVariantMap more READ more NOTIFY litChanged)            // modifier → how many keys it would light
    Q_PROPERTY(QStringList heldCaps READ heldCaps NOTIFY litChanged)    // "Super", "⇧"
    Q_PROPERTY(QStringList keepCaps READ keepCaps NOTIFY boardChanged)  // what keeps it open, after Super
    // Under the keyboard: { title, keys: [{ caps, full }], otherTitle, others }
    Q_PROPERTY(QVariantMap strip READ strip NOTIFY boardChanged)
    // The list: four columns of { title, rows: [{ at, full, pic, caps }] }
    Q_PROPERTY(QVariantList columns READ columns NOTIFY boardChanged)
    // What's lit, as a list, for a narrow screen
    Q_PROPERTY(QVariantList few READ few NOTIFY litChanged)
    // Finding one while it's kept open: what fits, by "at"
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(QVariantMap found READ found NOTIFY queryChanged)
    Q_PROPERTY(int hits READ hits NOTIFY queryChanged)
    // The first six of them, with Super among their keys
    Q_PROPERTY(QVariantList fitting READ fitting NOTIFY queryChanged)
    // Being drawn for a picture (main.cpp): words that don't fit are told
    Q_PROPERTY(bool picture READ picture CONSTANT)

public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit KeySheet(QObject *parent);
    ~KeySheet() override;
    static KeySheet *instance();
    static KeySheet *create(QQmlEngine *, QJSEngine *);

    QString up() const { return m_up; }
    QString view() const;
    bool mac() const { return m_kb.mac; }
    QVariantList rows() const { return m_rows; }
    QVariantMap lit() const { return m_lit; }
    QStringList mods() const;
    QVariantMap more() const { return m_more; }
    QStringList heldCaps() const;
    QStringList keepCaps() const;
    QVariantMap strip() const { return m_strip; }
    QVariantList columns() const { return m_columns; }
    QVariantList few() const { return m_few; }
    QString query() const { return m_query; }
    void setQuery(const QString &query);
    QVariantMap found() const { return m_found; }
    int hits() const { return m_hits; }
    QVariantList fitting() const { return m_fitting; }
    bool picture() const { return !qEnvironmentVariableIsEmpty("ZIRAH_SHELL_PICTURE"); }

    /** Super+/: keep it open without holding, or put it away. */
    Q_INVOKABLE void keep();
    Q_INVOKABLE void away();
    /** A click on Shift, Ctrl or Alt: as if held, or let go. */
    Q_INVOKABLE void toggleMod(const QString &mod);
    /** Do what's at "<modifiers>/<key>" (lit, few, the list) or "app/<n>". */
    Q_INVOKABLE void press(const QString &at);
    /** Enter in the field: the first that fits. */
    Q_INVOKABLE void pressFound();
    Q_INVOKABLE void setView(const QString &view);
    /** Control Panel's list of shortcuts. */
    Q_INVOKABLE void change();

    // The input plugin's word about Super held down (shell.cpp)
    void holdEvent(const QJsonObject &e);
    // Shown for a picture: "held", "kept", with "mac", "german", "ctrl", "app=…", "find=…"
    void sample(const QString &words);

signals:
    void upChanged();
    void viewChanged();
    void boardChanged();
    void litChanged();
    void queryChanged();

private:
    void show(const QString &how);
    void rebuild();        // the keyboard, the app or the shortcuts changed
    void relight();        // the modifiers changed
    void refind();
    void setMods(int mods);
    void stickyChanged();
    void doIt(const QString &does);
    QVariantMap described(const sheet::Item &item, int mods, const QString &key) const;

    QString m_up;
    sheet::Keyboard m_kb;
    sheet::Layers m_layers;
    sheet::App m_app;
    QString m_appId;
    QHash<QString, sheet::App> m_apps;
    QVariantList m_rows, m_columns, m_few, m_fitting;
    QVariantMap m_lit, m_more, m_strip, m_found;
    int m_mods = 0, m_hits = 0;
    QString m_query;
    QTimer m_sticky;       // Super latched by sticky keys: the same wait
    bool m_bySticky = false;
};
