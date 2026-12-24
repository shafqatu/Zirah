#pragma once
// Zirah Office's side in C++ (QML: the singleton "Office"): the office files
// on this computer (the visible folders, Mail's opened attachments, what was
// opened here), where each came from, the templates, the editor add-on
// (LibreOffice: here, being fetched, or not yet), and the safe viewer's pages.
// Nothing here parses an office file: facts, pages, thumbnails and copies
// without macros come from the sealed reader (officepeek.h), exact pages from
// LibreOffice in its own walls (zirah-office-render), and the editor starts
// behind its walls (zirah-office-edit).
#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QList>
#include <QMutex>
#include <QObject>
#include <QQuickAsyncImageProvider>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class OfficeApp : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList files READ files NOTIFY filesChanged)          // newest first: {path, name, kind, format, folder, place, modified, size, origin, originText}
    Q_PROPERTY(QVariantMap counts READ counts NOTIFY filesChanged)         // recent, document, sheet, slides, Documents, Desktop, Downloads, Mail
    Q_PROPERTY(QVariantList templates READ templates NOTIFY templatesChanged)
    Q_PROPERTY(QVariantMap editor READ editor NOTIFY editorChanged)        // state: none, asking, installing, on, ready, unavailable; progress, size …
    Q_PROPERTY(QString pending READ pending NOTIFY editorChanged)          // what waits for the editor: "edit:PATH", "new:writer", "template:PATH"
    Q_PROPERTY(bool scanning READ scanning NOTIFY filesChanged)
    Q_PROPERTY(QString demo READ demo CONSTANT)
    // Zirah AI inside the editor (its card on Home): {show, on, officeOn}
    Q_PROPERTY(QVariantMap ai READ ai NOTIFY aiChanged)

  public:
    static OfficeApp *instance();
    QVariantList files() const { return m_files; }
    QVariantMap counts() const { return m_counts; }
    QVariantList templates() const { return m_templates; }
    QVariantMap editor() const { return m_editor; }
    QString pending() const { return m_pending; }
    bool scanning() const { return m_scanning; }
    QString demo() const { return m_demo; }
    void setDemo(const QString &d) { m_demo = d; }

    /** Where a file came from: mail, web, drive or "" (the person's own) */
    Q_INVOKABLE QVariantMap describe(const QString &path) const;
    /** Opening a file: "viewer" (a stranger's: read-only first), "edit" (started), "getting" (the editor isn't here yet) */
    Q_INVOKABLE QString open(const QString &path);
    /** File › Open…: the desktop's file chooser (the portal, drawn as Files); emits fileChosen */
    Q_INVOKABLE void chooseFile();
    Q_INVOKABLE QString edit(const QString &path);
    Q_INVOKABLE QString newDocument(const QString &kind);
    /** A new file in Documents from a template, in the format picked; then edited. Returns its path or "" */
    Q_INVOKABLE QString useTemplate(const QString &file, const QString &title);
    Q_INVOKABLE void rescan();
    Q_INVOKABLE void getEditor();
    Q_INVOKABLE void refreshEditor();
    Q_INVOKABLE void runPending();
    Q_INVOKABLE void clearPending();
    /** The viewer: facts and pages drawn from the words, off the window's thread → loaded() */
    Q_INVOKABLE int load(const QString &path, int width);
    /** Exact pages as a PDF (the editor in its walls) → exactReady() */
    Q_INVOKABLE void exact(const QString &path);
    /** "Save a copy without it": the copy's path, or "" and a toast */
    Q_INVOKABLE QString stripCopy(const QString &path);
    /** A PDF of the pages for printing or saving (exact when the editor is here) */
    Q_INVOKABLE QString pdfFor(const QString &path);
    Q_INVOKABLE QString saveAsPdf(const QString &path);
    Q_INVOKABLE void showInFiles(const QString &path);
    Q_INVOKABLE void trust(const QString &path);
    Q_INVOKABLE QString fileSize(qint64 bytes) const;
    Q_INVOKABLE QString when(qint64 msecs) const;
    Q_INVOKABLE QString today() const;
    /** --demo only: the editor in a state (none, asking, installing:61, on) for pictures */
    Q_INVOKABLE void demoEditor(const QString &state);
    // The Zirah AI card: "hide" (for good), "off" (Zirah AI off for Zirah
    // Office, Control Panel's switch), "how" (Control Panel › AI Assistant)
    Q_INVOKABLE void aiCard(const QString &what);
    QVariantMap ai() const { return m_ai; }

    // For the page provider
    QImage page(int serial, int n) const;

  signals:
    void filesChanged();
    void templatesChanged();
    void editorChanged();
    void loaded(int serial, const QString &path, const QVariantMap &facts, int pages, const QString &error);
    void exactReady(const QString &path, const QString &pdf, const QString &error);
    void toast(const QString &text);
    void fileChosen(const QString &path);
    void editorReady();
    void aiChanged();

  private slots:
    void onFileChosen(uint response, const QVariantMap &results);

  private:
    explicit OfficeApp(QObject *parent = nullptr);
    void loadTemplates();
    void readAddon();
    Q_INVOKABLE void readAi();
    bool editorHere() const;
    bool startEditor(const QStringList &args);
    void remember(const QString &path);
    QString exactPdfSync(const QString &path, QString *error);
    QString pagesPdfSync(const QString &path, QString *error);

    QVariantList m_files;
    QVariantMap m_counts;
    QVariantList m_templates;
    QVariantMap m_editor;
    QVariantMap m_ai;
    QString m_pending;
    QString m_demo;
    bool m_scanning = false;
    bool m_choosing = false;   // the file chooser is open (chooseFile)
    bool m_asking = false;
    QTimer m_poll;
    mutable QMutex m_lock;
    QHash<int, QList<QImage>> m_pages;
    int m_serial = 0;
    QSet<QString> m_trusted;
};

// image://officepage/<serial>/<n>: the viewer's pages, as drawn
class OfficePageProvider : public QQuickImageProvider
{
  public:
    OfficePageProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &requested) override;
};

// image://officethumb/<mtime>/<percent-encoded path>: a file's first page
// (the sealed reader's thumbnail, kept in the freedesktop.org cache Files uses)
class OfficeThumbProvider : public QQuickAsyncImageProvider
{
  public:
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requested) override;
};
