#pragma once
// What Zirah Contacts' window needs besides zirah-pim (which keeps the
// people): the file dialogs' last folder, pictures cut to a circle before
// they're saved, and starting Mail's, Calendar's and Nearby Share's windows.
#include <QObject>
#include <QQmlEngine>
#include <QVariantMap>

class ContactsApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Contacts)
    QML_SINGLETON
    Q_PROPERTY(QString lastFolder READ lastFolder NOTIFY lastFolderChanged)
    Q_PROPERTY(QString homeFolder READ homeFolder CONSTANT)

  public:
    static ContactsApp *instance();
    static ContactsApp *create(QQmlEngine *, QJSEngine *);

    QString lastFolder() const;
    QString homeFolder() const;
    Q_INVOKABLE void setLastFolder(const QString &path);
    /** ~/Documents for /home/alex/Documents. */
    Q_INVOKABLE QString displayPath(const QString &path) const;
    Q_INVOKABLE QString fileName(const QString &path) const;
    /** {w, h} of a picture given as base64, {} when it isn't one. */
    Q_INVOKABLE QVariantMap pictureSize(const QString &base64) const;
    /**
     * The square the circle shows (`view` pixels wide, the picture zoomed by
     * `zoom` over the cover size and moved by dx, dy), as a 512-pixel JPEG in base64.
     */
    Q_INVOKABLE QString crop(const QString &base64, qreal zoom, qreal dx, qreal dy, qreal view) const;
    /** The picture in the theme's look for the editor (look: "mono" one bit, "muted"), as PNG base64, 600 pixels at most. */
    Q_INVOKABLE QString styled(const QString &base64, const QString &look) const;
    /** Start Mail's, Calendar's or Nearby Share's window (only those). */
    Q_INVOKABLE bool launch(const QString &program, const QStringList &args) const;
    // "Take one…": Zirah Camera's one-picture sheet (zirah-camera --take). Contacts never
    // gets the camera, only the picture kept: pictureTaken(path) when there is one
    Q_INVOKABLE void takePicture(const QString &forName);
    // The taken picture, once read, is removed (it waits in Zirah Camera's runtime folder)
    Q_INVOKABLE void forgetTaken(const QString &path);

  signals:
    void pictureTaken(const QString &path);
    void takeFailed(const QString &why);
    void lastFolderChanged();

  private:
    explicit ContactsApp(QObject *parent = nullptr);
    QString m_lastFolder;
};
