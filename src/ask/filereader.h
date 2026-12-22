#pragma once
// Files handed to the professor, read behind walls (the chat window, canvas
// board AIWindow "Files": "Read on this computer by walled readers"). Ask
// Professor never parses a document or a picture itself: it starts Zirah's
// sealed reader, zirah-search-read (src/search/reader: Poppler for PDFs,
// Zirah's own reader for Word, LibreOffice and e-books, Qt's decoders and
// Tesseract for the words in pictures), walled to the folders of the files
// it's given (Landlock), with no network, no writing and no programs
// (seccomp), and reads its answers. One reader per batch of files; it's gone
// when they're read.
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

class FileReader : public QObject
{
    Q_OBJECT
  public:
    explicit FileReader(QObject *parent = nullptr);
    ~FileReader() override;

    /** What a file is before it's read: {ok, why, name, path, folder, kind (text|markdown|code|pdf|office|ebook|photo), bytes} */
    static QVariantMap look(const QString &path);
    /** The reader's program: $ZIRAH_SEARCH_READ, else /usr/libexec/zirah-search-read */
    static QString program();
    /** Tesseract's languages for words in pictures, as the reader's flags ("o", "oU" with Urdu, "oP" with Pashto) */
    static QString pictureFlags();

    /** Read files (paths); returns a job id. fileDone(job, index, result) for each, then finished(job). */
    QString read(const QStringList &paths);
    void cancel(const QString &job);

  signals:
    // {ok, why, name, path, kind, bytes, parts: [..], partWord, title, chars, pages}
    void fileDone(const QString &job, int index, const QVariantMap &result);
    void finished(const QString &job);

  private:
    struct Job
    {
        QString id;
        QStringList paths;
        int next = 0;
    };
    void startNext();
    void ask();
    void answered(const QJsonObject &answer);
    void stopReader();

    QList<Job> m_jobs;
    QProcess *m_proc = nullptr;
    QByteArray m_buffer;
    QTimer m_timeout;
    int m_counter = 0;
};
