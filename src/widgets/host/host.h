// The widget host, zirah-widgets (src/widgets/CONTRACT.md): where widgets sit
// (widgets.json), Zirah's own widgets drawn here, every other one in its own
// walled program, the bar scripts, the "Add widgets" sheet and the "Add …?"
// card, the D-Bus door org.zirah.Widgets, and the lines to and from the shell
// on stdin/stdout. Not the shell: no group, no compositor rights.
#pragma once

#include "store.h"

#include <QHash>
#include <QObject>
#include <QPoint>
#include <QSize>
#include <QPointer>
#include <QQmlEngine>
#include <QVariantList>
#include <QVariantMap>

class QFileSystemWatcher;
class QSocketNotifier;

namespace zirah::widgets {

class WalledWidget;
class BarScripts;

// One of Zirah's own widgets (zirah/ownwidgets.json, built in)
struct ZirahWidget {
    QString id, title, file;    // title in English (translated in the "Widgets" context); file in Zirah.WidgetHost
    int w = 300, h = 206;
    QStringList reads;          // what Feeds works on for it (feeds.h)
    QString readsWords;         // English, as title
    QString icon;               // a 24-unit line icon
    QVariantList menu;          // extra rows of its right-click menu: [{ name, label }]
};
const QList<ZirahWidget> &zirahWidgets();

class Host : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Host)
    QML_SINGLETON
    // Zirah's own widgets on the desktop, drawn here: [{ id, widget, file, screen, x, y }]
    Q_PROPERTY(QVariantList zirahPlaced READ zirahPlaced NOTIFY placedChanged)
    // What the sheet shows: [{ widget, title, kind, icon, reads, online, bar, placed, w, h }]
    Q_PROPERTY(QVariantList catalog READ catalog NOTIFY changed)
    Q_PROPERTY(bool sheetOpen READ sheetOpen NOTIFY sheetChanged)
    // The "Add …?" card: { title, file, reads, online, bar } or { error, file }; {} when none
    Q_PROPERTY(QVariantMap card READ card NOTIFY cardChanged)
    Q_PROPERTY(bool scripts READ scripts NOTIFY changed)
    // The screen the sheet opens on (the one with the pointer when asked, else the first)
    Q_PROPERTY(QString sheetScreen READ sheetScreen NOTIFY sheetChanged)
public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit Host(QObject *parent);
    ~Host() override;
    static Host *create(QQmlEngine *, QJSEngine *);
    static Host *instance();

    // Started by the shell: its lines on stdin; the host ends when they do
    void listenToShell();

    QVariantList zirahPlaced() const;
    QVariantList catalog() const;
    bool sheetOpen() const { return m_sheetOpen; }
    QVariantMap card() const { return m_card; }
    bool scripts() const { return m_store.scripts; }
    QString sheetScreen() const { return m_sheetScreen; }
    // Every read some placed widget needs (Feeds works only on these)
    QStringList wanted() const;

    Q_INVOKABLE void openSheet();
    Q_INVOKABLE void closeSheet();
    Q_INVOKABLE void addFile(const QString &path);
    Q_INVOKABLE void confirmAdd();
    Q_INVOKABLE void cancelAdd();
    // One more of it at the first free spot / where it was dropped; its placement id
    Q_INVOKABLE QString place(const QString &widget);
    Q_INVOKABLE QString placeAt(const QString &widget, const QString &screen, int x, int y);
    Q_INVOKABLE void moved(const QString &placement, const QString &screen, int x, int y);
    Q_INVOKABLE void removePlacement(const QString &placement);
    // Off the desktop and the bar; a shared one's folder deleted, an own one's to the Trash
    Q_INVOKABLE void remove(const QString &widget);
    Q_INVOKABLE void setScripts(bool on);
    Q_INVOKABLE void openControlPanel();
    // The look, from Theme (Main.qml): to every walled widget
    Q_INVOKABLE void setLook(const QVariantMap &look);
    // What Zirah knows ({ battery, computer, weather, calendar }): each walled widget its agreed part
    Q_INVOKABLE void setFeed(const QVariantMap &all);
    // A line for the shell from one of Zirah's own widgets drawn here (a BarItem or QuickTile)
    Q_INVOKABLE void zirahLine(const QString &widget, const QVariantMap &line);
    QString list() const;

signals:
    void placedChanged();
    void changed();
    void sheetChanged();
    void cardChanged();
    void wantedChanged();
    // The shell clicked a row or a tile of one of Zirah's own widgets drawn here
    void zirahRow(const QString &widget, const QString &row);
    void zirahTile(const QString &widget);

private:
    void readShell();
    void fromShell(const QByteArray &line);
    void toShell(const QVariantMap &line);
    void syncChildren();
    void watchOwn();
    void ownChanged(const QString &dir);
    void saveAndTell();
    QString titleOf(const QString &widget) const;
    QString dirOf(const QString &widget) const;
    QSize sizeOf(const QString &widget) const;
    QPoint freeSpot(const QString &screen, QSize size) const;
    QString primaryScreen() const;

    Store m_store;
    QHash<QString, QPointer<WalledWidget>> m_walled;   // placement → its program
    BarScripts *m_scripts = nullptr;
    QSocketNotifier *m_stdin = nullptr;
    QByteArray m_stdinBuffer;
    QFileSystemWatcher *m_ownWatch = nullptr;
    bool m_sheetOpen = false;
    QString m_sheetScreen;
    QVariantMap m_card;
    QString m_cardPath;
    QVariantMap m_look, m_feed;
};

// org.zirah.Widgets on the session bus
class WidgetsBus : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Widgets")
public:
    explicit WidgetsBus(Host *host);
public slots:
    void ShowSheet();
    void AddFile(const QString &path);
    void Place(const QString &widget);
    void Remove(const QString &widget);
    QString List();
    void SetScripts(bool on);
signals:
    void Changed();
private:
    Host *m_host;
};

} // namespace zirah::widgets
