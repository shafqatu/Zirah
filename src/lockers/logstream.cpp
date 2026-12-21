#include "logstream.h"

#include <QDateTime>
#include <QRegularExpression>
#include <QTimer>

namespace lockers
{
static const int kKeep = 3000;

LogStream::LogStream(QObject *parent)
    : QObject(parent), m_lines(new zirah::RowsModel({"key", "at", "src", "text", "kind", "hit"}, this))
{
}

LogStream::~LogStream()
{
    if (m_proc) { m_proc->disconnect(this); m_proc->kill(); m_proc->waitForFinished(500); }
}

void LogStream::setName(const QString &n)
{
    if (m_name == n) return;
    m_name = n;
    emit nameChanged();
    restart();
}

void LogStream::setFollow(bool on)
{
    if (m_follow == on) return;
    m_follow = on;
    emit followChanged();
    restart();
}

void LogStream::setFilter(const QString &f)
{
    if (m_filter == f) return;
    m_filter = f;
    emit filterChanged();
    rebuild();
}

void LogStream::setLevel(const QString &l)
{
    if (m_level == l) return;
    m_level = l;
    emit filterChanged();
    rebuild();
}

void LogStream::restart()
{
    if (m_proc) { m_proc->disconnect(this); m_proc->kill(); m_proc->deleteLater(); }
    m_all.clear();
    m_pending.clear();
    m_out.clear();
    m_err.clear();
    m_warnings = m_errors = 0;
    m_lines->clear();
    emit countsChanged();
    if (m_name.isEmpty()) return;
    auto *p = new QProcess(this);
    m_proc = p;
    connect(p, &QProcess::readyReadStandardOutput, this, [this] { read(QProcess::StandardOutput); });
    connect(p, &QProcess::readyReadStandardError, this, [this] { read(QProcess::StandardError); });
    QStringList args{"logs", "--timestamps", "--tail", "500"};
    if (m_follow) args << "--follow";
    args << m_name;
    p->start("podman", args);
}

void LogStream::read(QProcess::ProcessChannel channel)
{
    if (!m_proc) return;
    const bool err = channel == QProcess::StandardError;
    QByteArray &buf = err ? m_err : m_out;
    buf += err ? m_proc->readAllStandardError() : m_proc->readAllStandardOutput();
    int nl;
    while ((nl = buf.indexOf('\n')) >= 0) {
        add(QString::fromUtf8(buf.left(nl)), err);
        buf.remove(0, nl + 1);
    }
    if (!m_flushQueued) {
        m_flushQueued = true;
        QTimer::singleShot(120, this, [this] {
            m_flushQueued = false;
            QVariantList shown;
            for (const QVariant &v : std::as_const(m_pending))
                if (shows(v.toMap())) shown << v;
            m_pending.clear();
            if (!shown.isEmpty()) m_lines->append(shown);
            // Keep the newest lines only
            if (m_lines->count() > kKeep) rebuild();
            emit countsChanged();
            emit appended();
        });
    }
}

void LogStream::add(const QString &raw, bool err)
{
    // podman logs --timestamps: "2026-12-02T10:41:02.123456789Z text"
    QString at, text = raw;
    static const QRegularExpression ts("^(\\d{4}-\\d\\d-\\d\\dT[0-9:.]+(?:Z|[+-]\\d\\d:\\d\\d))\\s");
    const auto m = ts.match(raw);
    if (m.hasMatch()) {
        QDateTime t = QDateTime::fromString(m.captured(1), Qt::ISODateWithMs);
        if (!t.isValid()) t = QDateTime::fromString(m.captured(1).section('.', 0, 0) + 'Z', Qt::ISODate);
        at = t.isValid() ? t.toLocalTime().toString("HH:mm:ss") : QString();
        text = raw.mid(m.capturedLength());
    }
    static const QRegularExpression errorRe("\\b(error|fatal|panic|exception|failed|emerg|crit)\\b", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression warnRe("\\b(warn|warning|deprecated)\\b", QRegularExpression::CaseInsensitiveOption);
    const QString kind = errorRe.match(text).hasMatch() ? QStringLiteral("error") : warnRe.match(text).hasMatch() ? QStringLiteral("warn") : QString();
    if (kind == "error") ++m_errors;
    else if (kind == "warn") ++m_warnings;
    const QVariantMap row{{"key", QString::number(++m_serial)}, {"at", at}, {"src", err ? "err" : "out"}, {"text", text.left(2000)},
                          {"kind", kind}, {"hit", QString()}};
    m_all << row;
    if (m_all.size() > kKeep) m_all.removeFirst();
    m_pending << row;
}

bool LogStream::shows(const QVariantMap &row) const
{
    if (m_level == "errors" && row.value("kind") != "error") return false;
    if (m_level == "warnings" && row.value("kind").toString().isEmpty()) return false;
    if (!m_filter.isEmpty() && !row.value("text").toString().contains(m_filter, Qt::CaseInsensitive)) return false;
    return true;
}

void LogStream::rebuild()
{
    QVariantList rows;
    for (const QVariant &v : std::as_const(m_all))
        if (shows(v.toMap())) rows << v;
    while (rows.size() > kKeep) rows.removeFirst();
    m_lines->setRows(rows);
    emit appended();
}

QString LogStream::allText() const
{
    QStringList out;
    for (const QVariant &v : m_all) out << v.toMap().value("at").toString() + ' ' + v.toMap().value("text").toString();
    return out.join('\n');
}
}
