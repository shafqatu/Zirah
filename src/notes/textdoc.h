#pragma once
// One text file in a Notes window: reading it (encoding, line endings, refusing
// what isn't text), saving it safely, noticing when another program changes
// it, and a recovery copy of unsaved changes. Also find and replace over the
// editor's QTextDocument, so they join the editor's undo history.
#include <QDateTime>
#include <QFileSystemWatcher>
#include <QObject>
#include <QPoint>
#include <QQmlEngine>
#include <QQuickTextDocument>
#include <QVariantMap>

class QTextDocument;

class TextDocument : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString path READ path NOTIFY pathChanged)           // empty while untitled
    Q_PROPERTY(QString name READ name NOTIFY pathChanged)
    Q_PROPERTY(bool exists READ exists NOTIFY pathChanged)          // false for a new file not saved yet
    Q_PROPERTY(bool readOnly READ readOnly NOTIFY pathChanged)
    Q_PROPERTY(QString encoding READ encoding NOTIFY formatChanged) // UTF-8, UTF-8 with BOM, UTF-16 LE/BE, Latin-1
    Q_PROPERTY(bool crlf READ crlf NOTIFY formatChanged)
    Q_PROPERTY(QString diskState READ diskState NOTIFY diskStateChanged) // "", "changed", "gone"

  public:
    explicit TextDocument(QObject *parent = nullptr);

    QString path() const { return m_path; }
    QString name() const;
    bool exists() const { return m_exists; }
    bool readOnly() const { return m_readOnly; }
    QString encoding() const { return m_encoding; }
    bool crlf() const { return m_crlf; }
    QString diskState() const { return m_diskState; }

    /** Start an untitled document (or a new file at `path`). */
    Q_INVOKABLE void reset(const QString &path = QString());
    /** Read a file: { ok, text, error }. A path that doesn't exist yet opens as a new file. */
    Q_INVOKABLE QVariantMap load(const QString &pathOrUrl);
    /** Write the text: { ok, newer, error, note }. With no path, saves where it came from. */
    Q_INVOKABLE QVariantMap save(const QString &text, const QString &path = QString(), bool overwriteNewer = false);
    /** Take the file as it is on disk now as the version this window edits. */
    Q_INVOKABLE void acceptDiskVersion();

    // Recovery copies of unsaved text (~/.local/state/zirah/notes, private to the user)
    Q_INVOKABLE void stash(const QString &text);
    Q_INVOKABLE void discardStash();
    /** Take over a recovery copy: { ok, text }. The document points at the copy's file. */
    Q_INVOKABLE QVariantMap restoreStash(const QString &id);
    static QString stashDir();
    /** Recovery copies left by Notes windows that are no longer running. */
    static QStringList orphanedStashes();
    static QString stashPath(const QString &id);   // the file a copy belongs to ("" if untitled)

    // Editor helpers (the editor's QTextDocument)
    Q_INVOKABLE void prepare(QQuickTextDocument *doc, qreal lineHeight);
    Q_INVOKABLE QPoint lineColumn(QQuickTextDocument *doc, int position) const;
    Q_INVOKABLE int lineCount(QQuickTextDocument *doc) const;
    Q_INVOKABLE int positionOfLine(QQuickTextDocument *doc, int line) const;
    /** Side by side: the line (from 0, fractional) at a height of the laid-out text, and back. */
    Q_INVOKABLE qreal lineAtY(QQuickTextDocument *doc, qreal y) const;
    Q_INVOKABLE qreal yOfLine(QQuickTextDocument *doc, qreal line) const;
    /** The index-th Markdown checkbox ("[ ]" or "[x]") in a text: { start, end, checked }, start -1 if none. */
    Q_INVOKABLE QVariantMap taskBox(const QString &text, int index) const;
    Q_INVOKABLE QVariantMap find(QQuickTextDocument *doc, const QString &needle, int from, bool backward, bool matchCase) const;
    Q_INVOKABLE QVariantMap matchInfo(QQuickTextDocument *doc, const QString &needle, int selectionStart, bool matchCase) const;
    Q_INVOKABLE int replaceAll(QQuickTextDocument *doc, const QString &needle, const QString &replacement, bool matchCase);
    Q_INVOKABLE bool replaceSelection(QQuickTextDocument *doc, int start, int end, const QString &replacement);

  signals:
    void pathChanged();
    void formatChanged();
    void diskStateChanged();

  private:
    void setPath(const QString &path);
    void setDiskState(const QString &state);
    void rememberDisk();
    void watch();
    void onDiskChanged();
    void readFormat(const QByteArray &bytes);

    QString m_path;
    bool m_exists = false;
    bool m_readOnly = false;
    QString m_encoding = QStringLiteral("UTF-8");
    bool m_crlf = false;
    QString m_diskState;
    QDateTime m_diskTime;
    qint64 m_diskSize = -1;
    QString m_stashId;
    QFileSystemWatcher m_watcher;
};
