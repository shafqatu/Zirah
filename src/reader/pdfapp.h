#pragma once
// Zirah Reader as a whole: files asked for at start and from other programs
// (D-Bus), remembered settings, saved signatures, and small helpers for QML.
#include <QObject>
#include <QQmlEngine>
#include <QSettings>
#include <QVariantList>

class PdfApp : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString lastFolder READ lastFolder WRITE setLastFolder NOTIFY settingsChanged)
    Q_PROPERTY(int zoom READ zoom WRITE setZoom NOTIFY settingsChanged)
    Q_PROPERTY(bool showInspector READ showInspector WRITE setShowInspector NOTIFY settingsChanged)
    Q_PROPERTY(QString authorName READ authorName CONSTANT)
    Q_PROPERTY(QStringList startFiles READ startFiles CONSTANT)
    Q_PROPERTY(QVariantMap testOptions READ testOptions CONSTANT)
    Q_PROPERTY(QVariantList signatures READ signatures NOTIFY signaturesChanged)
    Q_PROPERTY(QString scriptFont READ scriptFont CONSTANT)

  public:
    static PdfApp *instance();
    static PdfApp *create(QQmlEngine *, QJSEngine *);
    static void setStart(const QStringList &files, const QVariantMap &testOptions);

    QString lastFolder() const;
    void setLastFolder(const QString &folder);
    int zoom() const;
    void setZoom(int percent);
    bool showInspector() const;
    void setShowInspector(bool on);
    QString authorName() const;
    QStringList startFiles() const;
    QVariantMap testOptions() const;
    QVariantList signatures() const;
    QString scriptFont() const;

    /** "pdf", "markdown", "book" (EPUB), "image", "folder" (a folder of Markdown and PDF files) or "" (not something Zirah Reader opens). */
    Q_INVOKABLE QString kindOf(const QString &path) const;
    Q_INVOKABLE QString displayPath(const QString &path) const;
    Q_INVOKABLE QString folderOf(const QString &path) const;
    Q_INVOKABLE QString fileName(const QString &path) const;
    Q_INVOKABLE QString baseName(const QString &path) const;
    Q_INVOKABLE bool exists(const QString &path) const;
    Q_INVOKABLE QString join(const QString &folder, const QString &name) const;
    /** A name in folder that isn't taken yet: "Report (shared).pdf", "Report (shared 2).pdf". */
    Q_INVOKABLE QString freeName(const QString &folder, const QString &name) const;
    Q_INVOKABLE void showInFiles(const QString &path) const;
    Q_INVOKABLE QString olderVersions(const QString &path) const;   // Files, at this document's older versions; "" or why not
    /** Open a text file (Markdown) in Notes, to edit it. */
    Q_INVOKABLE bool editInNotes(const QString &path) const;
    /** Open a web link in the default browser. Returns "" or a message. */
    Q_INVOKABLE QString openUrl(const QString &url) const;
    // Control Panel › Language & Region › Add a language (a book's letters need
    // the CJK fonts, which come with such a language); "" or why it couldn't
    Q_INVOKABLE QString openLanguages() const;
    Q_INVOKABLE QString localPath(const QString &urlOrPath) const;

    /** Save a signature drawn as strokes ([[x, y, x, y…], …] in a w×h box). Returns its file. */
    Q_INVOKABLE QString saveDrawnSignature(const QVariantList &strokes, qreal w, qreal h, const QString &color);
    /** Save a typed signature in the script font. */
    Q_INVOKABLE QString saveTypedSignature(const QString &text, const QString &color);
    Q_INVOKABLE void removeSignature(const QString &path);

    /** Called from D-Bus: open files in the running window. */
    void requestOpen(const QStringList &files);

  signals:
    void settingsChanged();
    void signaturesChanged();
    void openRequested(const QStringList &files);

  private:
    explicit PdfApp(QObject *parent = nullptr);
    QString signatureFolder() const;
    QString saveSignature(const class QImage &image);
    QSettings m_settings;
};
