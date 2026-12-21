#pragma once
// Zirah Scan as a whole: what it was started for (a scanner Control Panel
// picked, a PDF open in Zirah Reader that the pages go back into), its
// remembered choices (where scans are saved, PDF or pictures), and small
// helpers for QML. Other apps (Files, Zirah Reader) start through zirah-open,
// which checks what's asked (src/common/askopener.h).
#include <QObject>
#include <QQmlEngine>
#include <QSettings>
#include <QVariantList>
#include <QVariantMap>

class ScanApp : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Where a scan is saved (a folder); Documents at first
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY settingsChanged)
    // "pdf" (one file) or "pictures" (a folder, one picture a page)
    Q_PROPERTY(QString saveAs READ saveAs WRITE setSaveAs NOTIFY settingsChanged)
    // "png" or "jpeg", for pictures
    Q_PROPERTY(QString pictureType READ pictureType WRITE setPictureType NOTIFY settingsChanged)
    Q_PROPERTY(QString lastFolder READ lastFolder WRITE setLastFolder NOTIFY settingsChanged)   // the file chooser's
    // Started from Zirah Reader's Scan with a PDF open: {token, title, pages, page, signed}; {} otherwise
    Q_PROPERTY(QVariantMap forReader READ forReader NOTIFY forReaderChanged)
    // The scanner asked for (Control Panel's Scan… on a scanner's card); "" none
    Q_PROPERTY(QString deviceHint READ deviceHint NOTIFY deviceHintChanged)
    Q_PROPERTY(QVariantMap testOptions READ testOptions CONSTANT)
    // The usual places to save in: [{path, label}] (Documents, Pictures, Desktop, the home folder)
    Q_PROPERTY(QVariantList places READ places CONSTANT)

  public:
    static ScanApp *instance();
    static ScanApp *create(QQmlEngine *, QJSEngine *);
    /** What the first start asked for (its arguments, as request() takes them), and test switches. */
    static void setStart(const QStringList &args, const QVariantMap &testOptions);

    QString folder() const;
    void setFolder(const QString &folder);
    QString saveAs() const;
    void setSaveAs(const QString &kind);
    QString pictureType() const;
    void setPictureType(const QString &type);
    QString lastFolder() const;
    void setLastFolder(const QString &folder);
    QVariantMap forReader() const { return m_forReader; }
    QString deviceHint() const { return m_deviceHint; }
    QVariantMap testOptions() const;
    QVariantList places() const;

    /** A start's arguments (the first, or a later one handed over): --device HINT, or
     *  --for=TOKEN --pages=N --page=P --signed=0|1 --title=TITLE (from zirah-open scan-into). */
    void request(const QStringList &args);

    Q_INVOKABLE QString displayPath(const QString &path) const;
    // "Documents", "Pictures", "Desktop", "Home", or the folder's own name
    Q_INVOKABLE QString folderLabel(const QString &path) const;
    Q_INVOKABLE QString folderOf(const QString &path) const;
    Q_INVOKABLE QString fileName(const QString &path) const;
    Q_INVOKABLE QString baseName(const QString &path) const;
    Q_INVOKABLE QString join(const QString &folder, const QString &name) const;
    Q_INVOKABLE bool exists(const QString &path) const;
    // "Scan 21 Dec 2026 17.30", not taken in `folder` yet as a PDF or a folder
    Q_INVOKABLE QString suggestedName(const QString &folder) const;
    // A size for people: "820 KB", "3.4 MB"
    Q_INVOKABLE QString sizeText(qint64 bytes) const;

    /** Files, at the file (selected in its folder) or folder. */
    Q_INVOKABLE void showInFiles(const QString &path) const;
    /** A saved PDF in Zirah Reader; "" or why not. */
    Q_INVOKABLE QString openInReader(const QString &path) const;
    /** A saved picture in its default app (Zirah Pictures); "" or why not. */
    Q_INVOKABLE QString openFile(const QString &path) const;
    /**
     * The made PDF back to Zirah Reader, for the document it was asked for:
     * copied into the hand-off folder ($XDG_RUNTIME_DIR/zirah-scan-out, which
     * Reader may read), then zirah-open scanned … starts (or reaches) Reader,
     * which puts the pages in. `where` after, before or instead; `page` from 1.
     * "" or why not.
     */
    Q_INVOKABLE QString handBack(const QString &madePdf, const QString &where, int page);
    /** "Or save a new PDF": the pages no longer go back into Reader's document. */
    Q_INVOKABLE void forgetReader();
    /** For tests (--view reader): as if Zirah Reader had asked, for a six-page PDF at page 3. */
    Q_INVOKABLE void testReader();

  signals:
    void settingsChanged();
    void forReaderChanged();
    void deviceHintChanged();
    // A later start asked for something: the window comes forward
    void raiseRequested();

  private:
    explicit ScanApp(QObject *parent = nullptr);
    QSettings m_settings;
    QVariantMap m_forReader;
    QString m_deviceHint;
};
