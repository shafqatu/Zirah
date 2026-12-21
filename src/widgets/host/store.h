// ~/.config/zirah/widgets.json (src/widgets/CONTRACT.md): where each widget
// sits, which widgets from files were added and what was agreed for them, and
// the "Scripts on the bar" switch. Only the host writes it.
#pragma once

#include <QDate>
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
    QString file;                // the file it came from (its name only)
    QString when;                // "2026-12-21"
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
    bool scripts = false;

    QString nextId(const QString &widget) const;   // "zirah/clock#2"
    int countOf(const QString &widget) const;
    void removeWidget(const QString &widget);      // every placement of it
    Placement *find(const QString &id);

    // A widget id the store may hold: zirah/NAME, own/NAME, shared/NAME
    static bool isWidgetId(const QString &id);
    static bool isPlacementId(const QString &id);
};

} // namespace zirah::widgets
