// zirah-box-idle: stops the Linux boxes whose "Stop when I'm not using it"
// is on (Lockers, a box's page) once nothing of the person's has run in them
// for the minutes they chose. What counts as theirs is boxuse.h's business:
// apps, open terminals and servers, with or without a window.
//
// Runs as the person (user unit zirah-box-idle.service, started by its path
// unit while ~/.config/zirah/lockers/box-idle.json exists; Lockers writes it
// and deletes it with the last switch). Once a minute it looks at the running
// boxes; a box is in use when
//   - a program of the person's runs in it, or
//   - it used the processor since the last look (an idle box uses none: 0 µs
//     in a minute, measured with its X server on, also after apps closed),
//     which shows what came and went in between, or
//   - zirah-box opened something from it (it touches the box's lock file).
// Time the computer slept doesn't count. Right before stopping it looks once
// more, holding the box's lock, so an app opened at that moment waits for the
// stop and then starts the box again.
//
// It tells Lockers what it sees in $XDG_RUNTIME_DIR/zirah-lockers/box-idle.json.
// Podman runs only to name a container that's new here and to stop a box.
// 12 December 2026.
#include "boxuse.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QTimer>

#include <cstdio>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace lockers;

static QString configFile() { return QDir::homePath() + QStringLiteral("/.config/zirah/lockers/box-idle.json"); }
static QString stateFile() { return QFileInfo(boxLockFile(QStringLiteral("x"))).path() + QStringLiteral("/box-idle.json"); }

static QJsonObject readObject(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.read(1 << 20)).object() : QJsonObject();
}

static qint64 lastOpened(const QString &box)
{
    struct stat st;
    return stat(QFile::encodeName(boxLockFile(box)).constData(), &st) == 0 ? qint64(st.st_mtim.tv_sec) * 1000000000 + st.st_mtim.tv_nsec : 0;
}

class Agent : public QObject
{
  public:
    Agent()
    {
        QDir().mkpath(QFileInfo(stateFile()).path());
        // When boxes stopped by themselves, from before a restart of this
        m_stopped = readObject(stateFile()).value(QStringLiteral("stopped")).toObject();
        m_watch.addPath(QFileInfo(configFile()).path());
        // Between the minutes: when the switches changed, and, so that Lockers'
        // page is right, when zirah-box opens something (it touches the box's
        // lock file here) or the page asks (box-idle.look, while it's shown)
        m_watch.addPath(QFileInfo(stateFile()).path());
        connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, [this] { if (!m_soon.isActive()) m_soon.start(); });
        m_soon.setSingleShot(true);
        m_soon.setInterval(1000);
        connect(&m_soon, &QTimer::timeout, this, [this] { look(); });
        m_minute.setTimerType(Qt::VeryCoarseTimer);
        // (shorter for tests)
        m_minute.setInterval(qMax(1, qEnvironmentVariableIntValue("ZIRAH_BOX_IDLE_EVERY") ?: 60) * 1000);
        connect(&m_minute, &QTimer::timeout, this, [this] { look(); });
        m_minute.start();
        QTimer::singleShot(0, this, [this] { look(); });
    }

  private:
    struct Seen
    {
        QElapsedTimer since;   // the last time it was in use; doesn't count the computer's sleep
        quint64 cpu = 0;
        qint64 opened = 0;
    };

    void look()
    {
        if (!QFile::exists(configFile())) {   // the last switch went off
            QFile::remove(stateFile());
            QCoreApplication::quit();
            return;
        }
        const QJsonObject wanted = readObject(configFile()).value(QStringLiteral("boxes")).toObject();
        const QStringList ids = runningContainers();
        QHash<QString, Seen> seen;
        QJsonObject boxes;
        for (const QString &id : ids) {
            const QString box = boxNamed(id);
            const int minutes = box.isEmpty() ? 0 : wanted.value(box).toInt();
            if (minutes <= 0) continue;
            m_stopped.remove(box);
            const BoxUse use = boxUse(id);
            if (!use.running) continue;
            Seen s = m_seen.value(id);
            const qint64 opened = lastOpened(box);
            // Its first look, a program, processor time (less than before: it was
            // started again meanwhile), or something opened from it
            if (!s.since.isValid() || use.any() || use.cpu < s.cpu || use.cpu - s.cpu > kQuietUsec || opened != s.opened) s.since.start();
            s.cpu = use.cpu;
            s.opened = opened;
            const qint64 left = qint64(minutes) * 60000 - s.since.elapsed();
            if (left <= 2000 && stop(id, box, s)) continue;
            seen.insert(id, s);
            boxes.insert(box, QJsonObject{{"programs", QJsonArray::fromStringList(use.programs)}, {"terminals", use.terminals},
                                          {"minutesLeft", int((qMax<qint64>(left, 0) + 59999) / 60000)}});
        }
        m_seen = seen;
        for (auto it = m_names.begin(); it != m_names.end();) it = ids.contains(it.key()) ? std::next(it) : m_names.erase(it);
        report(boxes);
    }

    // The box's name; empty for a container that isn't a box
    QString boxNamed(const QString &id)
    {
        if (const auto it = m_names.constFind(id); it != m_names.constEnd()) return *it;
        QProcess p;
        p.start(QStringLiteral("podman"), {"container", "inspect", "--format", "{{index .Config.Labels \"org.zirah.box\"}} {{.Name}}", id});
        if (!p.waitForFinished(20000) || p.exitCode() != 0) return {};   // gone already, or asked again next time
        const QString out = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
        const QString name = out.startsWith(QLatin1String("1 ")) ? out.mid(2) : QString();
        m_names.insert(id, name);
        return name;
    }

    bool stop(const QString &id, const QString &box, Seen &s)
    {
        const int fd = open(QFile::encodeName(boxLockFile(box)).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        if (fd < 0) return false;
        bool stopped = false;
        const BoxUse now = flock(fd, LOCK_EX | LOCK_NB) == 0 ? boxUse(id) : BoxUse();
        // Nothing came up since the look a moment ago (no lock: something is opening from it)
        if (now.running && !now.any() && now.cpu - s.cpu <= kQuietUsec && lastOpened(box) == s.opened) {
            QProcess p;
            p.setProcessChannelMode(QProcess::MergedChannels);
            p.start(QStringLiteral("podman"), {"stop", "--time", "10", box});
            stopped = p.waitForFinished(60000) && p.exitCode() == 0;
            if (stopped) {
                m_stopped.insert(box, double(QDateTime::currentMSecsSinceEpoch()));
                fprintf(stderr, "%s stopped: nothing of yours ran in it for %lld min\n", qPrintable(box), (long long)(s.since.elapsed() / 60000));
            } else {
                fprintf(stderr, "%s didn't stop: %s\n", qPrintable(box), p.readAll().trimmed().constData());
            }
        }
        close(fd);
        if (!stopped) s.since.start();
        return stopped;
    }

    void report(const QJsonObject &boxes)
    {
        const QByteArray out = QJsonDocument(QJsonObject{{"boxes", boxes}, {"stopped", m_stopped}}).toJson(QJsonDocument::Compact);
        if (out == m_told) return;
        QSaveFile f(stateFile());
        if (f.open(QIODevice::WriteOnly) && f.write(out) == out.size() && f.commit()) m_told = out;
    }

    // Half a millisecond between two looks: in an idle box nothing at all
    // runs, and even "true" through podman exec costs 1 ms (measured)
    static constexpr quint64 kQuietUsec = 500;
    QFileSystemWatcher m_watch;
    QTimer m_minute, m_soon;
    QHash<QString, Seen> m_seen;       // container ID → what was seen of it
    QHash<QString, QString> m_names;   // container ID → box
    QJsonObject m_stopped;             // box → when it stopped by itself (ms)
    QByteArray m_told;
};

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-box-idle"));
    Agent agent;
    return app.exec();
}
