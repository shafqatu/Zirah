#pragma once
// Zirah Scan's scanner: SANE's scanimage (sane-utils), with what scanning
// into a PDF or pictures needs:
//   - the feeder, one side or both, with blank backs left out;
//   - a quick look at the glass (75 dpi), where the page is found and turned
//     straight by itself, or several photos and receipts are found as
//     separate items;
//   - every page goes into the scan's pages (ScanSession), straightened.
// Network scanners speak eSCL over HTTP and Zirah Scan itself has no network
// (AppArmor), so scanimage runs in zirah-scan-helper when it's there.
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <memory>

class QJSEngine;
class QNetworkAccessManager;
class HelperLink;
class QProcess;
class QTemporaryDir;

class Scanner : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantList scanners READ scanners NOTIFY changed)          // [{device, name, label, network}]
    Q_PROPERTY(bool listed READ listed NOTIFY changed)
    Q_PROPERTY(QString device READ device NOTIFY changed)
    Q_PROPERTY(QString deviceName READ deviceName NOTIFY changed)
    // {glass, feeder, duplex, dpis [~150, ~300, ~600], width, height (mm), crop}; {} until known
    Q_PROPERTY(QVariantMap options READ options NOTIFY changed)
    // "" (ready), listing, opening, previewing, scanning, finishing
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(bool trouble READ trouble NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)       // of this page, 0–1; -1 not known
    Q_PROPERTY(int page READ page NOTIFY progressChanged)                  // the page coming in
    Q_PROPERTY(QString preview READ preview NOTIFY previewChanged)         // file URL of the quick look; "" before it
    Q_PROPERTY(QSize previewSize READ previewSize NOTIFY previewChanged)
    // What the quick look found: the page, and separate items; corners as parts of the glass (0–1)
    Q_PROPERTY(QVariantMap paper READ paper NOTIFY previewChanged)         // {corners:[{x,y}×4], degrees, w, h (mm)} or {}
    Q_PROPERTY(QVariantList items READ items NOTIFY previewChanged)        // [ same ]
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(int lastAdded READ lastAdded NOTIFY progressChanged)        // pages the last scan added
    Q_PROPERTY(int blanksLeftOut READ blanksLeftOut NOTIFY progressChanged)

  public:
    ~Scanner() override;
    static Scanner *create(QQmlEngine *, QJSEngine *);

    QVariantList scanners() const { return m_scanners; }
    bool listed() const { return m_listed; }
    QString device() const { return m_device; }
    QString deviceName() const;
    QVariantMap options() const { return m_options; }
    QString state() const { return m_state; }
    bool trouble() const { return m_trouble; }
    double progress() const { return m_progress; }
    int page() const { return m_page; }
    QString preview() const { return m_preview; }
    QSize previewSize() const { return m_previewImage.size(); }
    QVariantMap paper() const { return m_paper; }
    QVariantList items() const { return m_items; }
    QString error() const { return m_error; }
    int lastAdded() const { return m_lastAdded; }
    int blanksLeftOut() const { return m_blanks; }

    Q_INVOKABLE void list();
    Q_INVOKABLE void choose(const QString &device);
    Q_INVOKABLE void pick(const QString &hint);
    Q_INVOKABLE void runPreview();
    /**
     * {source: glass|feeder|both, colours: colour|grey|bw, dpi, paper: find|a4|letter|glass,
     *  separate: bool, skipBlank: bool, replaceRow: n (scan that page again) or -1,
     *  corners: [{x, y}×4] (parts of the glass, top-left first, clockwise) to scan only that part, or none}
     * The pages go into the scan's pages (ScanSession).
     */
    Q_INVOKABLE void scan(const QVariantMap &how);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clearError();
    /** For tests (--view glass, corners, items, feeder): a made-up scanner with a quick look
     *  of a page (or, @p items, two photos) lying a little turned on the glass. */
    Q_INVOKABLE void addDemo(bool items);

    /** For tests: what a scanned page goes through (straighten, find the page, colours). */
    static QList<QImage> finish(const QImage &scan, const QVariantMap &how, const QImage &preview, int previewDpi, int dpi, int *blanks);

  signals:
    void changed();
    void progressChanged();
    void previewChanged();
    void opened();
    void scanned(int pages);

  private:
    // Private, so QML takes its one instance from create() too: with a public
    // default constructor QML_SINGLETON makes a second one of its own
    explicit Scanner(QObject *parent = nullptr);
    using Finished = std::function<void(int code, const QString &out, const QString &err)>;
    void run(const QStringList &args, int timeoutMs, const Finished &then);
    void readProgress(const QByteArray &bytes);
    void setState(const QString &state);
    void fail(int code, const QString &err, const QString &fallback);
    void findUsbScanners();
    void writeSaneConfig();
    void listDevices();
    void readOptions();
    bool parseOptions(const QString &out);
    void resetOptions();
    bool ensureTmp();
    void lookAtPreview();
    void deliver(const QStringList &files, const QVariantMap &how, int dpi);
    bool useHelper();
    void readOut(const QByteArray &bytes);

    QVariantList m_scanners, m_items;
    QVariantMap m_options, m_paper;
    QString m_device, m_state, m_error, m_preview, m_previewFile, m_hint, m_saneDir, m_stderr;
    QString m_glassSource, m_feederSource, m_duplexSource, m_colourMode, m_greyMode, m_bwMode;
    QList<int> m_dpis;
    int m_previewDpi = 0;
    double m_width = 0, m_height = 0;
    bool m_listed = false, m_trouble = false, m_cancelled = false, m_demo = false;
    double m_progress = -1;
    int m_page = 0, m_serial = 0, m_probes = 0, m_lastAdded = 0, m_blanks = 0;
    QImage m_previewImage;
    QList<QPair<int, QString>> m_usb;
    QPointer<QProcess> m_proc;
    QNetworkAccessManager *m_net = nullptr;
    std::unique_ptr<QTemporaryDir> m_tmp;       // where scanimage writes (the helper's folder in $XDG_RUNTIME_DIR)
    std::unique_ptr<QTemporaryDir> m_store;     // where finished pages wait (Zirah's cache, on disk)
    HelperLink *m_helper = nullptr;
    int m_helperJob = -1;
    int m_helperState = 0;                      // 0 not looked yet, 1 there, -1 not there
    QByteArray m_out;                           // scanimage's output not yet split into lines
    QString m_outText;
    QStringList m_moved;                        // pages moved out as they finished (--batch-print)
    bool m_moveAsYouGo = false;
};
