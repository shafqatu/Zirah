#include "olderversions.h"

#include "backupcore.h"
#include "opener.h"
#include "versionsclient.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QUrl>
#include <QtConcurrent>

#include <csignal>

using oldfile::Change;
using oldfile::Source;

// ---- PageModel -------------------------------------------------------------

int PageModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.isEmpty() ? m_blocks.size() : m_rows.size());
}

QVariant PageModel::data(const QModelIndex &index, int role) const
{
    const int i = index.row();
    if (i < 0 || i >= rowCount()) return {};
    if (!m_rows.isEmpty()) {
        if (role != Cells) return role == Kind ? QVariant(QStringLiteral("cells")) : QVariant();
        QVariantList cells;
        for (const versions::Cell &c : m_rows.at(i)) cells += QVariantMap{{"t", c.text}, {"x", c.changed}};
        return cells;
    }
    const versions::Shown &b = m_blocks.at(i);
    switch (role) {
    case Kind: return b.kind;
    case Level: return b.level;
    case Html: return b.html;
    case Changed: return b.changed;
    default: return {};
    }
}

QHash<int, QByteArray> PageModel::roleNames() const
{
    return {{Kind, "kind"}, {Level, "level"}, {Html, "html"}, {Changed, "changed"}, {Cells, "cells"}};
}

void PageModel::setBlocks(const QList<versions::Shown> &blocks)
{
    beginResetModel();
    m_blocks = blocks;
    m_rows.clear();
    endResetModel();
}

void PageModel::setRows(const QList<QList<versions::Cell>> &rows)
{
    beginResetModel();
    m_rows = rows;
    m_blocks.clear();
    endResetModel();
}

// ---- OlderVersions ---------------------------------------------------------

OlderVersions::OlderVersions(QObject *parent) : QObject(parent)
{
    // The file itself is looked at a moment after it changed: an app may still be writing
    m_soon.setSingleShot(true);
    m_soon.setInterval(250);
    connect(&m_soon, &QTimer::timeout, this, &OlderVersions::reload);
    connect(VersionsClient::instance(), &VersionsClient::changed, &m_soon, qOverload<>(&QTimer::start));
}

OlderVersions::~OlderVersions()
{
    if (m_find) {
        // restic stops cleanly on SIGINT, taking its lock off the backup
        m_find->disconnect(this);
        m_find->setParent(nullptr);
        connect(m_find, &QProcess::finished, m_find, &QObject::deleteLater);
        if (m_find->processId() > 0) ::kill(pid_t(m_find->processId()), SIGINT);
    }
    if (!m_peek) (void)QtConcurrent::run(oldfile::pool(), [] { oldfile::clear(); });
}

void OlderVersions::setPath(const QString &path)
{
    if (path == m_path) return;
    ++m_turn;
    m_path = path;
    m_kept.clear();
    m_backup.clear();
    m_sources.clear();
    m_entries.clear();
    m_briefs.clear();
    m_view.clear();
    m_ready = m_busy = m_again = m_searching = false;
    m_why.clear();
    m_problem.clear();
    m_state.clear();
    m_message.clear();
    m_undo = 0;
    m_index = 0;
    emit pathChanged();
    emit listChanged();
    emit indexChanged();
    emit viewChanged();
    emit stateChanged();
    if (m_path.isEmpty()) return;
    // Walking through a folder with the arrow keys asks nothing
    if (m_peek) m_soon.start();
    else reload();
}

QString OlderVersions::when(qint64 stamp) const
{
    const QDateTime t = QDateTime::fromMSecsSinceEpoch(stamp);
    const QLocale l;
    const QDate today = QDate::currentDate();
    const QString clock = t.toString(QStringLiteral("HH:mm"));
    if (t.date() == today) return tr("Today, %1").arg(clock);
    return tr("%1, %2").arg(l.toString(t.date(), t.date().year() == today.year() ? QStringLiteral("dddd d MMMM") : QStringLiteral("dddd d MMMM yyyy")), clock);
}

// "…is as it was on Thursday 10 December at 14:05."
QString OlderVersions::sentence(qint64 stamp) const
{
    const QDateTime t = QDateTime::fromMSecsSinceEpoch(stamp);
    const QLocale l;
    const QString clock = t.toString(QStringLiteral("HH:mm"));
    if (t.date() == QDate::currentDate()) return tr("today at %1").arg(clock);
    return tr("on %1 at %2").arg(l.toString(t.date(), t.date().year() == QDate::currentDate().year() ? QStringLiteral("dddd d MMMM") : QStringLiteral("dddd d MMMM yyyy")), clock);
}

// In a file's name: no colon (Windows and phones refuse it)
QString OlderVersions::dated(qint64 stamp)
{
    const QDateTime t = QDateTime::fromMSecsSinceEpoch(stamp);
    return QLocale().toString(t.date(), QStringLiteral("d MMM")).remove(u'.') + u' ' + t.time().toString(QStringLiteral("HH.mm"));
}

void OlderVersions::reload()
{
    if (m_path.isEmpty()) return;
    const quint64 turn = m_turn;
    VersionsClient::instance()->list(m_path, this, [this, turn](const QJsonObject &o, const QString &why) {
        if (turn == m_turn) listed(o, why);
    });
}

void OlderVersions::listed(const QJsonObject &o, const QString &why)
{
    const bool first = !m_ready;
    const QString at = m_sources.value(m_index).source.key;
    m_ready = true;
    m_problem = why;
    m_why = o.value(QLatin1String("why")).toString();
    m_kept.clear();
    for (const QJsonValue &v : o.value(QLatin1String("versions")).toArray())
        m_kept += {{m_path, u'v' + QString::number(v[QLatin1String("id")].toInteger()), v[QLatin1String("time")].toInteger()}, v[QLatin1String("size")].toInteger()};
    std::stable_sort(m_kept.begin(), m_kept.end(), [](const One &a, const One &b) { return a.source.stamp < b.source.stamp; });
    rebuild(first ? QString() : at);
    if (first && !m_peek) searchBackup();
}

void OlderVersions::rebuild(const QString &keep)
{
    const QFileInfo file(m_path);
    const qint64 now = file.lastModified().toMSecsSinceEpoch();
    m_sources.clear();
    // From the backup only what's older than all that's kept here
    const qint64 oldest = m_kept.isEmpty() ? now : m_kept.first().source.stamp;
    for (const One &b : std::as_const(m_backup))
        if (b.source.stamp < oldest - 1000) m_sources += b;
    m_sources += m_kept;
    if (file.exists()) m_sources += {{m_path, QStringLiteral("now"), now}, file.size()};
    qint64 most = 1;
    for (const One &v : std::as_const(m_sources)) most = std::max(most, v.size);

    m_entries.clear();
    const QLocale l;
    const QDate today = QDate::currentDate();
    for (const One &v : std::as_const(m_sources)) {
        const QDateTime t = QDateTime::fromMSecsSinceEpoch(v.source.stamp);
        const bool isNow = v.source.key == QLatin1String("now"), backup = v.source.key.startsWith(u'b');
        const qint64 days = t.date().daysTo(today);
        const QString day = isNow ? tr("Now") : days == 0 ? tr("Today") : days > 0 && days < 7 && !backup ? l.dayName(t.date().dayOfWeek(), QLocale::ShortFormat)
                          : l.toString(t.date(), t.date().year() == today.year() ? QStringLiteral("d MMM") : QStringLiteral("MMM yyyy")).remove(u'.');
        m_entries += QVariantMap{{"key", v.source.key}, {"stamp", v.source.stamp}, {"full", int(v.size * 100 / most)}, {"day", day},
                                 {"clock", t.toString(QStringLiteral("HH:mm"))}, {"when", isNow ? tr("Now") : when(v.source.stamp)}, {"backup", backup}, {"now", isNow}};
    }
    // Stay on the one that was picked; at the start, the one before now
    int index = int(m_sources.size()) - 1;
    for (int i = 0; i < m_sources.size(); ++i)
        if (m_sources.at(i).source.key == keep) index = i;
    if (keep.isEmpty() && m_sources.size() > 1 && m_state != QLatin1String("done")) index = int(m_sources.size()) - 2;
    m_index = std::max(0, index);
    emit listChanged();
    emit indexChanged();
    if (m_peek) brief();
    else compareNow();
}

// ---- Older still: the backup's copies, when its drive is plugged in --------

void OlderVersions::searchBackup()
{
    namespace fb = zirah::backup;
    const fb::Config config = fb::readConfig();
    // (one on another computer, over SSH, isn't asked: that can take a minute)
    if (!config.ready || config.kind != QLatin1String("drive") || fb::repository(config).isEmpty()) return;
    const QString program = QStandardPaths::findExecutable(QStringLiteral("zirah-backup"));
    if (program.isEmpty()) return;
    m_searching = true;
    emit listChanged();
    const quint64 turn = m_turn;
    m_find = new QProcess(this);
    m_find->setStandardErrorFile(QProcess::nullDevice());
    connect(m_find, &QProcess::finished, this, [this, turn, p = m_find.data()](int code) {
        p->deleteLater();
        if (turn != m_turn) return;
        m_searching = false;
        if (code == 0) foundInBackup(p->readAllStandardOutput());
        else emit listChanged();
    });
    m_find->start(program, {QStringLiteral("restic"), QStringLiteral("find"), QStringLiteral("--json"), fb::literalPattern(m_path)});
}

void OlderVersions::foundInBackup(const QByteArray &json)
{
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    const QJsonArray groups = doc.isArray() ? doc.array() : QJsonArray{doc.object()};
    QMap<qint64, One> found;   // each state once, whichever backup it's in
    for (const QJsonValue &g : groups) {
        const QString snapshot = g[QLatin1String("snapshot")].toString();
        for (const QJsonValue &v : g[QLatin1String("matches")].toArray()) {
            if (v[QLatin1String("path")].toString() != m_path || v[QLatin1String("type")].toString() != QLatin1String("file")) continue;
            const QDateTime t = zirah::backup::parseTime(v[QLatin1String("mtime")].toString());
            if (t.isValid() && !snapshot.isEmpty()) found.insert(t.toMSecsSinceEpoch(), {{m_path, u'b' + snapshot, t.toMSecsSinceEpoch()}, v[QLatin1String("size")].toInteger()});
        }
    }
    // The last of each day, at most forty
    m_backup.clear();
    QDate day;
    for (auto it = found.cend(); it != found.cbegin() && m_backup.size() < 40;) {
        --it;
        const QDate d = QDateTime::fromMSecsSinceEpoch(it.key()).date();
        if (d == day) continue;
        day = d;
        m_backup.prepend(it.value());
    }
    const QString at = m_sources.value(m_index).source.key;
    rebuild(m_kept.isEmpty() ? QString() : at);
}

// ---- What's different ------------------------------------------------------

void OlderVersions::setIndex(int index)
{
    index = std::clamp(index, 0, std::max(0, int(m_sources.size()) - 1));
    if (index == m_index && m_state != QLatin1String("done")) return;
    m_index = index;
    say(QString(), QString());
    emit indexChanged();
    compareNow();
}

void OlderVersions::pick(const QString &key)
{
    for (int i = 0; i < m_sources.size(); ++i)
        if (m_sources.at(i).source.key == key) return setIndex(i);
}

void OlderVersions::compareNow()
{
    if (m_sources.isEmpty()) return;
    // One at a time, and after it only the one that's picked by then
    if (m_busy) {
        m_again = true;
        return;
    }
    m_busy = true;
    emit viewChanged();
    const quint64 turn = m_turn;
    const Source then = m_sources.at(m_index).source, now = m_sources.last().source;
    auto *w = new QFutureWatcher<Change>(this);
    connect(w, &QFutureWatcher<Change>::finished, this, [this, w, turn, then] {
        w->deleteLater();
        if (turn != m_turn) return;
        m_busy = false;
        const bool still = m_sources.value(m_index).source.name() == then.name();
        if (std::exchange(m_again, false) && !still) compareNow();
        else show(w->result());
    });
    w->setFuture(QtConcurrent::run(oldfile::pool(), [then, now] { return then.key == QLatin1String("now") ? oldfile::alone(now) : oldfile::compare(then, now); }));
}

void OlderVersions::show(const Change &c)
{
    QVariantList sheets;
    m_sheets = c.sheets;
    m_sheet = 0;
    for (qsizetype i = 0; i < c.sheets.size(); ++i) {
        const versions::SheetChange &s = c.sheets.at(i);
        QVariantList widths;
        for (int w : s.widths) widths += w;
        sheets += QVariantMap{{"name", s.name}, {"changed", s.changed}, {"widths", widths}, {"firstThen", s.firstThen}, {"firstNow", s.firstNow}};
        if (s.changed && !c.sheets.at(m_sheet).changed) m_sheet = int(i);
    }
    m_view = {{"kind", c.kind}, {"same", c.same}, {"summary", c.summary}, {"code", c.code}, {"thenPath", c.thenPath}, {"nowPath", c.nowPath}, {"thenPages", c.thenPages},
              {"nowPages", c.nowPages}, {"firstThen", c.text.firstThen}, {"firstNow", c.text.firstNow}, {"sheets", sheets}, {"stamp", m_sources.last().source.stamp}};
    if (c.kind == QLatin1String("sheet") && !m_sheets.isEmpty()) {
        m_then.setRows(m_sheets.at(m_sheet).then);
        m_now.setRows(m_sheets.at(m_sheet).now);
    } else {
        m_then.setBlocks(c.text.then);
        m_now.setBlocks(c.text.now);
    }
    emit viewChanged();
}

void OlderVersions::setSheet(int sheet)
{
    if (sheet == m_sheet || sheet < 0 || sheet >= m_sheets.size()) return;
    m_sheet = sheet;
    m_then.setRows(m_sheets.at(sheet).then);
    m_now.setRows(m_sheets.at(sheet).now);
    emit viewChanged();
}

void OlderVersions::brief()
{
    if (m_sources.isEmpty() || m_sources.last().source.key != QLatin1String("now")) return;
    const quint64 turn = m_turn;
    const Source now = m_sources.last().source;
    QVariantMap stay;
    for (qsizetype i = m_sources.size() - 2; i >= std::max<qsizetype>(0, m_sources.size() - 4); --i) {
        const Source then = m_sources.at(i).source;
        if (m_briefs.contains(then.key)) stay.insert(then.key, m_briefs.value(then.key));   // (until the new words come)
        auto *w = new QFutureWatcher<QString>(this);
        connect(w, &QFutureWatcher<QString>::finished, this, [this, w, turn, then] {
            w->deleteLater();
            if (turn != m_turn) return;
            m_briefs.insert(then.key, w->result());
            emit briefsChanged();
        });
        w->setFuture(QtConcurrent::run(oldfile::pool(), [then, now] { return oldfile::compare(then, now).brief; }));
    }
    m_briefs = stay;
    emit briefsChanged();
}

QString OlderVersions::pageSource(const QVariantMap &entry) const
{
    return QStringLiteral("image://oldpage/%1/%2/%3/%4").arg(entry.value(QStringLiteral("key")).toString(), QString::number(entry.value(QStringLiteral("stamp")).toLongLong()),
                                                            QString::number(entry.value(QStringLiteral("full")).toInt()), QString::fromLatin1(QUrl::toPercentEncoding(m_path)));
}

// ---- What can be done with it ----------------------------------------------

void OlderVersions::say(const QString &state, const QString &message)
{
    if (state == m_state && message == m_message) return;
    m_state = state;
    m_message = message;
    emit stateChanged();
}

void OlderVersions::putBack()
{
    if (m_index >= count() || m_state == QLatin1String("working")) return;
    say(QStringLiteral("working"), QString());
    const quint64 turn = m_turn;
    const Source from = m_sources.at(m_index).source;
    const bool there = QFileInfo::exists(m_path);
    const bool empty = there && QFileInfo(m_path).size() == 0;
    // What's there now stands on the shelf before anything changes
    const qint64 nowStamp = m_sources.last().source.stamp;
    VersionsClient::instance()->keep(m_path, this, [this, turn, from, there, empty, nowStamp](qint64 id) {
        if (turn != m_turn) return;
        if (!id && there && !empty) {
            say(QString(), tr("What you have now couldn’t be kept first, so nothing was changed. Save a copy beside it instead."));
            return;
        }
        auto *w = new QFutureWatcher<QString>(this);
        connect(w, &QFutureWatcher<QString>::finished, this, [this, w, turn, from, id, nowStamp] {
            w->deleteLater();
            if (turn != m_turn) return;
            if (const QString why = w->result(); !why.isEmpty()) return say(QString(), tr("It couldn’t be put back. %1").arg(why));
            m_undo = id;
            m_undoStamp = nowStamp;
            m_undoKey = from.key;
            m_putWhen = sentence(from.stamp);
            say(QStringLiteral("done"), QString());
            m_index = int(m_sources.size()) - 1;
            m_soon.start(60);
        });
        w->setFuture(QtConcurrent::run(oldfile::pool(), [from] {
            const QString bytes = oldfile::bytesOf(from);
            return bytes.isEmpty() ? OlderVersions::tr("It isn’t there any more.") : oldfile::putInPlace(bytes, from.path);
        }));
    });
}

void OlderVersions::undo()
{
    if (m_state != QLatin1String("done") || !m_undo) return;
    say(QStringLiteral("working"), QString());
    const quint64 turn = m_turn;
    const Source from{m_path, u'v' + QString::number(m_undo), m_undoStamp};
    auto *w = new QFutureWatcher<QString>(this);
    connect(w, &QFutureWatcher<QString>::finished, this, [this, w, turn] {
        w->deleteLater();
        if (turn != m_turn) return;
        if (const QString why = w->result(); !why.isEmpty()) return say(QStringLiteral("done"), tr("That couldn’t be undone. %1").arg(why));
        m_undo = 0;
        say(QString(), tr("Undone. You have what you had before."));
        for (int i = 0; i < m_sources.size(); ++i)
            if (m_sources.at(i).source.key == m_undoKey) m_index = i;
        emit indexChanged();
        m_soon.start(60);
    });
    // With its own time: the file is exactly what it was
    w->setFuture(QtConcurrent::run(oldfile::pool(), [from] {
        const QString bytes = oldfile::bytesOf(from);
        return bytes.isEmpty() ? OlderVersions::tr("It isn’t there any more.") : oldfile::putInPlace(bytes, from.path, from.stamp);
    }));
}

void OlderVersions::good()
{
    say(QString(), QString());
    compareNow();
}

void OlderVersions::saveCopy()
{
    if (m_index >= count() || m_state == QLatin1String("working")) return;
    const quint64 turn = m_turn;
    const Source from = m_sources.at(m_index).source;
    auto *w = new QFutureWatcher<QPair<QString, QString>>(this);
    connect(w, &QFutureWatcherBase::finished, this, [this, w, turn] {
        w->deleteLater();
        if (turn != m_turn) return;
        const auto [path, why] = w->result();
        say(QString(), path.isEmpty() ? tr("The copy couldn’t be saved. %1").arg(why) : tr("Saved as “%1”.").arg(QFileInfo(path).fileName()));
    });
    w->setFuture(QtConcurrent::run(oldfile::pool(), [from, name = dated(from.stamp)] {
        const QString bytes = oldfile::bytesOf(from);
        QString why = OlderVersions::tr("It isn’t there any more.");
        const QString path = bytes.isEmpty() ? QString() : oldfile::putBeside(bytes, from.path, name, from.stamp, &why);
        return qMakePair(path, why);
    }));
}

void OlderVersions::openCopy()
{
    if (m_index >= count()) return;
    const quint64 turn = m_turn;
    const Source from = m_sources.at(m_index).source;
    auto *w = new QFutureWatcher<QString>(this);
    connect(w, &QFutureWatcher<QString>::finished, this, [this, w, turn] {
        w->deleteLater();
        if (turn != m_turn) return;
        const QString path = w->result();
        const QString why = path.isEmpty() ? tr("It isn’t there any more.") : zirah::openDocument(path);
        say(m_state, why.isEmpty() ? tr("It opens as a copy you can read and print.") : why);
    });
    // Its name says which one it is; it can't be changed by mistake
    w->setFuture(QtConcurrent::run(oldfile::pool(), [from, name = oldfile::datedName(QFileInfo(m_path).fileName(), dated(from.stamp))]() -> QString {
        return oldfile::copyToLook(from, name);
    }));
}

void OlderVersions::forgetAll()
{
    const quint64 turn = m_turn;
    VersionsClient::instance()->forgetFile(m_path, this, [this, turn](const QString &why) {
        if (turn != m_turn) return;
        say(QString(), why.isEmpty() ? tr("Its older versions are gone.") : why);
        reload();
    });
}
