#pragma once
// Zirah.Print, the C++ side of the one print sheet every app shows
// (PrintSheet.qml): the printers this computer's CUPS knows or finds, what
// each one can do, printing a PDF with the sheet's choices, and Save as PDF.
// Zirah uses driverless printers only (IPP Everywhere, AirPrint, Mopria and
// IPP over USB): it carries no printer drivers. Everything that waits on CUPS
// or a printer runs off the UI thread and answers with a signal.
//
// After CUPS takes a job, a note goes to $XDG_RUNTIME_DIR/zirah-print-jobs/
// <job>.json for the shell's printing card (src/shell/printjobs.h). The note
// only names the job; the shell reads its title, owner and progress from
// CUPS, so an app can't make the card say what it likes.
#include <QObject>
#include <QPageLayout>
#include <QSizeF>
#include <QQmlEngine>
#include <QVariantList>
#include <QVariantMap>

class PrintService : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(PrintService)
    QML_SINGLETON
    // [{name, label, where, state (ready|printing|stopped), stateWords, ready, isDefault,
    //   connection (network|usb|other), supplies [{label, level (-1 unknown), color}]}]
    Q_PROPERTY(QVariantList printers READ printers NOTIFY printersChanged)
    Q_PROPERTY(bool loaded READ loaded NOTIFY printersChanged)          // CUPS was asked at least once
    Q_PROPERTY(QString defaultPrinter READ defaultPrinter NOTIFY printersChanged)

  public:
    explicit PrintService(QObject *parent = nullptr);
    static PrintService *create(QQmlEngine *, QJSEngine *);

    QVariantList printers() const { return m_printers; }
    bool loaded() const { return m_loaded; }
    QString defaultPrinter() const { return m_default; }

    /** Ask CUPS again (printers and their state, the person's default). */
    Q_INVOKABLE void refresh();
    /** What a printer can do: answered with described(name, {sides, numberUp, colour, media, defaultMedia, …}). */
    Q_INVOKABLE void describe(const QString &name);
    /**
     * Print a PDF (or PostScript) with the sheet's options: {printer, copies, pages (all|current|some),
     * current, ranges ("5-8, 10"), sides (one|book|notepad), numberUp, colour, paper, landscape, rotate
     * (turn the pages: they weren't made for this paper), pageCount, app}. Returns a token;
     * submitted(token, {ok, job, printer, error}) follows.
     */
    Q_INVOKABLE int submit(const QString &document, const QVariantMap &options, const QString &title);
    /**
     * Save as PDF: the chosen pages of a PDF into a folder (a new name if one is there).
     * Returns a token; saved(token, {ok, path, error}) follows.
     */
    Q_INVOKABLE int savePdf(const QString &document, const QVariantMap &options, const QString &folder, const QString &name);
    /** Folders Save as PDF offers: [{id, label, path}] (Documents, Desktop, Downloads, Home). */
    Q_INVOKABLE QVariantList saveFolders() const;
    /** A file name without what a file system or a person would trip on. */
    Q_INVOKABLE QString safeName(const QString &name) const;
    /** A fresh path for an app's document, in a folder only this person reads ($XDG_RUNTIME_DIR). */
    Q_INVOKABLE QString workFile(const QString &suffix = QStringLiteral("pdf")) const;
    /** Pages (0-based) a typed list means ("1-3, 5"), or [] when it isn't one. */
    Q_INVOKABLE QVariantList parseRanges(const QString &text, int pageCount) const;
    /** Control Panel › Printers & Scanners. "" or why not. */
    Q_INVOKABLE QString openPrinterSettings() const;

    // For callers that don't use QML (the print portal)
    static QVariantMap submitNow(const QString &document, const QVariantMap &options, const QString &title);
    static QVariantMap describeNow(const QString &name);
    static QVariantMap savePdfNow(const QString &document, const QVariantMap &options, const QString &folder, const QString &name);
    static QString cleanName(const QString &name);
    static QVariantList printersNow(QString *defaultName);
    /** CUPS's options for the sheet's choices (also for the portal's GTK settings). */
    static QVariantMap cupsOptions(const QVariantMap &options);
    /** The media keyword for a paper ("A4" → "iso_a4_210x297mm") and its size in mm. */
    static QString mediaFor(const QString &paper);
    static QSizeF paperSize(const QString &paper);
    /** workFile() for C++ callers. */
    static QString newWorkFile(const QString &suffix = QStringLiteral("pdf"));
    /**
     * Plain text laid out on the sheet's paper ({paper, landscape}) as a PDF, with page numbers
     * (Notes, Mail): a heading block (lines in bold) first when given. Returns the PDF's path, or "".
     */
    static QString textPdf(const QString &text, const QVariantMap &options, const QString &title,
                           const QStringList &heading = {}, bool monospace = false);
    /** The sheet's paper as a page layout for QPdfWriter, with even margins. */
    static QPageLayout pageLayout(const QVariantMap &options, qreal marginMm);

  signals:
    void printersChanged();
    void described(const QString &name, const QVariantMap &caps);
    void submitted(int token, const QVariantMap &result);
    void saved(int token, const QVariantMap &result);

  private:
    QVariantList m_printers;
    QString m_default;
    bool m_loaded = false;
    bool m_refreshing = false, m_again = false;
    int m_next = 0;
};
