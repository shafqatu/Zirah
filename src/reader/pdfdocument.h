#pragma once
// One open PDF: its pages, text, links, outline, annotations and form fields
// for QML, with undo, saving and the changes Zirah Reader makes to it. The
// document itself lives in its own safe reader (doccore.h, src/reader/render):
// Poppler reads, draws and edits it there, qpdf (pdfops) reshapes it there,
// and everything the reader answers is checked before it is used. If the
// reader dies, the document shows the error state. Coordinates given to and
// from QML are fractions of the page (0–1, from the top left), so they fit
// any zoom.
#include <QHash>
#include <QImage>
#include <QObject>
#include <QFileSystemWatcher>
#include "folderdoc.h"
#include <QQmlEngine>
#include <QRectF>
#include <QSet>
#include <QSizeF>
#include <QVariantList>
#include <QVariantMap>
#include <QCborMap>
#include <atomic>
#include <functional>
#include <memory>

struct DocCore;
namespace pdfrender { struct Reply; }

class PdfDocument : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int docId READ docId CONSTANT)
    Q_PROPERTY(QString path READ path NOTIFY pathChanged)
    Q_PROPERTY(QString name READ name NOTIFY pathChanged)
    Q_PROPERTY(bool untitled READ untitled NOTIFY pathChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)          // "", "ok", "password", "error"
    Q_PROPERTY(QString error READ error NOTIFY statusChanged)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY layoutChanged)
    Q_PROPERTY(int layoutRevision READ layoutRevision NOTIFY layoutChanged)
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
    Q_PROPERTY(bool modified READ modified NOTIFY modifiedChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY undoChanged)
    Q_PROPERTY(QString undoLabel READ undoLabel NOTIFY undoChanged)
    Q_PROPERTY(QString redoLabel READ redoLabel NOTIFY undoChanged)
    Q_PROPERTY(QVariantList outline READ outline NOTIFY layoutChanged)
    Q_PROPERTY(bool hasForms READ hasForms NOTIFY layoutChanged)
    Q_PROPERTY(bool encrypted READ encrypted NOTIFY layoutChanged)
    Q_PROPERTY(bool signedDigitally READ signedDigitally NOTIFY layoutChanged)
    Q_PROPERTY(int redactionCount READ redactionCount NOTIFY revisionChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchingChanged)
    Q_PROPERTY(double reading READ reading NOTIFY readingChanged)          // -1 when not reading text
    // A folder opened as one document (folderdoc.h): the folder, its files in the
    // document, those left out, and a sentence when the folder has changed since
    Q_PROPERTY(QString folder READ folder NOTIFY folderChanged)
    Q_PROPERTY(QStringList folderFiles READ folderFiles NOTIFY folderChanged)
    Q_PROPERTY(QStringList folderSkipped READ folderSkipped NOTIFY folderChanged)
    Q_PROPERTY(QString folderNews READ folderNews NOTIFY folderChanged)

  public:
    explicit PdfDocument(QObject *parent = nullptr);
    ~PdfDocument() override;

    /** The name new annotations carry as their author. */
    static void setAuthorName(const QString &name);

    int docId() const { return m_id; }
    QString path() const { return m_path; }
    QString name() const;
    bool untitled() const { return m_untitled; }
    QString status() const { return m_status; }
    QString error() const { return m_error; }
    int pageCount() const { return int(m_sizes.size()); }
    int layoutRevision() const { return m_layoutRev; }
    int revision() const { return m_revision; }
    bool modified() const;
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    QString undoLabel() const;
    QString redoLabel() const;
    QVariantList outline() const { return m_outline; }
    bool hasForms() const { return m_hasForms; }
    bool encrypted() const { return m_encrypted; }
    bool signedDigitally() const { return m_signed; }
    int redactionCount();
    bool searching() const { return m_searching; }

    // ---- opening ----------------------------------------------------------
    /** Open a PDF, or a picture (as a new one-page PDF). */
    Q_INVOKABLE bool load(const QString &path);
    Q_INVOKABLE bool unlock(const QString &password);
    /** A new document from other PDFs, pictures and open documents (PdfDocument objects). */
    Q_INVOKABLE bool loadCombination(const QVariantList &sources, const QString &suggestedPath);
    /** A new, unsaved document from pictures. */
    Q_INVOKABLE bool loadImages(const QStringList &paths, const QString &suggestedPath);
    // A folder's Markdown and PDF files as one new document (saving makes "<folder>.pdf")
    Q_INVOKABLE bool loadFolder(const QString &folder);
    // Read the folder again after it changed (a new document: undo starts afresh)
    Q_INVOKABLE bool refreshFolder();

    // ---- pages --------------------------------------------------------------
    Q_INVOKABLE QSizeF pageSize(int page) const;                 // in points
    Q_INVOKABLE QVariantList pageSizes() const;                  // [{ w, h }] in points
    Q_INVOKABLE int pageRevision(int page) const;
    Q_INVOKABLE QString pageLabel(int page) const;

    // ---- text -----------------------------------------------------------------
    Q_INVOKABLE int wordCount(int page);
    /** The word nearest a point, for selecting: the closest on the closest line. */
    Q_INVOKABLE int nearestWord(int page, qreal x, qreal y);
    /** The word under a point, or -1. */
    Q_INVOKABLE int wordAt(int page, qreal x, qreal y);
    /** Rectangles, one per line, covering words from..to (inclusive; -1 = page end). */
    Q_INVOKABLE QVariantList selectionRects(int page, int from, int to);
    Q_INVOKABLE QString selectionText(int startPage, int startWord, int endPage, int endWord);
    Q_INVOKABLE QString pageText(int page);
    Q_INVOKABLE QVariantList links(int page);
    /** Look for text in every page, in the background: results arrive through found(). */
    Q_INVOKABLE int find(const QString &text, bool matchCase, bool wholeWords);
    Q_INVOKABLE void stopFind();

    // ---- annotations ------------------------------------------------------------
    Q_INVOKABLE QVariantList annotations(int page);
    /** Everything worth listing as a comment, in page order. */
    Q_INVOKABLE QVariantList comments();
    /** Add one: { type, x, y, w, h, color, width, opacity, paths, points, quads, contents, fontSize }. Returns its id. */
    Q_INVOKABLE QString addAnnotation(int page, const QVariantMap &spec);
    /** Text markup over selected words (highlight, underline, strike, squiggly). */
    Q_INVOKABLE QString markText(int startPage, int startWord, int endPage, int endWord, const QString &type,
                                 const QString &color);
    /** A picture (a signature) as a stamp; width in page fractions, height follows the picture. */
    Q_INVOKABLE QString addStamp(int page, const QString &imagePath, qreal x, qreal y, qreal w);
    /** Move or resize: the annotation's new bounding box. */
    Q_INVOKABLE void setAnnotationRect(const QString &id, qreal x, qreal y, qreal w, qreal h);
    Q_INVOKABLE void setAnnotationColor(const QString &id, const QString &color);
    Q_INVOKABLE void setAnnotationWidth(const QString &id, qreal width);
    Q_INVOKABLE void setAnnotationContents(const QString &id, const QString &text);
    Q_INVOKABLE void removeAnnotation(const QString &id);
    Q_INVOKABLE QVariantMap annotation(const QString &id);

    // ---- forms ----------------------------------------------------------------------
    Q_INVOKABLE QVariantList formFields(int page);
    Q_INVOKABLE void setFieldText(int page, int fieldId, const QString &text);
    Q_INVOKABLE void setFieldChecked(int page, int fieldId, bool checked);
    Q_INVOKABLE void setFieldChoice(int page, int fieldId, int choice);

    // ---- undo ----------------------------------------------------------------------------
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    // ---- pages: reshaping (results: { ok, error }) --------------------------------------------
    Q_INVOKABLE QVariantMap rotatePages(const QVariantList &pages, int degrees);
    Q_INVOKABLE QVariantMap deletePages(const QVariantList &pages);
    Q_INVOKABLE QVariantMap duplicatePages(const QVariantList &pages);
    /** Move pages so they come before page `before` (pageCount = to the end). */
    Q_INVOKABLE QVariantMap movePages(const QVariantList &pages, int before);
    /** Insert another PDF's pages, or pictures, before page `at`. */
    Q_INVOKABLE QVariantMap insertFiles(const QStringList &paths, int at);
    /** Zirah Scan's pages (one PDF) after, before or in place of page @p page (from 1),
     *  as one change: one Undo takes them out again (and puts back the page they replaced). */
    Q_INVOKABLE QVariantMap insertScanned(const QString &path, const QString &where, int page);
    // Straighten a page: turn its content by `degrees` (anticlockwise as shown), white or
    // enlarged corners; one undo step. measuredAngle: the turn that would straighten it,
    // measured from its lines of text, or undefined when it has too few lines to tell.
    Q_INVOKABLE QVariantMap straightenPage(int page, double degrees, bool fillCorners);
    Q_INVOKABLE QVariant measuredAngle(int page);
    Q_INVOKABLE double coverScale(int page, double degrees) const;
    Q_INVOKABLE QVariantMap extractPages(const QVariantList &pages, const QString &path);

    // ---- saving -------------------------------------------------------------------------------
    Q_INVOKABLE QVariantMap save(const QString &path = QString());
    /**
     * Print: the document as it is now (comments, filled forms and all) in a file only this
     * person reads, for Zirah's print sheet (src/common/print). Its path, or "".
     */
    Q_INVOKABLE QString printCopy();
    /** Burn redactions in: each page with a box becomes a picture of itself. */
    Q_INVOKABLE QVariantMap applyRedactions();
    // Searchable text for pages that are pictures (scanned elsewhere): Tesseract reads the
    // pages with no text and the words go in under them; one undo step. Runs in the
    // background: reading (0–1) while it works, then readDone(error)
    Q_INVOKABLE void makeSearchable();
    Q_INVOKABLE void cancelReading();
    Q_INVOKABLE int pagesWithoutText();
    /** Finalize for sharing: a separate, cleaned-up copy. options: redact, flatten, strip, summary, password. */
    Q_INVOKABLE QVariantMap saveShareable(const QString &path, const QVariantMap &options);

    /** For tests: what a PDF file holds, as text. */
    static QString describeFile(const QString &path);

  signals:
    void pathChanged();
    void statusChanged();
    void layoutChanged();
    void revisionChanged();
    void modifiedChanged();
    void undoChanged();
    void searchingChanged();
    void readingChanged();
    void readDone(const QString &error);
    void folderChanged();
    /** Matches from find(): [{ page, x, y, w, h }], more may follow until done. */
    void found(int token, const QVariantList &matches, bool done);
    /** An annotation or field changed on a page (to redraw it). */
    void pageChanged(int page);

  public:
    QString folder() const { return m_folder; }
    double reading() const { return m_reading; }
    QStringList folderFiles() const { return m_folderFiles; }
    QStringList folderSkipped() const { return m_folderSkipped; }
    QString folderNews() const { return m_folderNews; }

  private:
    void watchFolder();
    QString m_folder, m_folderNews;
    QStringList m_folderFiles, m_folderSkipped;
    QList<folderdoc::Entry> m_folderSnapshot;
    QFileSystemWatcher *m_folderWatch = nullptr;
    double m_reading = -1;
    std::shared_ptr<std::atomic<bool>> m_readCancel;
    struct Word
    {
        QString text;
        QRectF rect;      // fractions of the page
        bool spaceAfter = false;
        int line = 0;
    };
    struct Op
    {
        enum Kind { Add, Remove, Change, Field, Snapshot } kind = Add;
        QString label;
        int page = -1;
        QString id;
        int fieldId = -1;
        QVariantMap before, after;
        QByteArray bytesBefore, bytesAfter;
        QImage image;
    };

    void setStatus(const QString &status, const QString &error = QString());
    void afterOpen();
    // The reader: a request to it, one that answered what it shouldn't (killed),
    // and the error state when it dies
    pdfrender::Reply ask(const QString &op, const QCborMap &args = {}, int timeoutMs = 30000, qint64 maxReply = 64 << 20);
    void broken(const QString &what);
    void rendererDied(int generation);
    // "ok", "password", "error" (not a PDF), or "failed" (the reader couldn't, and the status says why)
    QString openBytes(const QByteArray &bytes, const QByteArray &password);
    QString readOpenReply(const pdfrender::Reply &reply);
    bool loadBytes(const QByteArray &bytes, const QString &suggestedPath, bool untitled);
    // Open changed bytes in place of the document; if they won't open, `previous` again
    bool reloadBytes(const QByteArray &bytes, const QByteArray &previous);
    QByteArray currentBytes();
    const QVector<Word> &words(int page);
    void touchPage(int page);
    void touchAll();

    int pageOfAnnotation(const QString &id);
    QVariantMap specFrom(const QCborValue &value, int page, bool *ok) const;
    QString addFromSpec(int page, QVariantMap spec, const QImage &stamp, const QString &label);
    bool recreatable(const QVariantMap &spec) const;

    void push(Op op);
    void apply(const Op &op, bool forward);
    QVariantMap reshape(const QString &label, const std::function<QByteArray(const QByteArray &, QString *)> &change);
    QVariantMap setFieldValue(int page, int fieldId, const QVariant &value, bool record);
    QByteArray redactedBytes(QString *error);
    void generatePendingAppearances();

    std::shared_ptr<DocCore> m_core;
    int m_id = 0;
    QString m_path;
    bool m_untitled = false;
    QByteArray m_password;
    QString m_status;
    QString m_error;
    QVector<QSizeF> m_sizes;
    QStringList m_labels;
    QVector<int> m_pageRev;
    int m_revision = 0;
    int m_layoutRev = 0;
    QVariantList m_outline;
    bool m_hasForms = false;
    bool m_encrypted = false;
    bool m_signed = false;
    QHash<int, QVector<Word>> m_words;
    QHash<int, QVariantList> m_annots;
    QSet<int> m_pendingAppearances;
    QList<Op> m_undo, m_redo;
    int m_cleanDepth = 0;
    bool m_dirtyNew = false;            // a new document nobody saved yet
    QHash<QString, QImage> m_stampImages;
    std::shared_ptr<std::atomic<int>> m_findToken;
    bool m_searching = false;
};
