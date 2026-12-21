#pragma once
// The recordings in ~/Music/Recordings, for the list: a model QML shows
// grouped by day (section "day"), searched over names, tags and marker
// names, sorted by date, name, length or size.
//
// What is known about each file (length, size, format, waveform peaks,
// markers, tags, the preset it was made with) is kept in an index in
// ~/.local/share/zirah/recorder/: index.json, and the peaks compressed in
// peaks/ID.bin. A file the index doesn't know (or that changed) is read in
// the background (FFmpeg for length and chapters, TagLib for tags, a decode
// for the peaks).
//
// Deleting moves to the Trash (Files can put it back); Share hands files to
// Nearby Share; Show in Files opens the folder with the file picked.
#include "basics.h"

#include <QAbstractListModel>
#include <QDateTime>
#include <QHash>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantMap>
#include <optional>

namespace Rec
{
struct Entry
{
    QString path, fileName, name;   // name: without the extension
    qint64 size = 0;
    qint64 mtime = 0;               // ms since 1970, to see a file change
    QDateTime recorded;
    double duration = 0;
    QString codec;                  // opus, flac, aac, pcm_s16le …
    int channels = 0;
    int bits = 16;
    qint64 bitrate = 0;
    QString preset;                 // presets.h id
    Markers markers;
    QVariantMap tags;
    QString peaksId;                // peaks/ID.bin
};

class Recordings : public QAbstractListModel
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Recordings)
    QML_SINGLETON
    Q_PROPERTY(int count READ count NOTIFY countChanged)              // shown (after the search)
    Q_PROPERTY(int total READ total NOTIFY changed)                   // all of them
    Q_PROPERTY(qint64 totalBytes READ totalBytes NOTIFY changed)      // space used by all
    Q_PROPERTY(QString totalText READ totalText NOTIFY changed)       // "48.2 MB"
    Q_PROPERTY(double totalSeconds READ totalSeconds NOTIFY changed)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY searchChanged)
    Q_PROPERTY(QString sortBy READ sortBy WRITE setSortBy NOTIFY sortChanged)   // date, name, length, size
    Q_PROPERTY(bool ascending READ ascending WRITE setAscending NOTIFY sortChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)                // reading new files
    Q_PROPERTY(QString folder READ folder CONSTANT)

  public:
    enum Role {
        PathRole = Qt::UserRole + 1, FileNameRole, NameRole, SizeRole, SizeTextRole, DurationRole, DurationTextRole,
        RecordedRole, DayRole, DayLabelRole, TimeTextRole, FormatRole, PresetRole, ChannelsRole, MarkersRole,
        MarkerCountRole, TagsRole, ThumbRole, GroupRole, PresetNameRole
    };

    static Recordings *instance();
    static Recordings *create(QQmlEngine *, QJSEngine *);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return int(m_view.size()); }
    int total() const { return int(m_all.size()); }
    qint64 totalBytes() const;
    QString totalText() const;
    double totalSeconds() const;
    QString search() const { return m_search; }
    void setSearch(const QString &s);
    QString sortBy() const { return m_sortBy; }
    void setSortBy(const QString &s);
    bool ascending() const { return m_ascending; }
    void setAscending(bool on);
    bool busy() const { return m_busy > 0; }
    QString folder() const;

    // Reads the folder again (new files in the background)
    Q_INVOKABLE void refresh();
    // {path, name, fileName, size, duration, recorded, format, codec, channels, preset, markers, tags}
    Q_INVOKABLE QVariantMap get(const QString &path) const;
    Q_INVOKABLE QVariantMap at(int row) const;
    Q_INVOKABLE int indexOf(const QString &path) const;
    // The waveform's peaks (basics.h) for a Waveform item
    Q_INVOKABLE QByteArray peaks(const QString &path) const;
    // To the Trash; false (and errorOccurred) when it couldn't go
    Q_INVOKABLE bool remove(const QString &path);
    Q_INVOKABLE bool share(const QStringList &paths);
    Q_INVOKABLE void showInFiles(const QString &path);
    // Markers (during playback): the file's chapters and the index
    Q_INVOKABLE bool setMarkers(const QString &path, const QVariantList &markers);
    Q_INVOKABLE bool addMarker(const QString &path, double time, const QString &name = {});

    // C++ side: a recording made or changed by the app
    void put(const Entry &entry, const QByteArray &peaks);
    void forget(const QString &path);
    void moved(const QString &from, const Entry &entry);   // renamed (peaks kept)
    std::optional<Entry> entry(const QString &path) const;
    QByteArray peaksOf(const QString &path) const;
    // Reads everything now and waits (tests)
    void refreshNow();
    void saveNow();
    // The paths the search shows, in order (tests)
    QStringList visiblePaths() const;
    // Screenshots: made-up recordings (nothing read or saved)
    void setDemo(const QList<Entry> &entries, const QList<QByteArray> &peaks);
    // The day label for a date: Today, Yesterday, "Wednesday 3 December"
    static QString dayLabel(const QDate &day);
    // The list's groups: Today, Yesterday, Last week, then month and year
    static QString groupLabel(const QDate &day);
    // What is known of a file that isn't in the index (or changed); slow (decodes)
    static Entry readFile(const QString &path, QByteArray *peaks);

  signals:
    void countChanged();
    void changed();
    void searchChanged();
    void sortChanged();
    void busyChanged();
    void errorOccurred(const QString &message);

  private:
    explicit Recordings(QObject *parent = nullptr);
    void loadIndex();
    void scheduleSave();
    void rebuild();
    bool matches(const Entry &e, const QStringList &words) const;
    QString peaksFile(const QString &id) const;
    void storePeaks(Entry &e, const QByteArray &peaks);
    QStringList scanFolder(bool *changed);
    void readInBackground(const QStringList &paths);
    void took(const Entry &e, const QByteArray &peaks);

    QHash<QString, Entry> m_all;      // by file name
    QStringList m_view;               // file names shown, in order
    QString m_search, m_sortBy = QStringLiteral("date");
    bool m_ascending = false;
    int m_busy = 0;
    bool m_demo = false;
    QHash<QString, QByteArray> m_demoPeaks;
    QTimer m_save;
    mutable QHash<QString, QByteArray> m_thumbs;   // small waveforms for the list, by file name
};
}
