#pragma once
// Zirah Whiteboard as a whole: the open board, the settings
// (~/.config/zirah/whiteboard.json), recent boards, exports, the picture
// picker's folders, and the D-Bus service org.zirah.Whiteboard that
// Screenshot's "Send to Whiteboard" (and `zirah-whiteboard --add-picture`) use.
#include "aibridge.h"
#include "aiconnect.h"
#include "board.h"
#include "canvas.h"
#include "share.h"

#ifdef QT_DBUS_LIB
#include <QDBusContext>
#endif
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QStringList>
#include <QVariantMap>
#include <utility>

namespace Wb
{
class WhiteboardApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(WhiteboardApp)
    QML_SINGLETON
    Q_PROPERTY(Wb::Board *board READ board CONSTANT)
    Q_PROPERTY(Wb::Share *share READ share CONSTANT)
    Q_PROPERTY(Wb::Policy *policy READ policy CONSTANT)     // the organization's settings (policy.h)
    Q_PROPERTY(Wb::AiBridge *ai READ ai CONSTANT)           // AI apps on the board (aibridge.h)
    Q_PROPERTY(Wb::AiConnect *aiApps READ aiApps CONSTANT)  // Connect to AI… (aiconnect.h)
    Q_PROPERTY(Wb::Canvas *canvas READ canvas WRITE setCanvas NOTIFY canvasChanged)
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList recentBoards READ recentBoards NOTIFY recentChanged)
    Q_PROPERTY(QString handFont READ handFont CONSTANT)
    Q_PROPERTY(QString boardsFolder READ boardsFolder CONSTANT)

  public:
    static WhiteboardApp *instance();
    static QString settingsFile();   // where Whiteboard keeps one's settings (the last board…)
    static WhiteboardApp *create(QQmlEngine *, QJSEngine *);

    Board *board() const { return m_board; }
    Share *share() const { return m_share; }
    AiBridge *ai() const { return m_ai; }
    AiConnect *aiApps() const { return m_aiApps; }
    Policy *policy() const { return Policy::instance(); }
    Canvas *canvas() const { return m_canvas; }
    void setCanvas(Canvas *c);
    QVariantMap settings() const { return m_settings; }
    QVariantList recentBoards() const;
    QString handFont() const;
    QString boardsFolder() const { return Board::boardsFolder(); }

    // Start-up: a board from the command line, or the last one
    void start(const QString &openPath, const QStringList &pictures, bool fresh);

    Q_INVOKABLE void set(const QString &key, const QVariant &value);
    Q_INVOKABLE bool newBoard(const QString &templateName = QString());
    Q_INVOKABLE bool openBoard(const QString &path);
    Q_INVOKABLE QVariantList allBoards() const;
    Q_INVOKABLE bool addPicture(const QString &path);       // to the open board, in the middle of the view
    Q_INVOKABLE bool pictureHasBoard(const QString &path) const;
    Q_INVOKABLE void showInFiles(const QString &path) const;      // Files; the Finder in the Mac app
    Q_INVOKABLE void olderVersions(const QString &path) const;   // Files, at this board's older versions
    Q_INVOKABLE QVariantList pictureFolders() const;
    Q_INVOKABLE QVariantList picturesIn(const QString &folder) const;
    Q_INVOKABLE QVariantMap exportInfo(const QVariantMap &options) const;
    Q_INVOKABLE QVariantMap exportBoard(const QVariantMap &options);
    /** Print: the board (or its frames, one to a page) on the print sheet's paper ({paper, landscape}); the PDF's path or "". */
    Q_INVOKABLE QString printPdf(const QVariantMap &options);
    Q_INVOKABLE QString when(const QString &path) const;   // "Today, 15:10"
    Q_INVOKABLE void saveNow();
    Q_INVOKABLE QString takePendingLink() { return std::exchange(m_pendingLink, QString()); }

  signals:
    void canvasChanged();
    void settingsChanged();
    void recentChanged();
    void toast(const QString &text, const QString &path);   // path: Show in Files
    void raiseRequested();
    void joinRequested(const QString &link);   // a shared board's link was opened

  private:
    explicit WhiteboardApp(QObject *parent = nullptr);
    void loadSettings();
    void endSharing();
    void writeSettings();
    void remember(const QString &path);

    Share *m_share = nullptr;
    AiBridge *m_ai = nullptr;
    AiConnect *m_aiApps = nullptr;
    QString m_ownBoard;
    QString m_pendingLink;   // a guest's own board, set aside while on someone else's
    Board *m_board = nullptr;
    QPointer<Canvas> m_canvas;
    QVariantMap m_settings;
    QList<QByteArray> m_pendingPictures;   // read at once: the sender may delete the file
    QString m_settingsPath;
};

#ifdef QT_DBUS_LIB   // not in the Mac app, which has no session bus
// org.zirah.Whiteboard on the session bus
class Service : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Whiteboard")

  public:
    explicit Service(WhiteboardApp *app);
    bool registerOnBus();

  public slots:
    Q_SCRIPTABLE bool AddPicture(const QString &path);
    Q_SCRIPTABLE bool Open(const QString &path);
    Q_SCRIPTABLE void NewBoard();
    Q_SCRIPTABLE void Activate();

  private:
    WhiteboardApp *m_app;
};
#endif
}
