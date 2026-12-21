#pragma once
// The widget host (src/widgets, CONTRACT.md) as the shell sees it: a child
// program started here with nothing of the shell's (no descriptors, not its
// group, a clean environment), which tells the shell on its stdout what the
// plugins want on the top bar and in Quick settings. The shell only keeps
// those values, checked (pluginitems.h), and draws them itself: no code of a
// plugin or a widget ever runs in the shell.
#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QQmlEngine>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

class QProcess;
class QTimer;

class PluginHost : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Plugins)
    QML_SINGLETON
    // "plugin:<id>" → { id, from, symbol, text, head, sub, rows }
    Q_PROPERTY(QVariantMap items READ items NOTIFY itemsChanged)
    // The ids of items(), in the order they first came ("plugin:<id>")
    Q_PROPERTY(QStringList itemIds READ itemIds NOTIFY itemsChanged)
    // "plugin:<id>" → the plugin's name, for the arranging and Control Panel (kept after it goes)
    Q_PROPERTY(QVariantMap names READ names NOTIFY itemsChanged)
    Q_PROPERTY(QVariantMap symbols READ symbols NOTIFY itemsChanged)
    // The item whose menu is open (PluginMenu.qml)
    Q_PROPERTY(QString menuFor READ menuFor WRITE setMenuFor NOTIFY menuForChanged)
    // Quick settings tiles: { id, from, symbol, text, sub, on }
    Q_PROPERTY(QVariantList tiles READ tiles NOTIFY tilesChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)

public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit PluginHost(QObject *parent);
    ~PluginHost() override;
    // One for the whole shell: QML's and main.cpp's
    static PluginHost *create(QQmlEngine *, QJSEngine *);
    static PluginHost *instance();

    QVariantMap items() const { return m_items; }
    QStringList itemIds() const { return m_order; }
    QVariantMap names() const { return m_names; }
    QVariantMap symbols() const { return m_symbols; }
    QString menuFor() const { return m_menuFor; }
    void setMenuFor(const QString &id)
    {
        if (id == m_menuFor) return;
        m_menuFor = id;
        emit menuForChanged();
    }
    QVariantList tiles() const;
    bool running() const;

    /** A row of a plugin item's menu was clicked (its name goes to the plugin, nothing more). */
    Q_INVOKABLE void pick(const QString &barId, const QString &row);
    /** A plugin's Quick settings tile was clicked. */
    Q_INVOKABLE void clickTile(const QString &id);
    /** "Add widgets…": the desktop's menu, Super+W. */
    Q_INVOKABLE void showSheet();
    /** Control Panel › Widgets & plugins (a plugin menu's last row). */
    Q_INVOKABLE void openSettings();

    /** Starts the host (main.cpp, once the shell's own windows are up). */
    void start();

signals:
    void itemsChanged();
    void tilesChanged();
    void runningChanged();
    void menuForChanged();

private:
    void launch();
    void readLines();
    void take(const QByteArray &line);
    void ended();
    void send(const QVariantMap &line);
    void forgetAll();
    void loadPictureSamples();

    QProcess *m_process = nullptr;
    QTimer *m_restart = nullptr;
    QByteArray m_buffer;
    QVariantMap m_items;
    QStringList m_order;
    QVariantMap m_names;
    QVariantMap m_symbols;
    QString m_menuFor;
    QList<QVariantMap> m_tiles;
    QList<qint64> m_ends;          // when the host ended, for giving up
    QElapsedTimer m_second;
    int m_linesThisSecond = 0;
    bool m_wanted = false;
};
