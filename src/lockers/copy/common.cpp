// zirah-lockers-copy: what backing up and putting back share (copytool.h)
#include "copytool.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTextStream>

#include <csignal>
#include <cstdio>

namespace lockers::copytool
{
QString Ran::lastError() const
{
    const QStringList lines = QString::fromUtf8(err).trimmed().split(u'\n', Qt::SkipEmptyParts);
    QString l = lines.isEmpty() ? QString::fromUtf8(out).trimmed().section(u'\n', -1) : lines.last().trimmed();
    // podman: "Error: …"
    if (l.startsWith(QLatin1String("Error: "))) l = l.mid(7);
    return l.isEmpty() ? QStringLiteral("it ended with code %1").arg(code) : l;
}

Ran run(const QString &program, const QStringList &args, int waitMs, const QByteArray &input)
{
    Ran r;
    QProcess p;
    p.start(program, args);
    if (!p.waitForStarted(30000)) {
        r.err = QStringLiteral("%1 couldn’t be started").arg(program).toUtf8();
        return r;
    }
    if (!input.isEmpty()) p.write(input);
    p.closeWriteChannel();
    if (!p.waitForFinished(waitMs)) {
        p.kill();
        p.waitForFinished(5000);
        r.err = QStringLiteral("%1 took too long").arg(program).toUtf8();
        return r;
    }
    r.out = p.readAllStandardOutput();
    r.err = p.readAllStandardError();
    r.code = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
    return r;
}

Ran startLocker(const QString &name)
{
    return run(QStringLiteral("/usr/libexec/zirah/zirah-locker-start"), {name, QStringLiteral("start"), name}, 300000);
}

QString home() { return QDir::homePath(); }

QString stateFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/lockers-copies.json");
}

QString settingsFile() { return home() + QStringLiteral("/.config/zirah/lockers/copies.json"); }

QString progressFile()
{
    QString run = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (run.isEmpty()) run = QDir::tempPath();
    return run + QStringLiteral("/zirah-lockers/copy-progress.json");
}

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}

bool writeJson(const QString &path, const QJsonObject &o)
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    return f.commit();
}

void say(const QString &locker, const QString &text)
{
    const QString line = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")) + QStringLiteral("  ")
                         + (locker.isEmpty() ? QString() : locker.leftJustified(12) + u' ') + text;
    std::fprintf(stdout, "%s\n", line.toUtf8().constData());
    std::fflush(stdout);
    const QString log = QFileInfo(stateFile()).path() + QStringLiteral("/lockers-copies.log");
    QDir().mkpath(QFileInfo(log).path());
    QFile f(log);
    // The log keeps about the last few weeks: started afresh past 1 MB
    if (f.size() > (1 << 20)) f.remove();
    if (f.open(QIODevice::Append)) f.write(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd ")).toUtf8() + line.toUtf8() + '\n');
}

QString sizeWords(qint64 b)
{
    if (b < 1000) return QStringLiteral("%1 B").arg(b);
    if (b < 1000 * 1000) return QStringLiteral("%1 KB").arg(qRound(b / 1000.0));
    if (b < 1000LL * 1000 * 1000) return QStringLiteral("%1 MB").arg(qRound(b / 1e6));
    return QStringLiteral("%1 GB").arg(QString::number(b / 1e9, 'f', b < 10e9 ? 1 : 0));
}

QString secondsWords(qint64 s)
{
    if (s < 60) return QStringLiteral("%1 s").arg(s);
    if (s < 3600) return s % 60 ? QStringLiteral("%1 min %2 s").arg(s / 60).arg(s % 60) : QStringLiteral("%1 min").arg(s / 60);
    return QStringLiteral("%1 h %2 min").arg(s / 3600).arg((s % 3600) / 60);
}

Progress &progress()
{
    static Progress p;
    return p;
}

void Progress::write(bool force)
{
    static QElapsedTimer last;
    if (!force && last.isValid() && last.elapsed() < 1000) return;
    last.start();
    o.insert(QStringLiteral("pid"), QCoreApplication::applicationPid());
    o.insert(QStringLiteral("at"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    writeJson(progressFile(), o);
}

void Progress::clear() { QFile::remove(progressFile()); }

bool validName(const QString &name)
{
    static const QRegularExpression re(QStringLiteral("^[a-zA-Z0-9][a-zA-Z0-9_.-]{0,127}$"));
    return re.match(name).hasMatch();
}

// ---- Upload ------------------------------------------------------------------

Upload::Upload(const QString &locker, const QString &part, const QString &copy, const QString &kind)
    : m_locker(locker), m_part(part), m_copy(copy), m_kind(kind)
{
    m_p.setProgram(QStringLiteral("zirah-backup"));
}

Upload::~Upload()
{
    if (m_p.state() != QProcess::NotRunning) abort();
}

bool Upload::startStdin(const QString &file)
{
    m_p.setArguments({QStringLiteral("locker"), QStringLiteral("put"), m_locker, m_part, m_copy, m_kind, QStringLiteral("--stdin"), file});
    m_p.start();
    if (!m_p.waitForStarted(30000)) {
        m_why = QStringLiteral("zirah-backup couldn’t be started");
        return false;
    }
    return true;
}

bool Upload::startPaths(const QStringList &paths, const QStringList &excludes)
{
    QStringList a{QStringLiteral("locker"), QStringLiteral("put"), m_locker, m_part, m_copy, m_kind};
    for (const QString &e : excludes) a << QStringLiteral("--exclude") << e;
    a << QStringLiteral("--") << paths;
    m_p.setArguments(a);
    m_p.start();
    m_p.closeWriteChannel();
    if (!m_p.waitForStarted(30000)) {
        m_why = QStringLiteral("zirah-backup couldn’t be started");
        return false;
    }
    return true;
}

void Upload::pump()
{
    m_buffer += m_p.readAllStandardOutput();
    int nl;
    while ((nl = m_buffer.indexOf('\n')) >= 0) {
        const QJsonObject o = QJsonDocument::fromJson(m_buffer.left(nl)).object();
        m_buffer.remove(0, nl + 1);
        const QString type = o.value(QLatin1String("message_type")).toString();
        if (type == QLatin1String("status")) {
            m_done = o.value(QLatin1String("bytes_done")).toInteger();
            progress().set(QStringLiteral("partRead"), m_done);
            progress().set(QStringLiteral("partTotal"), o.value(QLatin1String("total_bytes")).toInteger());
            progress().write();
        } else if (type == QLatin1String("summary")) {
            m_snapshot = o.value(QLatin1String("snapshot_id")).toString();
            m_added = o.value(QLatin1String("data_added_packed")).toInteger(o.value(QLatin1String("data_added")).toInteger());
            m_bytes = o.value(QLatin1String("total_bytes_processed")).toInteger();
        } else if (type == QLatin1String("error")) {
            const QString e = o.value(QLatin1String("error")).toObject().value(QLatin1String("message")).toString();
            if (!e.isEmpty()) m_why = e;
        }
    }
}

bool Upload::write(const char *data, qint64 length)
{
    if (m_p.state() != QProcess::Running) {
        m_why = QStringLiteral("the backup stopped taking it");
        return false;
    }
    m_p.write(data, length);
    // At most a few MB waiting: the backup takes it as fast as it can store it
    while (m_p.bytesToWrite() > (8 << 20)) {
        if (!m_p.waitForBytesWritten(5000) && m_p.state() != QProcess::Running) {
            m_why = QStringLiteral("the backup stopped taking it");
            return false;
        }
        pump();
    }
    pump();
    return true;
}

bool Upload::relay(QProcess &producer, const std::function<void(qint64)> &read)
{
    qint64 total = 0;
    for (;;) {
        const bool more = producer.waitForReadyRead(2000);
        const QByteArray chunk = producer.readAllStandardOutput();
        if (!chunk.isEmpty()) {
            total += chunk.size();
            if (read) read(total);
            if (!write(chunk)) {
                producer.kill();
                producer.waitForFinished(10000);
                abort();
                return false;
            }
        }
        if (!more && producer.state() == QProcess::NotRunning) break;
        pump();
    }
    const QByteArray rest = producer.readAllStandardOutput();
    if (!rest.isEmpty() && !write(rest)) {
        abort();
        return false;
    }
    producer.waitForFinished(-1);
    if (producer.exitStatus() != QProcess::NormalExit || producer.exitCode() != 0) {
        Ran r;
        r.code = producer.exitCode();
        r.err = producer.readAllStandardError();
        m_why = r.lastError();
        abort();
        return false;
    }
    return true;
}

bool Upload::finish()
{
    if (m_p.state() == QProcess::Running) {
        m_p.closeWriteChannel();
        while (!m_p.waitForFinished(1000)) {
            pump();
            if (m_p.state() == QProcess::NotRunning) break;
        }
    }
    pump();
    m_buffer += '\n';
    pump();
    m_code = m_p.exitStatus() == QProcess::NormalExit ? m_p.exitCode() : -1;
    const QString err = QString::fromUtf8(m_p.readAllStandardError()).trimmed();
    // 3: some files couldn't be read (one in a box's home owned by another of
    // its users): kept, with what could be read
    if ((m_code == 0 || m_code == 3) && !m_snapshot.isEmpty()) return true;
    if (m_why.isEmpty()) m_why = err.isEmpty() ? QStringLiteral("the backup ended with code %1").arg(m_code) : err.section(u'\n', -1);
    return false;
}

void Upload::abort()
{
    if (m_p.state() == QProcess::NotRunning) return;
    // restic stops without making a snapshot on SIGINT
    ::kill(pid_t(m_p.processId()), SIGINT);
    if (!m_p.waitForFinished(30000)) {
        m_p.kill();
        m_p.waitForFinished(5000);
    }
    m_snapshot.clear();
}
}
