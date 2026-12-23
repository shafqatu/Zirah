// ~/.config/zirah/widgets.json (src/widgets/CONTRACT.md): where each widget
// sits, which widgets from files were added and what was agreed for them, and
// the "Scripts on the bar" switch. Only the host writes it.
#pragma once

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

namespace zirah::widgets {

struct Placement {
    QString id;        // "zirah/clock#1"
    QString widget;    // "zirah/clock"
    QString screen;    // "DP-1"
    int x = 0, y = 0;  // top-left, logical pixels from the screen's top-left
};

struct Added {
    QString title;
    QStringList reads, online;   // what the person agreed to
    QStringList keys;            // the keys it may use: "HOST HOW [LINK]" (src/widgets/net/rules.h)
    QString file;                // the file it came from (its name only)
    QString when;                // "2026-12-21"
};

// What can be shown about a widget's key for one site (never the key)
struct KeyUse {
    QString set;            // "2026-12-23": when it was given; "" while there's none
    QString ending;         // its last four characters, for a key of 16 or more
    QString last;           // "2026-12-23T17:17:02": the last request with it
    bool refused = false;   // the site said 401 to it
    QMap<QString, int> days;   // "2026-12-23" → requests with it, the last seven days
    void count(const QDateTime &when);
    QList<int> week(const QDate &today) const;   // 7 numbers, oldest first
};

class Store {
public:
    // The file (ZIRAH_WIDGETS_CONFIG for tests, else ~/.config/zirah/widgets.json)
    static QString path();
    // The folders: ~/.local/share/zirah/widgets/{own,shared}, …/bar-scripts
    static QString ownDir();
    static QString sharedDir();
    static QString scriptsDir();

    void load();
    bool save() const;

    QList<Placement> placed;
    QMap<QString, Added> added;   // "shared/NAME" → what was agreed
    QMap<QString, QMap<QString, KeyUse>> keys;   // widget → host → its key's use
    // The id a widget's keyring items carry besides its name: a new one each
    // time a widget is added or its keys forgotten, so a widget added again
    // under an old name never finds the old one's keys
    QMap<QString, QString> keyIds;               // widget → id
    QList<QPair<QString, QString>> forget;       // (widget, id) whose items the keyring still holds (tried again at start)
    static bool isKeyId(const QString &id);
    bool scripts = false;

    QString nextId(const QString &widget) const;   // "zirah/clock#2"
    int countOf(const QString &widget) const;
    void removeWidget(const QString &widget);      // every placement of it (its keys: the host's)
    Placement *find(const QString &id);

    // A widget id the store may hold: zirah/NAME, own/NAME, shared/NAME
    static bool isWidgetId(const QString &id);
    static bool isPlacementId(const QString &id);
};

} // namespace zirah::widgets
