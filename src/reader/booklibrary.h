#pragma once
// Zirah Reader's library: every EPUB and PDF in Documents › Books and the
// folders the person adds, watched for changes. What each book is called, who
// wrote it and its cover are read by the safe readers (zirah-reader-book for
// books, one reader for a whole scan; zirah-pdf-render for PDFs) and kept in
// ~/.cache/zirah/reader (library.json and covers/). How far each one is read
// comes from its marks file (bookdocument.h). The week's reading chart counts
// time read on this computer only (~/.local/share/zirah/reader/reading.json).
//
// Locked books (DRM) are listed, shown locked and never opened.
#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QSettings>
#include <QTimer>
#include <QVariantList>

class BookLibrary : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantList books READ books NOTIFY booksChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
    Q_PROPERTY(QString booksFolder READ booksFolder CONSTANT)
    Q_PROPERTY(QStringList folders READ folders NOTIFY foldersChanged)       // added folders (Documents › Books is always there)
    Q_PROPERTY(QVariantList week READ week NOTIFY readingChanged)          // [{day: "M", minutes, today}]
    Q_PROPERTY(int weekMinutes READ weekMinutes NOTIFY readingChanged)
    Q_PROPERTY(QVariantList marks READ marks NOTIFY booksChanged)          // every highlight and note, newest first
    Q_PROPERTY(QVariantList recent READ recent NOTIFY recentChanged)       // documents opened lately
    Q_PROPERTY(QVariantList documents READ documents NOTIFY documentsChanged) // PDFs and Markdown in Documents
    Q_PROPERTY(QVariantMap look READ look NOTIFY lookChanged)              // the reading view's Look
    Q_PROPERTY(bool welcomePending READ welcomePending NOTIFY welcomeChanged)
    Q_PROPERTY(QVariantMap welcome READ welcome NOTIFY welcomeChanged)     // what zirah-migrate moved over

  public:
    static BookLibrary *instance();
    static BookLibrary *create(QQmlEngine *, QJSEngine *);

    QVariantList books() const { return m_books; }
    bool scanning() const { return m_scanning; }
    QString booksFolder() const;
    QStringList folders() const;
    QVariantList week() const;
    int weekMinutes() const;
    QVariantList marks() const { return m_marks; }
    QVariantList recent() const;
    QVariantList documents() const { return m_documents; }
    QVariantMap look() const;
    bool welcomePending() const;
    QVariantMap welcome() const;

    /** Look again at the folders now (they're watched; this is for the button and tests). */
    Q_INVOKABLE void refresh();
    /** Copy books into Documents › Books; adding() reports each one as it's read. */
    Q_INVOKABLE void addBooks(const QStringList &paths);
    /** Move a book to the Trash; its marks stay until the Trash is emptied. "" or a message. */
    Q_INVOKABLE QString removeBook(const QString &path);
    Q_INVOKABLE void addFolder(const QString &path);
    Q_INVOKABLE void removeFolder(const QString &path);
    /** A book's details for the info panel: sessions by day, marks, time left. */
    Q_INVOKABLE QVariantMap details(const QString &path) const;
    /** Remember a document opened in Zirah Reader (Recent). */
    Q_INVOKABLE void noteOpened(const QString &path);
    /** Where a PDF was left (its page), so a PDF in the library has a place too. */
    Q_INVOKABLE void notePdfPage(const QString &path, int page, int pages);
    Q_INVOKABLE int pdfPage(const QString &path) const;
    Q_INVOKABLE void setLook(const QString &key, const QVariant &value);
    Q_INVOKABLE void dismissWelcome();
    /** "is EPUB", "is PDF" for paths dropped on the library */
    Q_INVOKABLE bool isBookFile(const QString &path) const;

  signals:
    void booksChanged();
    void scanningChanged();
    void foldersChanged();
    void readingChanged();
    void recentChanged();
    void documentsChanged();
    void lookChanged();
    void welcomeChanged();
    /** Adding books: [{name, status: "reading"|"added"|"locked"|"failed", detail}] */
    void adding(const QVariantList &items);

  private:
    explicit BookLibrary(QObject *parent = nullptr);
    struct Entry
    {
        QString path, kind, title, identifier, cover, lockedBy, status, sha;
        QStringList authors;
        qint64 size = 0, mtime = 0;
        int chapters = 0, pages = 0;
        bool locked = false;
    };
    QStringList filesNow() const;
    void startScan();
    void scanned(const QList<Entry> &entries);
    void rebuild();
    void loadCache();
    void saveCache() const;
    void scanDocuments();
    QString settingsPath() const;

    QSettings m_settings;
    QFileSystemWatcher m_watch;
    QTimer m_debounce;
    QHash<QString, Entry> m_cache;     // by path
    QVariantList m_books, m_marks, m_documents;
    bool m_scanning = false;
    bool m_scanAgain = false;
    QVariantList m_addingItems;
};
