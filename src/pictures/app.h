#pragma once
// Zirah Pictures (canvas boards PicturesView and PicturesEdit): what the
// window shows and does. One picture at a time from a folder (FolderModel);
// Info reads its details (meta.h); the ⋯ menu's actions (rename, Trash with
// Undo, copy, wallpaper, open with, show in Files, print, turn); and the
// editor (EditSession). One copy runs, as the D-Bus service org.zirah.Pictures.
#include <QDBusContext>
#include <QImage>
#include <QObject>
#include <QQmlEngine>
#include <QVariantMap>

#include "editsession.h"
#include "folder.h"

namespace Pictures
{
class PicturesApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(PicturesApp)
    QML_SINGLETON
    Q_PROPERTY(QString path READ path NOTIFY currentChanged)
    Q_PROPERTY(QString name READ name NOTIFY currentChanged)
    Q_PROPERTY(QString suffix READ suffix NOTIFY currentChanged)
    Q_PROPERTY(int index READ index NOTIFY currentChanged)
    Q_PROPERTY(FolderModel *folder READ folder CONSTANT)
    Q_PROPERTY(QVariantMap info READ info NOTIFY infoChanged)            // the Info panel (readInfo first)
    Q_PROPERTY(bool canTurn READ canTurn NOTIFY currentChanged)
    Q_PROPERTY(bool canEdit READ canEdit NOTIFY currentChanged)
    Q_PROPERTY(QString lastTrashed READ lastTrashed NOTIFY trashChanged)
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap demo READ demo CONSTANT)                      // --screenshot: theme, dark, step
    Q_PROPERTY(EditSession *editor READ editor CONSTANT)
    Q_PROPERTY(QString picturesFolder READ picturesFolder CONSTANT)

  public:
    static PicturesApp *instance();
    static PicturesApp *create(QQmlEngine *, QJSEngine *);

    QString path() const { return m_path; }
    QString name() const;
    QString suffix() const;
    int index() const;
    FolderModel *folder() const { return m_folder; }
    QVariantMap info() const { return m_info; }
    bool canTurn() const;
    bool canEdit() const { return !m_path.isEmpty(); }
    QString lastTrashed() const { return m_lastTrashedName; }
    QVariantMap settings() const { return m_settings; }
    QVariantMap demo() const { return m_demo; }
    void setDemo(const QVariantMap &d) { m_demo = d; }
    EditSession *editor() const { return m_editor; }
    QString picturesFolder() const;
    static void setPersist(bool on);

    // ---- going through pictures ----
    Q_INVOKABLE bool open(const QString &path);
    // A list of pictures from anywhere (an album, found ones), at this one; the arrows go through the list
    Q_INVOKABLE void openList(const QString &title, const QStringList &paths, const QString &path);
    Q_INVOKABLE void go(int index);
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void first();
    Q_INVOKABLE void last();
    Q_INVOKABLE QString neighbour(int delta) const;     // the path `delta` away, wrapping
    Q_INVOKABLE void setSort(const QString &by);

    // ---- Info ----
    Q_INVOKABLE void readInfo();                         // fills `info` for the current picture (background)
    Q_INVOKABLE QString removeLocation(bool copy);       // in the file, or a copy beside it
    Q_INVOKABLE QString removeAllDetails(bool copy);
    Q_INVOKABLE QString mapLink() const;                 // OpenStreetMap at the location ("" without one)
    Q_INVOKABLE QString showOnMap();                     // hands the link to the web browser

    // ---- the ⋯ menu ----
    Q_INVOKABLE QString rename(const QString &newBaseName);
    Q_INVOKABLE QString trash();
    Q_INVOKABLE QString undoTrash();
    Q_INVOKABLE void copyPicture(const QImage &shown);   // the frame shown, full size
    Q_INVOKABLE void copyPath();
    Q_INVOKABLE QString setWallpaper();
    Q_INVOKABLE void showInFiles(const QString &path = QString());
    Q_INVOKABLE void olderVersions();   // Files, at this picture's older versions
    Q_INVOKABLE QVariantList openWithApps() const;       // [{id, name, icon}]
    Q_INVOKABLE QString openWith(const QString &appId);
    Q_INVOKABLE QString openInPaint();
    Q_INVOKABLE QString saveFrame(const QImage &frame, int index);   // a moving picture's frame, as a PNG beside it
    Q_INVOKABLE QString turn(const QString &how);        // right left half across updown
    /**
     * Print: the pictures laid out as a PDF for Zirah's print sheet (src/common/print), made
     * off the window's thread; printPdfReady(path, full, error) follows. full: whole pictures
     * (to print), else smaller ones (the sheet's preview).
     */
    Q_INVOKABLE void makePrintPdf(const QStringList &paths, const QVariantMap &options, bool full);
    /** Remember the print sheet's paper and layout for next time. */
    Q_INVOKABLE void printed(const QVariantMap &options);
    Q_INVOKABLE int printPages(int pictures, const QString &layout) const;
    Q_INVOKABLE QVariantList formats() const;            // the Formats sheet: [{group, kinds: [{name, opens, saves}]}]

    // ---- settings ----
    Q_INVOKABLE void set(const QString &key, const QVariant &value);

  signals:
    void currentChanged();
    void infoChanged();
    void trashChanged();
    void settingsChanged();
    void printPdfReady(const QString &path, bool full, const QString &error);
    void toast(const QString &title, const QString &text, const QString &action);
    void openRequested(const QStringList &paths);
    void raiseRequested();
    void pictureChanged(const QString &path);            // changed on disk (turned, details removed)

  private:
    explicit PicturesApp(QObject *parent = nullptr);
    void setCurrent(const QString &path);
    void loadSettings();
    void saveSettings();
    FolderModel *m_folder;
    EditSession *m_editor;
    QString m_path;
    QVariantMap m_info;
    quint64 m_infoTicket = 0;
    QVariantMap m_settings;
    QVariantMap m_demo;
    QString m_lastTrashedFrom, m_lastTrashedTo, m_lastTrashedName;
    quint64 m_printTicket = 0;
};

class Service : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Pictures")

  public:
    explicit Service(PicturesApp *app);
    bool registerOnBus();

  public slots:
    Q_SCRIPTABLE bool Open(const QStringList &paths);
    Q_SCRIPTABLE void Activate();

  private:
    PicturesApp *m_app;
};
}
