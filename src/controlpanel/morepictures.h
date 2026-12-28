#pragma once
// Control Panel › Wallpaper › More pictures: Zirah's pictures that aren't in
// the image but on its website (from 0.9.11: the ones 0.9.10 had). The list,
// each file's size and SHA-256, and a small preview of each are in the image
// (index.json "more", /usr/share/zirah/wallpapers/more/<id>.webp). Get
// fetches a picture's files, one at a time, from https://zirah.org/wallpapers/
// through zirah-wallpaper-fetch (sealed; the firewall lets it reach zirah.org
// only) and keeps each only when it is the file index.json names. They go to
// ~/.local/share/zirah/wallpapers/more (zirah::wallpapers::shelfDir()) under
// the image's names, so the picture joins its group (Modern, Classic,
// Technology) on the page and in the slideshow, redrawn in the classic
// themes as the image's are.
#include <QCryptographicHash>
#include <QFile>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QQmlEngine>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <memory>

class MorePictures : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(MorePictures)
    QML_SINGLETON
    // [{ id, name, group, bytes (all its files), have, state ("" | "waiting" |
    //    "getting" | "failed"), done (bytes so far), error, and index.json's
    //    other words: title, maker, whole…, dir (where "whole" is, once fetched) }]
    Q_PROPERTY(QVariantList pictures READ pictures NOTIFY changed)
    Q_PROPERTY(QString folder READ folder CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)

public:
    explicit MorePictures(QObject *parent = nullptr);
    ~MorePictures() override;
    QVariantList pictures() const;
    QString folder() const;
    bool busy() const { return !m_queue.isEmpty(); }
    /** Fetch a picture's files (after any being fetched now). */
    Q_INVOKABLE void get(const QString &id);
    /** Stop fetching it (what came of it so far is thrown away). */
    Q_INVOKABLE void cancel(const QString &id);
    /** Delete a fetched picture's files; it can be fetched again. */
    Q_INVOKABLE bool remove(const QString &id);
    /** The file a theme with this style shows ("" or "unix", "gray", "mono"),
     *  once fetched; otherwise "". */
    Q_INVOKABLE QString path(const QString &id, const QString &style) const;
    /** The shelf's picture this file is, as path() gives it: its id, or "". */
    Q_INVOKABLE QString idOf(const QString &path) const;

signals:
    void changed();
    void got(const QString &id);
    void failed(const QString &id, const QString &why);

private:
    struct File {
        QString name;
        qint64 bytes = 0;
        QByteArray sha256;   // hex
    };
    struct Picture {
        QString id, group;
        QVariantMap words;   // index.json's entry, without "files"
        QList<File> files;
        qint64 bytes = 0;
    };
    const Picture *find(const QString &id) const;
    bool have(const Picture &p) const;
    void next();              // the next file of the picture first in the queue
    void finishFile(int exitCode);
    void fail(const QString &id, const QString &why);
    void stop();              // the fetch now on, and its part-file
    void notify();            // changed(), at most every 120 ms while fetching

    QList<Picture> m_pictures;
    QStringList m_queue;      // ids, the first being fetched
    QHash<QString, QString> m_errors;
    QPointer<QProcess> m_proc;
    std::unique_ptr<QFile> m_part;
    QCryptographicHash m_hash{QCryptographicHash::Sha256};
    File m_file;              // the file being fetched
    qint64 m_doneBefore = 0;  // its picture's files fetched before it
    qint64 m_doneNow = 0;     // of it
    QString m_stderr;
    QTimer m_throttle;
    bool m_dirty = false;
};
