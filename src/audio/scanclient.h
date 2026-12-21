#pragma once
// The app's side of the sealed scanner (scan/main.cpp): starts
// zirah-audio-scan with the folders it may read, writes it the paths and
// hands on each JSON line it answers. If a file kills the scanner (a file
// made to attack TagLib or FFmpeg would), that file is answered as unreadable
// and the scanner starts again with the rest.
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QProcess>
#include <QStringList>

namespace Audio
{
class ScanClient : public QObject
{
    Q_OBJECT
  public:
    enum Mode { Tags, Loudness };
    explicit ScanClient(Mode mode, QObject *parent = nullptr);
    ~ScanClient() override;

    /** /usr/libexec/zirah-audio-scan, or the one built beside a program run from its build tree,
     *  or $ZIRAH_AUDIO_SCAN */
    static QString program();

    /** Tags: one group of paths (or several, it's the same). Loudness: each group is an album.
     *  `roots`: the folders the scanner may read (the paths' folders at least). */
    void start(const QStringList &roots, const QList<QStringList> &groups);
    void cancel();
    bool busy() const { return m_proc != nullptr; }
    int total() const { return m_total; }
    int done() const { return m_done; }
    /** For the self-test: handles events until it finishes; false on time-out */
    bool wait(int timeoutMs);

  signals:
    /** A line as the scanner wrote it; a file that stopped the scanner comes as {path, ok: false, error} */
    void result(const QJsonObject &line);
    void progress(int done, int total);
    void finished();

  private:
    void launch();
    void readLines();
    void exited();

    Mode m_mode;
    QProcess *m_proc = nullptr;
    QStringList m_roots;
    QList<QStringList> m_groups;   // not fully answered yet, in order; the first is being read
    int m_answered = 0;            // songs of the first group answered
    int m_restarts = 0, m_total = 0, m_done = 0;
};
}
