#pragma once
// Control Panel › Widgets & plugins (the canvas board WidgetsPlugins, step
// "Make your own"; src/widgets/CONTRACT.md): what was added, what each reads
// and where it may go online, the "Scripts on the bar" switch, a widget of
// one's own made from a template, and shared as a .zwidget file.
//
// The widget host (zirah-widgets, org.zirah.Widgets on the session bus) owns
// widgets.json; this page asks it for every change. When it isn't running the
// list comes from widgets.json and the folders, and only one's own widgets'
// files can be changed.
//
// WidgetPreview runs `zirah-widget-walled --preview DIR --out DIR`, which
// draws a widget in each of the six looks and in Urdu, while the editor is
// open. A widget that uses keys gets a courier from the host for it
// (PreviewCourier), so its pictures show real data, with the person's key,
// which neither this page nor the widget ever sees.
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class WidgetSettings : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(WidgetSettings)
    QML_SINGLETON
    // What was added: [{ widget, title, kind: zirah|own|shared, reads, online,
    // bar, placed, name (the folder's, own and shared), symbol (a kit symbol) }]
    Q_PROPERTY(QVariantList added READ added NOTIFY changed)
    Q_PROPERTY(bool scripts READ scripts NOTIFY changed)
    // The host answers: changes can be made
    Q_PROPERTY(bool hostRunning READ hostRunning NOTIFY changed)
    // The first answer (or the files) came in
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    // Keys for widgets (0.9.7): what the host says of each widget's keys
    // (Keys(), never a key): widget → [{ host, how, name, link, set, since,
    // ending, state: ok|missing|refused, days: 7 numbers, week, last }]
    Q_PROPERTY(QVariantMap keys READ keys NOTIFY keysChanged)

public:
    explicit WidgetSettings(QObject *parent = nullptr);

    QVariantList added() const { return m_added; }
    bool scripts() const { return m_scripts; }
    bool hostRunning() const { return m_hostRunning; }
    bool loaded() const { return m_loaded; }
    QVariantMap keys() const { return m_keys; }

    Q_INVOKABLE void refresh();
    /** The switch; "" or why not. The list changes when the host says so. */
    Q_INVOKABLE QString setScripts(bool on);
    /** Off the desktop and the bar (a shared one's folder is deleted, an own one's goes to the Trash). */
    Q_INVOKABLE QString remove(const QString &widget);
    /** The host opens "Add widgets" with the card for this .zwidget (a path or a file:// address). */
    Q_INVOKABLE QString addFile(const QString &pathOrUrl);
    /** .zwidget files in Downloads, Documents and Desktop, newest first: [{ value, label, sub }] */
    Q_INVOKABLE QVariantList widgetFiles() const;
    /** A new own widget from the template: { name, widget } or { why } */
    Q_INVOKABLE QVariantMap make(const QString &title);
    /** An own widget's folder as people read it: ~/.local/share/zirah/widgets/own/NAME */
    Q_INVOKABLE QString folderText(const QString &name) const;
    Q_INVOKABLE QString folderPath(const QString &name) const;
    Q_INVOKABLE QString read(const QString &name) const;
    /** Save an own widget's widget.qml; "" or why not */
    Q_INVOKABLE QString save(const QString &name, const QString &code);
    /** NAME.zwidget in Documents: { path, shown } or { why } */
    Q_INVOKABLE QVariantMap share(const QString &name);
    /** Ask the host for a widget's keys (keys[widget] when it answers) */
    Q_INVOKABLE void loadKeys(const QString &widget);
    /** Change…: the host's own key card; Remove key. "" or why not */
    Q_INVOKABLE QString askKey(const QString &widget, const QString &host);
    Q_INVOKABLE QString removeKey(const QString &widget, const QString &host);

    // What a widget.qml's root says, read as the host reads it (a plain text scan)
    static QStringList scanList(const QString &code, const QString &key);
    static QString scanTitle(const QString &code);
    static QString scanSymbol(const QString &code);
    static QString ownRoot();
    static QString sharedRoot();

signals:
    void changed();
    void keysChanged();
    // An answer from the host that came later: why something couldn't be done
    void failed(const QString &why);

private slots:
    // The host's Changed() (a slot: what D-Bus connects to)
    void hostChanged()
    {
        refresh();
        for (auto it = m_keys.cbegin(); it != m_keys.cend(); ++it) loadKeys(it.key());
    }

private:
    void callHost(const QString &method, const QVariantList &args, bool refreshAfter);
    void readFiles();
    void setList(const QJsonArray &list, bool scripts);
    void fillFromFolder(QVariantMap &row) const;

    QVariantList m_added;
    QVariantMap m_keys;
    bool m_scripts = false, m_hostRunning = false, m_loaded = false, m_sample = false;
    QTimer m_soon;
    QFileSystemWatcher m_watcher;
};

class WidgetPreview : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // The own widget drawn (its folder's NAME); "" draws nothing
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY nameChanged)
    // While false (the editor closed, the window hidden), nothing runs
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    // Bumped at each {"t":"drawn"}: the pictures are new
    Q_PROPERTY(int drawn READ drawn NOTIFY drawnChanged)
    // Where the pictures are (file:// address of the folder, with a slash at the end)
    Q_PROPERTY(QString folder READ folder NOTIFY nameChanged)
    // The last {"t":"error"}: { line, message }, or empty once it draws again
    Q_PROPERTY(QVariantMap error READ error NOTIFY errorChanged)
    // "" while it runs; else why there are no pictures
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)

public:
    explicit WidgetPreview(QObject *parent = nullptr);
    ~WidgetPreview() override;

    QString name() const { return m_name; }
    void setName(const QString &name);
    bool active() const { return m_active; }
    void setActive(bool on);
    int drawn() const { return m_drawn; }
    QString folder() const;
    QVariantMap error() const { return m_error; }
    QString problem() const { return m_problem; }

    static QString program();

signals:
    void nameChanged();
    void activeChanged();
    void drawnChanged();
    void errorChanged();
    void problemChanged();

private:
    void restart();
    void stop();
    void readLines();
    void setProblem(const QString &why);
    QString outDir() const;

    QString m_name;
    bool m_active = false;
    int m_drawn = 0, m_ends = 0;
    QVariantMap m_error;
    QString m_problem;
    QProcess *m_process = nullptr;
    QTimer m_again;
};
