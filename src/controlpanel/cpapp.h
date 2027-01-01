#pragma once
// The Control Panel app: its window, the shell's settings (asked of the
// running shell over D-Bus, so the shell stays the one owner of
// ~/.config/zirah/shell.json), and small actions the pages share.
#include <QObject>
#include <QQmlEngine>
#include <QJsonValue>
#include <QVariantMap>

class QQmlApplicationEngine;

class ControlPanelApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(ControlPanel)
    QML_SINGLETON
    Q_PROPERTY(QString startPage READ startPage CONSTANT)
    Q_PROPERTY(bool offerNonFree READ offerNonFree WRITE setOfferNonFree NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap about READ about CONSTANT)
    Q_PROPERTY(bool nightLightAvailable READ nightLightAvailable CONSTANT)
    // How the window was last left: "grid" (everything on one page) or "list"
    // (a page with every item in a sidebar), and the page it showed last
    Q_PROPERTY(QString view READ view WRITE setView NOTIFY viewChanged)
    Q_PROPERTY(QString lastPage READ lastPage WRITE setLastPage NOTIFY viewChanged)
    // Sharing & Casting became Remote access and Casting (0.9.14): a note on
    // both pages until it's closed, for someone who had used Control Panel
    // before (not on a fresh install, nor for a new user)
    Q_PROPERTY(bool splitNote READ splitNote NOTIFY viewChanged)

  public:
    static ControlPanelApp *instance();
    static ControlPanelApp *create(QQmlEngine *, QJSEngine *);
    static void setStartPage(const QString &page);

    QString startPage() const;
    bool offerNonFree() const { return m_offerNonFree; }
    void setOfferNonFree(bool on);
    QVariantMap about() const;
    QString view() const { return m_view; }
    void setView(const QString &view);
    QString lastPage() const { return m_lastPage; }
    void setLastPage(const QString &page);
    bool splitNote() const { return m_splitNote; }
    Q_INVOKABLE void closeSplitNote();
    bool nightLightAvailable() const;

    // The shell's settings
    Q_INVOKABLE void setTheme(const QString &name);
    Q_INVOKABLE void setAccent(const QString &color);
    Q_INVOKABLE void setEffects(const QString &level);
    Q_INVOKABLE void setReduceMotion(bool on);
    Q_INVOKABLE void setDark(bool on);
    Q_INVOKABLE void setDockPosition(const QString &position);
    Q_INVOKABLE void setFonts(const QString &ui, const QString &mono);
    Q_INVOKABLE void setTextSize(const QString &size);
    Q_INVOKABLE void setNightLight(bool on);
    Q_INVOKABLE void setWallpaper(const QString &theme, const QString &value);
    /** Pictures in Pictures, Downloads and Desktop to offer as wallpapers: [{ path, name, folder }] */
    Q_INVOKABLE QVariantList pictures() const;
    // Your own wallpapers (~/.local/share/zirah/wallpapers)
    Q_PROPERTY(int wallpapersRevision READ wallpapersRevision NOTIFY wallpapersChanged)
    int wallpapersRevision() const { return m_wallpapersRevision; }
    Q_INVOKABLE QVariantList ownWallpapers() const;
    /** Copy pictures (paths or file:// URLs) into your wallpapers; returns {added: [paths], error} */
    Q_INVOKABLE QVariantMap addWallpapers(const QVariantList &paths);
    Q_INVOKABLE QString removeWallpaper(const QString &path);
    Q_INVOKABLE void setSlideshow(const QString &interval, const QString &source);
    /** The top bar: style, activity, size, meter.NAME (on/off), item.NAME (symbol/reading/hidden). */
    Q_INVOKABLE void setTopBar(const QString &key, const QString &value);
    // Arrange the top bar on the bar itself (the shell's ArrangeTopBar); false without a shell
    Q_INVOKABLE bool arrangeTopBar();
    /** Desktop & Dock, Accessibility, Language & Region (Appearance.prefs): "" or why not */
    Q_INVOKABLE QString setPref(const QString &key, const QVariant &value);
    /** The apps kept in the dock, in order: [{id, icon}] (for Desktop & Dock's picture) */
    Q_INVOKABLE QVariantList dockApps() const;
    /** From the shell: "off", "on", "unsupported", or "" without a shell. */
    Q_INVOKABLE QString nightLightStatus() const;

    /** Start a Zirah tool (Task Manager…) by its desktop id. Returns "" or why not. */
    Q_INVOKABLE QString openApp(const QString &desktopId);
    /** The same, with arguments; when the app has no desktop file, its PROGRAM
     *  (AI Assistant › History › Past answers: zirah-ask --history). */
    Q_INVOKABLE QString openAppWith(const QString &desktopId, const QStringList &args, const QString &program);
    /** Memory in use now, apps and the system together, in GB (/proc/meminfo) */
    Q_INVOKABLE double memoryInUse() const;
    /** Ask the shell to uninstall an app (its dialog asks, with the administrator's password). */
    Q_INVOKABLE QString uninstall(const QString &desktopId);
    Q_INVOKABLE void openFolder(const QString &path);
    Q_INVOKABLE void copyText(const QString &text);
    /** Save text as a file in Documents; returns where, or "" if it couldn't. */
    Q_INVOKABLE QString saveText(const QString &fileName, const QString &text);

    /** The page the D-Bus ShowPage() call asked for (another start of the app). */
    void requestPage(const QString &page) { emit pageRequested(page); }

  signals:
    void settingsChanged();
    void pageRequested(const QString &page);
    void wallpapersChanged();
    void viewChanged();

  private:
    explicit ControlPanelApp(QObject *parent = nullptr);
    void shell(const QString &method, const QVariantList &args, const QString &key, const QJsonValue &value);
    bool m_offerNonFree = true;
    QString m_view = "grid";
    QString m_lastPage;
    bool m_splitNote = false;
    int m_wallpapersRevision = 0;
};
