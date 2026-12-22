#pragma once
// The pages of a scan, as they come in from the glass, the feeder or a phone,
// until they become a PDF: the column on the left of the scan view and the
// big page table both show this list. Pages can be put in another order,
// turned, scanned again or deleted. Making the PDF happens off the window's
// thread: the pictures become pages at their real size, then Tesseract reads
// them (searchable text) and the text goes in under the pictures.
//
// The pictures are kept on disk (a 600 dpi page is tens of megabytes), in a
// folder of Zirah's cache that goes when Zirah Scan closes.
#include <QAbstractListModel>
#include <QImage>
#include <QPolygonF>
#include <QQmlEngine>

#include <atomic>
#include <memory>

class QJSEngine;
class QTemporaryDir;

class ScanSession : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    // "" (idle), "making" (the PDF), "reading" (its text), "saving" (pictures)
    Q_PROPERTY(QString busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(double progress READ progress NOTIFY busyChanged)          // 0–1, of the whole job
    Q_PROPERTY(QString progressText READ progressText NOTIFY busyChanged)
    Q_PROPERTY(bool searchable READ searchable WRITE setSearchable NOTIFY settingsChanged)
    Q_PROPERTY(bool canRead READ canRead CONSTANT)                         // Tesseract's English is there
    Q_PROPERTY(int working READ working NOTIFY workingChanged)             // phone photos being made into pages

  public:
    enum Role { IdRole = Qt::UserRole + 1, UrlRole, SourceRole, WidthRole, HeightRole, DpiRole, NumberRole };
    ~ScanSession() override;
    // One list of pages for the app, shared by QML and the scanner
    static ScanSession *create(QQmlEngine *, QJSEngine *);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return int(m_pages.size()); }
    QString busy() const { return m_busy; }
    double progress() const { return m_progress; }
    QString progressText() const { return m_progressText; }
    bool searchable() const { return m_searchable; }
    void setSearchable(bool on);
    bool canRead() const;

    /** A new page at the end (or at `at`), from a picture; the picture is copied. Returns its row. */
    int addPicture(const QImage &image, int dpi, const QString &source, int at = -1);
    /** Replace a page's picture (scanned again), keeping its place. */
    void replacePicture(int row, const QImage &image, int dpi, const QString &source);

    Q_INVOKABLE void remove(int row);
    Q_INVOKABLE void move(int from, int to);
    Q_INVOKABLE void turn(int row, int degrees);        // ±90
    Q_INVOKABLE void clear();
    Q_INVOKABLE QString pictureUrl(int row) const;      // full size, for a big look
    Q_INVOKABLE QString thumbUrl(int row) const;
    // Make the PDF (to a file in the cache); made(path, error) when done
    Q_INVOKABLE void make();
    Q_INVOKABLE void cancelMaking();
    // "Scan 2 Dec 2026 19.30.pdf", not taken in Documents yet
    Q_INVOKABLE QString suggestedPath() const;
    // Copy a made PDF to where the person chose; "" or why not
    Q_INVOKABLE QString saveCopy(const QString &madePath, const QString &path) const;
    // Save as Pictures: a new folder `name` in `folder`, one picture a page ("Page 1.png"…),
    // `type` png or jpeg; picturesSaved(folder made, pictures, error) when done
    Q_INVOKABLE void savePictures(const QString &folder, const QString &name, const QString &type);
    // The size in bytes of a file (the PDF just saved), for the Saved card
    Q_INVOKABLE qint64 fileSize(const QString &path) const;

    // ---- Pages from a phone: the photo is kept (in the scan's private folder, never
    // in the PDF) so its corners and look can be changed ("Fix the edges")
    /** A photo from the phone: the page is found, flattened, unbent and cleaned; `replaces` is the
     *  phone's number of a page it was asked to take again, or 0. The photo file is taken over. */
    Q_INVOKABLE void addPhonePhoto(const QString &path, int n, int replaces = 0);
    // {photo: url, w, h, corners: [{x, y}×4] as parts of the photo, look, n, found}; {} for other pages
    Q_INVOKABLE QVariantMap phoneInfo(int row) const;
    Q_INVOKABLE void setCorners(int row, const QVariantList &corners);
    Q_INVOKABLE void setLook(int row, const QString &look);     // colour, grey, bw, photo
    int working() const { return m_working; }
    /** Off the window's thread: the page from a photo, with corners in photo pixels (found when empty). */
    static QImage pageFromPhoto(const QImage &photo, QPolygonF *corners, const QString &look, int *dpi, bool *found);

    // For tests (--view scan-table): printed pages, as if scanned
    Q_INVOKABLE void addDemoPages(int n);
    /** For tests: the pictures, in order. */
    QStringList picturePaths() const;
    QList<int> pictureDpis() const;

  signals:
    void countChanged();
    void busyChanged();
    void settingsChanged();
    void made(const QString &path, const QString &error);
    void picturesSaved(const QString &folder, const QStringList &files, const QString &error);
    void workingChanged();
    void phonePageAdded(int row);

  private:
    // Private, so QML takes its one instance from create() too: with a public
    // default constructor QML_SINGLETON makes a second one of its own
    explicit ScanSession(QObject *parent = nullptr);
    struct Page
    {
        int id = 0;
        QString picture, thumb, source;
        int width = 0, height = 0, dpi = 300, rev = 0;
        QString photo, look;            // from a phone: its photo, and how the page looks
        QPolygonF corners;
        int phoneN = 0;
        bool found = false;
    };
    bool ensureDir();
    bool store(Page &page, const QImage &image);
    void setBusy(const QString &busy, double progress, const QString &text);
    void remake(int row);
    int m_working = 0;

    QList<Page> m_pages;
    std::unique_ptr<QTemporaryDir> m_dir;
    int m_nextId = 1, m_made = 0;
    QString m_busy, m_progressText;
    double m_progress = 0;
    bool m_searchable = true;
    std::shared_ptr<std::atomic<bool>> m_cancel;
};
