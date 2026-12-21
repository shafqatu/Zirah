#include "diaryinfo.h"
#include "../language/language.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>

namespace
{
const QString kTool = QStringLiteral("/usr/bin/zirah-diary");
bool sample() { return qEnvironmentVariableIntValue("ZIRAH_DIARY_SAMPLE") > 0; }

// One plain line, whoever wrote it: no line breaks, and none of the marks that
// turn text round ("exe.pdf" for a name that ends in fdp.exe)
QString plain(const QString &text)
{
    QString out;
    for (const QChar c : text.left(4096)) {
        const char16_t u = c.unicode();
        if ((u >= 0x202A && u <= 0x202E) || (u >= 0x2066 && u <= 0x2069) || u == 0x200E || u == 0x200F) continue;
        out += c.category() == QChar::Other_Control || c.category() == QChar::Separator_Line || c.category() == QChar::Separator_Paragraph ? QChar(u' ') : c;
    }
    return out;
}

QJsonValue plain(const QJsonValue &v)
{
    if (v.isString()) return plain(v.toString());
    if (v.isArray()) {
        QJsonArray out;
        for (const QJsonValue &x : v.toArray()) out.append(plain(x));
        return out;
    }
    if (v.isObject()) {
        QJsonObject out;
        const QJsonObject o = v.toObject();
        // (a path is a path: it's what opens the file, and is shown through fileWords)
        for (auto it = o.begin(); it != o.end(); ++it) out.insert(it.key(), it.key() == QLatin1String("path") ? it.value() : plain(it.value()));
        return out;
    }
    return v;
}
}

DiaryInfo::DiaryInfo(QObject *parent) : QObject(parent)
{
    m_again.setInterval(30000);
    connect(&m_again, &QTimer::timeout, this, &DiaryInfo::refresh);
}

QString DiaryInfo::picture() const { return sample() ? qEnvironmentVariable("ZIRAH_DIARY_SAMPLE_OPEN") : QString(); }

void DiaryInfo::ask(const QString &kind, const QStringList &args, Then then)
{
    if (QProcess *old = m_asking.take(kind)) {
        old->disconnect(this);
        connect(old, &QProcess::finished, old, &QObject::deleteLater);
    }
    auto *p = new QProcess(this);
    m_asking.insert(kind, p);
    const auto over = [this, p, kind, then](int code) {
        if (m_asking.value(kind) == p) m_asking.remove(kind);
        QJsonObject last;
        for (const QByteArray &line : p->readAllStandardOutput().split('\n'))
            if (!line.trimmed().isEmpty()) last = plain(QJsonValue(QJsonDocument::fromJson(line).object())).toObject();
        p->deleteLater();
        then(last, code);
    };
    connect(p, &QProcess::finished, this, [over](int code, QProcess::ExitStatus how) { over(how == QProcess::NormalExit ? code : 1); });
    connect(p, &QProcess::errorOccurred, this, [over](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) over(127); });
    p->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    p->start(kTool, args);
}

void DiaryInfo::refresh()
{
    ask(QStringLiteral("week"), {QStringLiteral("week")}, [this](const QJsonObject &o, int code) {
        m_silent = code != 0;
        m_answered = true;
        if (code == 0) m_week = o.toVariantMap();
        emit weekChanged();
    });
    if (!m_key.isEmpty()) look(m_key, m_date);
}

void DiaryInfo::watching(bool on)
{
    if (!on) {
        m_again.stop();
        m_key.clear();
        return;
    }
    m_again.start();
    refresh();
}

void DiaryInfo::look(const QString &key, const QString &day)
{
    if (key != m_key || day != m_date) {
        m_day.clear();
        emit dayChanged();
    }
    m_key = key;
    m_date = day;
    if (key.isEmpty()) return;
    QStringList args{QStringLiteral("show"), key};
    if (!day.isEmpty()) args << QStringLiteral("--day") << day;
    ask(QStringLiteral("show"), args, [this](const QJsonObject &o, int code) {
        if (code == 0) m_day = o.toVariantMap();
        else m_day = {{QStringLiteral("failed"), o.value(QLatin1String("error")).toString()}};
        emit dayChanged();
    });
}

void DiaryInfo::lookBack(const QString &key)
{
    if (m_ways.value(QStringLiteral("key")).toString() != key) {
        m_ways.clear();
        emit waysChanged();
    }
    ask(QStringLiteral("ways"), {QStringLiteral("ways"), key}, [this](const QJsonObject &o, int code) {
        m_ways = o.toVariantMap();
        if (code != 0) m_ways.insert(QStringLiteral("failed"), o.value(QLatin1String("error")).toString());
        emit waysChanged();
    });
}

void DiaryInfo::lookSince(const QString &key, const QString &way)
{
    m_since.clear();
    emit sinceChanged();
    if (way.isEmpty()) return;
    ask(QStringLiteral("since"), {QStringLiteral("since"), key, way}, [this](const QJsonObject &o, int code) {
        if (code == 0) m_since = o.toVariantMap();
        emit sinceChanged();
    });
}

void DiaryInfo::readSettings()
{
    ask(QStringLiteral("settings"), {QStringLiteral("settings")}, [this](const QJsonObject &o, int code) {
        if (code == 0) m_settings = o.toVariantMap();
        emit settingsChanged();
    });
}

void DiaryInfo::readApps()
{
    ask(QStringLiteral("apps"), {QStringLiteral("apps")}, [this](const QJsonObject &o, int) {
        m_apps = o.value(QLatin1String("apps")).toArray().toVariantList();
        emit appsChanged();
    });
}

// ---- Changes -----------------------------------------------------------------------

void DiaryInfo::set(const QVariantMap &change)
{
    if (m_busy) return;
    m_busy = true;
    emit busyChanged();
    ask(QStringLiteral("set"), {QStringLiteral("set"), QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(change)).toJson(QJsonDocument::Compact))}, [this](const QJsonObject &o, int code) {
        m_busy = false;
        emit busyChanged();
        // (no password given: it stays as it was, and says nothing)
        if (code != 0 && !o.value(QLatin1String("error")).toString().isEmpty()) emit said(tr("That wasn’t changed."));
        readSettings();
        refresh();
    });
}

void DiaryInfo::clear(const QString &key)
{
    if (m_busy) return;
    m_busy = true;
    emit busyChanged();
    ask(QStringLiteral("clear"), key.isEmpty() ? QStringList{QStringLiteral("clear")} : QStringList{QStringLiteral("clear"), key}, [this](const QJsonObject &, int code) {
        m_busy = false;
        emit busyChanged();
        emit said(code == 0 ? tr("The diary is empty.") : tr("The diary wasn’t cleared."));
        readSettings();
        refresh();
    });
}

void DiaryInfo::putBack(const QString &key, const QString &name, const QString &way, bool skipUpdate)
{
    QStringList args{QStringLiteral("put-back"), key, way};
    if (skipUpdate) args << QStringLiteral("--skip-update");
    go(args, {{"key", key}, {"name", name}, {"way", way}, {"undo", false}, {"skipped", skipUpdate}});
}

void DiaryInfo::undo(const QString &key, const QString &name) { go({QStringLiteral("undo"), key}, {{"key", key}, {"name", name}, {"undo", true}}); }

void DiaryInfo::go(const QStringList &args, const QVariantMap &about)
{
    if (m_going.value(QStringLiteral("state")).toString() == QLatin1String("going")) return;
    m_going = about;
    m_going.insert(QStringLiteral("state"), QStringLiteral("going"));
    m_going.insert(QStringLiteral("step"), QStringLiteral("closing"));
    emit goingChanged();
    auto *p = new QProcess(this);
    p->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    const auto read = [this, p] {
        while (p->canReadLine()) {
            const QJsonObject o = QJsonDocument::fromJson(p->readLine()).object();
            for (auto it = o.begin(); it != o.end(); ++it) m_going.insert(it.key() == QLatin1String("done") ? QStringLiteral("finished") : it.key(), plain(it.value()).toVariant());
            if (!o.isEmpty()) emit goingChanged();
        }
    };
    connect(p, &QProcess::readyReadStandardOutput, this, read);
    const auto over = [this, p, read](bool ok) {
        read();
        const QString error = m_going.value(QStringLiteral("error")).toString();
        m_going.insert(QStringLiteral("state"), ok ? QStringLiteral("done") : QStringLiteral("failed"));
        if (!ok && error.isEmpty()) m_going.insert(QStringLiteral("error"), tr("It couldn’t be put back. Everything is as it was."));
        p->deleteLater();
        emit goingChanged();
        lookBack(m_going.value(QStringLiteral("key")).toString());
        refresh();
    };
    connect(p, &QProcess::finished, this, [over](int code, QProcess::ExitStatus how) { over(how == QProcess::NormalExit && code == 0); });
    connect(p, &QProcess::errorOccurred, this, [over](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) over(false); });
    if (sample()) p->start(kTool, args);
    else p->start(QStringLiteral("/usr/bin/systemd-run"), QStringList{QStringLiteral("--user"), QStringLiteral("--pipe"), QStringLiteral("--quiet"), QStringLiteral("--collect"), kTool} + args);
}

void DiaryInfo::skip(const QString &key, bool on)
{
    ask(QStringLiteral("skip"), {QStringLiteral("skip"), key, on ? QStringLiteral("on") : QStringLiteral("off")}, [this, on](const QJsonObject &o, int code) {
        if (code == 0) m_going.insert(QStringLiteral("skipped"), on);
        else emit said(o.value(QLatin1String("error")).toString());
        emit goingChanged();
    });
}

void DiaryInfo::goingSeen()
{
    if (m_going.value(QStringLiteral("state")).toString() == QLatin1String("going")) return;
    m_going.clear();
    emit goingChanged();
}

// ---- Elsewhere ---------------------------------------------------------------------------

void DiaryInfo::openOlder(const QString &path) { QProcess::startDetached(QStringLiteral("/usr/bin/zirah-files"), {QStringLiteral("--older-versions"), path}); }

void DiaryInfo::openMayUse(const QString &key)
{
    if (key.startsWith(QLatin1String("flatpak:"))) QProcess::startDetached(QStringLiteral("/usr/bin/zirah-store"), {QStringLiteral("--app"), key.mid(8)});
    else if (key.startsWith(QLatin1String("box:"))) QProcess::startDetached(QStringLiteral("/usr/bin/zirah-lockers"), {key.section(u':', 1, 1)});
}

QVariantMap DiaryInfo::fileWords(const QString &path) const
{
    const QString home = QDir::homePath() + u'/', dir = QFileInfo(path).path() + u'/';
    QString where = dir.startsWith(home) ? dir.mid(home.size()).chopped(dir == home ? 0 : 1) : dir.chopped(1);
    if (where.isEmpty()) where = tr("Home folder");
    return {{"name", plain(QFileInfo(path).fileName())}, {"where", plain(where)}};
}

QString DiaryInfo::sizeWords(double bytes) const
{
    const qint64 b = qint64(qMax(0.0, bytes));
    return zirah::language::digits(QLocale().formattedDataSize(b, b >= 1'000'000'000 ? 1 : 0, QLocale::DataSizeSIFormat));
}
