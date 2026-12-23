// SPDX-License-Identifier: GPL-3.0-or-later
#include "logbook.h"
#include "autostart.h"
#include "findings.h"

#include <QCoreApplication>
#include <QDate>
#include <QLocale>
#include <QProcess>

static LogBook *g_log = nullptr;

LogBook::LogBook(QObject *parent) : QObject(parent)
{
    // What was held 30 days goes by itself, and the log says so
    m_log.letGo();
    reload();
}

LogBook *LogBook::instance()
{
    if (!g_log) g_log = new LogBook(qApp);
    QJSEngine::setObjectOwnership(g_log, QJSEngine::CppOwnership);
    return g_log;
}

QString LogBook::held() const { return doctor::size(m_held); }

QString LogBook::record(const QJsonObject &entry)
{
    const QString id = m_log.add(entry);
    reload();
    return id;
}

static QString dayOf(const QDateTime &t)
{
    const QDate d = t.date(), today = QDate::currentDate();
    if (d == today) return LogBook::tr("Today");
    if (d == today.addDays(-1)) return LogBook::tr("Yesterday");
    return QLocale().toString(d, d.year() == today.year() ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy"));
}

void LogBook::reload()
{
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    QVariantList out;
    for (const QJsonValue &v : m_log.entries()) {
        const QJsonObject e = v.toObject();
        const QDateTime when = QDateTime::fromSecsSinceEpoch(qint64(e.value(QLatin1String("when")).toDouble()));
        const qint64 until = qint64(e.value(QLatin1String("until")).toDouble());
        const QString kind = e.value(QLatin1String("undo")).toObject().value(QLatin1String("kind")).toString();
        const bool undone = e.contains(QLatin1String("undone"));
        QVariantList items;
        bool anyBack = false;
        qint64 bytes = qint64(e.value(QLatin1String("bytes")).toDouble());
        const bool countItems = bytes == 0;
        for (const QJsonValue &i : e.value(QLatin1String("items")).toArray()) {
            const QJsonObject it = i.toObject();
            const QString state = it.value(QLatin1String("state")).toString();
            const qint64 b = qint64(it.value(QLatin1String("bytes")).toDouble());
            if (countItems) bytes += b;
            QString words;
            if (state == QLatin1String("gone")) words = tr("Gone · fetched again if needed");
            else if (state == QLatin1String("held")) words = tr("Kept until %1").arg(QLocale().toString(QDateTime::fromSecsSinceEpoch(until).date(), QStringLiteral("d MMM")));
            else if (state == QLatin1String("trash")) words = tr("In the Trash");
            else if (state == QLatin1String("back")) words = tr("Put back");
            else if (state == QLatin1String("let-go")) words = tr("Let go");
            else if (state == QLatin1String("deleted")) words = tr("Deleted for good");
            const bool undoable = state == QLatin1String("held") || state == QLatin1String("trash");
            anyBack = anyBack || undoable;
            items << QVariantMap{{"name", it.value(QLatin1String("name")).toString()}, {"size", doctor::size(b)}, {"bytes", b},
                                 {"state", state}, {"words", words}, {"undoable", undoable && !undone && until > now}};
        }
        const bool canUndo = !undone && until > now
                             && ((kind == QLatin1String("items") && anyBack) || kind == QLatin1String("startup") || kind == QLatin1String("nofail"));
        out << QVariantMap{{"id", e.value(QLatin1String("id")).toString()}, {"when", when.toSecsSinceEpoch()},
                           {"day", dayOf(when)}, {"time", QLocale().toString(when.time(), QLocale().timeFormat(QLocale::ShortFormat).remove(QStringLiteral(":ss")))},
                           {"title", e.value(QLatin1String("title")).toString()},
                           // Once undone, the words written then ("they're in the Trash") no longer hold
                           {"text", undone ? tr("Undone: it’s as it was before.") : e.value(QLatin1String("text")).toString()},
                           {"size", bytes > 0 ? doctor::size(bytes) : QString()}, {"items", items},
                           {"canUndo", canUndo}, {"undone", undone}, {"kind", kind},
                           {"trash", kind == QLatin1String("items") && !items.isEmpty() && items.first().toMap().value("state") == QLatin1String("trash")}};
    }
    m_entries = out;
    m_held = m_log.heldBytes();
    emit changed();
}

void LogBook::undo(const QString &id)
{
    const QJsonObject e = m_log.entry(id);
    const QJsonObject u = e.value(QLatin1String("undo")).toObject();
    const QString kind = u.value(QLatin1String("kind")).toString();
    if (kind == QLatin1String("items")) {
        QString why;
        const int back = m_log.undoItems(id, &why);
        reload();
        emit said(!why.isEmpty() ? why : back == 1 ? tr("Put it back where it was.") : tr("Put back %n things where they were.", nullptr, back));
    } else if (kind == QLatin1String("startup")) {
        // An app that no longer started at sign-in starts again (common/autostart.h)
        const QString file = u.value(QLatin1String("file")).toString();
        if (zirah::autostart::setOn(file, true) == zirah::autostart::Done::Ok) {
            m_log.markUndone(id);
            reload();
            emit said(tr("It starts when you sign in again."));
        } else {
            emit said(tr("That couldn't be changed back."));
        }
    } else if (kind == QLatin1String("nofail")) {
        undoNofail(id, u.value(QLatin1String("mount")).toString());
    }
}

// A start that no longer waited for a drive waits for it again: the system's
// own list of drives, so the administrator's password (zirah-doctor-helper)
void LogBook::undoNofail(const QString &id, const QString &mount)
{
    if (m_busy || mount.isEmpty()) return;
    m_busy = true;
    emit changed();
    auto *p = new QProcess(this);
    p->setProgram(QStringLiteral("pkexec"));
    p->setArguments({QStringLiteral("/usr/libexec/zirah/zirah-doctor-helper"), QStringLiteral("wait-again"), mount});
    connect(p, &QProcess::finished, this, [this, p, id](int code, QProcess::ExitStatus st) {
        p->deleteLater();
        m_busy = false;
        if (st == QProcess::NormalExit && code == 0) {
            m_log.markUndone(id);
            reload();
            emit said(tr("Zirah waits for it at start again."));
        } else {
            emit changed();
            if (code != 126 && code != 127) emit said(tr("That couldn't be changed back."));   // 126: no password given
        }
    });
    p->start();
}

void LogBook::letGoNow()
{
    const qint64 bytes = m_log.letGo(QDateTime::currentDateTime(), true);
    reload();
    if (bytes > 0) emit said(tr("Let go of %1 for good.").arg(doctor::size(bytes)));
}
