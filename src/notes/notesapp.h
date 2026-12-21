#pragma once
// Zirah Notes as a whole: its windows (one text file each), the View
// settings every window shares, and small helpers for the QML side.
#include <QObject>
#include <QQmlEngine>
#include <QSettings>
#include <QStringList>
#include <QVariantMap>

class QQmlApplicationEngine;

class NotesApp : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool wrap READ wrap WRITE setWrap NOTIFY settingsChanged)
    Q_PROPERTY(bool statusBar READ statusBar WRITE setStatusBar NOTIFY settingsChanged)
    Q_PROPERTY(bool monospace READ monospace WRITE setMonospace NOTIFY settingsChanged)
    Q_PROPERTY(int zoom READ zoom WRITE setZoom NOTIFY settingsChanged)
    Q_PROPERTY(QString lastFolder READ lastFolder WRITE setLastFolder NOTIFY settingsChanged)
    // Markdown: "edit", "both" (text and page side by side) or "view"
    Q_PROPERTY(QString mdMode READ mdMode WRITE setMdMode NOTIFY settingsChanged)
    // The headings (or a book's contents) at the left of the page
    Q_PROPERTY(bool outline READ outline WRITE setOutline NOTIFY settingsChanged)
    // Sites whose pictures notes may show ("Always for this site")
    Q_PROPERTY(QStringList allowedSites READ allowedSites NOTIFY settingsChanged)

  public:
    static NotesApp *instance();
    static NotesApp *create(QQmlEngine *, QJSEngine *);
    static void setEngine(QQmlApplicationEngine *engine);

    bool wrap() const;
    void setWrap(bool on);
    bool statusBar() const;
    void setStatusBar(bool on);
    bool monospace() const;
    void setMonospace(bool on);
    int zoom() const;
    void setZoom(int percent);
    QString lastFolder() const;
    void setLastFolder(const QString &folder);
    QString mdMode() const;
    void setMdMode(const QString &mode);
    bool outline() const;
    void setOutline(bool on);
    QStringList allowedSites() const;
    Q_INVOKABLE void allowSite(const QString &host);

    /** Open a window: a file (or untitled), or a recovery copy of unsaved text. */
    Q_INVOKABLE void newWindow(const QString &path = QString(), const QString &recoveryId = QString());
    /** A file name from the text's first line: "Ideas for Zirah.txt". */
    Q_INVOKABLE QString suggestedName(const QString &text) const;
    Q_INVOKABLE QString timeDate() const;
    Q_INVOKABLE QString displayPath(const QString &path) const;
    Q_INVOKABLE QString folderOf(const QString &path) const;
    Q_INVOKABLE void showInFiles(const QString &path) const;
    Q_INVOKABLE void olderVersions(const QString &path) const;   // Files, at this file's older versions
    // Right-click › Look Up “word” (lookupword.h): the word, or "" when the selection isn't one
    Q_INVOKABLE QString lookUpWord(const QString &selection) const;
    Q_INVOKABLE void lookUp(const QString &selection) const;
    /** The text as a PDF on the print sheet's paper ({paper, landscape}), for Print; its path or "". */
    Q_INVOKABLE QString printPdf(const QString &text, const QVariantMap &options, const QString &title) const;
    /** A fresh file for a PDF made here (the print sheet's work folder). */
    Q_INVOKABLE QString workFile() const;

    // Markdown and books (book.h)
    Q_INVOKABLE bool isFolder(const QString &path) const;
    Q_INVOKABLE bool isMarkdown(const QString &path) const;
    Q_INVOKABLE QVariantMap readBook(const QString &folder) const;
    Q_INVOKABLE QVariantMap makeSummary(const QString &folder) const;
    Q_INVOKABLE QVariantMap addToSummary(const QString &summary, const QString &file) const;
    Q_INVOKABLE QVariantMap moveInSummary(const QString &summary, int from, int before) const;
    /** The same name with another ending: "Notes.md" → "Notes.pdf". */
    Q_INVOKABLE QString withSuffix(const QString &name, const QString &suffix) const;
    /** A picture in Zirah Pictures. */
    Q_INVOKABLE void openPicture(const QString &path) const;
    /** A link from a note: Markdown and text files and folders in Notes, the rest with their own app. */
    Q_INVOKABLE void openLink(const QString &link);

  signals:
    void settingsChanged();

  private:
    explicit NotesApp(QObject *parent = nullptr);
    QSettings m_settings;
};
