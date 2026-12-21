#include "printjobs.h"

#include "opener.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrentRun>

#include <cups/cups.h>

#include <algorithm>
#include <cstring>

namespace
{
constexpr qint64 kShowDoneMs = 4000;      // a finished job's card stays this long
constexpr qint64 kShowFailedMs = 12000;
constexpr qint64 kForgetUnknownMs = 30000;

QString text(ipp_attribute_t *a)
{
    const char *s = a ? ippGetString(a, 0, nullptr) : nullptr;
    return s ? QString::fromUtf8(s) : QString();
}

// One job as CUPS sees it (off the UI thread)
void ask(http_t *http, PrintJobs::Job &j, QHash<QString, QString> &labels)
{
    ipp_t *request = ippNewRequest(IPP_OP_GET_JOB_ATTRIBUTES);
    const QByteArray uri = "ipp://localhost/jobs/" + QByteArray::number(j.id);
    ippAddString(request, IPP_TAG_OPERATION, IPP_TAG_URI, "job-uri", nullptr, uri.constData());
    ippAddString(request, IPP_TAG_OPERATION, IPP_TAG_NAME, "requesting-user-name", nullptr, cupsUser());
    static const char *const names[] = {"job-name", "job-state", "job-printer-uri", "job-originating-user-name", "job-impressions",
                                        "job-impressions-completed", "job-media-sheets-completed", "job-state-reasons",
                                        "job-printer-state-message"};
    ippAddStrings(request, IPP_TAG_OPERATION, IPP_TAG_KEYWORD, "requested-attributes", int(std::size(names)), nullptr, names);
    ipp_t *response = cupsDoRequest(http, request, "/");
    if (!response || ippGetStatusCode(response) > IPP_STATUS_OK_CONFLICTING) {
        if (response) ippDelete(response);
        return;
    }
    j.known = true;
    int impressions = 0, impressionsDone = -1, sheetsDone = 0;
    for (ipp_attribute_t *a = ippFirstAttribute(response); a; a = ippNextAttribute(response)) {
        const char *name = ippGetName(a);
        if (!name || ippGetGroupTag(a) != IPP_TAG_JOB) continue;
        if (!std::strcmp(name, "job-name")) j.title = text(a);
        else if (!std::strcmp(name, "job-state")) j.state = ippGetInteger(a, 0);
        else if (!std::strcmp(name, "job-printer-uri")) j.printer = text(a).section(u'/', -1);
        else if (!std::strcmp(name, "job-originating-user-name")) j.mine = text(a) == QString::fromUtf8(cupsUser());
        else if (!std::strcmp(name, "job-impressions")) impressions = ippGetInteger(a, 0);
        else if (!std::strcmp(name, "job-impressions-completed")) impressionsDone = ippGetInteger(a, 0);
        else if (!std::strcmp(name, "job-media-sheets-completed")) sheetsDone = ippGetInteger(a, 0);
        else if (!std::strcmp(name, "job-printer-state-message")) j.reason = text(a).left(160);
        else if (!std::strcmp(name, "job-state-reasons") && j.reason.isEmpty()) {
            const QString r = text(a);
            if (r != QLatin1String("none") && r != QLatin1String("job-printing") && r != QLatin1String("job-completed-successfully")
                && r != QLatin1String("processing-to-stop-point") && !r.isEmpty())
                j.reason = r;
        }
    }
    ippDelete(response);
    j.total = j.expected > 0 ? j.expected : impressions;
    j.done = impressionsDone >= 0 ? impressionsDone : sheetsDone;
    if (j.total > 0) j.done = qMin(j.done, j.total);
    // The printer's own name for itself ("Office Laser"), asked once
    if (!j.printer.isEmpty() && !labels.contains(j.printer)) {
        ipp_t *preq = ippNewRequest(IPP_OP_GET_PRINTER_ATTRIBUTES);
        const QByteArray puri = "ipp://localhost/printers/" + j.printer.toUtf8();
        ippAddString(preq, IPP_TAG_OPERATION, IPP_TAG_URI, "printer-uri", nullptr, puri.constData());
        static const char *const pnames[] = {"printer-info"};
        ippAddStrings(preq, IPP_TAG_OPERATION, IPP_TAG_KEYWORD, "requested-attributes", 1, nullptr, pnames);
        ipp_t *presp = cupsDoRequest(http, preq, "/");
        QString label = presp ? text(ippFindAttribute(presp, "printer-info", IPP_TAG_ZERO)) : QString();
        if (presp) ippDelete(presp);
        labels.insert(j.printer, label.isEmpty() ? QString(j.printer).replace(u'_', u' ') : label.left(80));
    }
    j.printerLabel = labels.value(j.printer);
}
}

PrintJobs::PrintJobs(QObject *parent) : QObject(parent)
{
    QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtime.isEmpty()) runtime = QDir::tempPath();
    m_dir = runtime + QStringLiteral("/zirah-print-jobs");
    QDir().mkpath(m_dir);
    QFile::setPermissions(m_dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    m_watcher = new QFileSystemWatcher({m_dir}, this);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { scan(); });
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &PrintJobs::poll);
    scan();
}

void PrintJobs::scan()
{
    static const QRegularExpression note(QStringLiteral("^(\\d{1,9})\\.json$"));
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    bool added = false;
    for (const QString &name : QDir(m_dir).entryList({QStringLiteral("*.json")}, QDir::Files)) {
        const QRegularExpressionMatch m = note.match(name);
        if (!m.hasMatch()) continue;
        const int id = m.captured(1).toInt();
        if (id <= 0 || m_jobs.contains(id)) continue;
        QFile f(m_dir + u'/' + name);
        if (f.size() > 4096 || !f.open(QIODevice::ReadOnly)) continue;
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        f.close();
        if (o.isEmpty() && QDateTime::currentMSecsSinceEpoch() - QFileInfo(f).lastModified().toMSecsSinceEpoch() < 2000) {
            // Still being written: look again in a moment
            QTimer::singleShot(300, this, &PrintJobs::scan);
            continue;
        }
        const qint64 at = o.value(QStringLiteral("at")).toInteger() * 1000;
        if (at > 0 && now - at > 24 * 3600 * 1000) {   // left over from another day
            QFile::remove(f.fileName());
            continue;
        }
        Job j;
        j.id = id;
        j.app = o.value(QStringLiteral("app")).toString().simplified().left(60);
        j.expected = qBound(0, o.value(QStringLiteral("pages")).toInt(), 100000);
        j.noted = now;
        j.notePath = f.fileName();
        m_jobs.insert(id, j);
        added = true;
    }
    if (added) {
        if (!m_tick.isActive()) m_tick.start();
        poll();
    }
}

void PrintJobs::poll()
{
    if (m_polling) return;
    if (m_jobs.isEmpty()) {
        m_tick.stop();
        return;
    }
    m_polling = true;
    QHash<int, Job> jobs = m_jobs;
    QPointer<PrintJobs> self(this);
    QtConcurrent::run([jobs]() mutable {
        QHash<QString, QString> labels;
        for (auto it = jobs.begin(); it != jobs.end(); ++it) {
            if (it->state >= IPP_JSTATE_CANCELED && it->known) continue;   // ended: nothing more to ask
            const bool knew = it->known;
            it->known = false;
            ask(CUPS_HTTP_DEFAULT, *it, labels);
            if (!it->known && knew) {   // CUPS no longer keeps it: it's done
                it->known = true;
                it->state = IPP_JSTATE_COMPLETED;
            }
        }
        return jobs;
    }).then(this, [self](const QHash<int, Job> &fresh) {
        if (!self) return;
        self->m_polling = false;
        self->apply(fresh);
    });
}

void PrintJobs::apply(const QHash<int, Job> &fresh)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (auto it = fresh.begin(); it != fresh.end(); ++it) {
        if (!m_jobs.contains(it.key())) continue;   // dismissed meanwhile
        Job &j = m_jobs[it.key()];
        const bool stopping = j.stopping;
        const qint64 finished = j.finishedAt;
        j = it.value();
        j.stopping = stopping && j.state < IPP_JSTATE_CANCELED;
        j.finishedAt = finished;
        if (j.known && j.state >= IPP_JSTATE_CANCELED && j.finishedAt == 0) j.finishedAt = now;
    }
    // Ended a while ago, someone else's, or never heard of: the card goes, and the note
    for (auto it = m_jobs.begin(); it != m_jobs.end();) {
        const Job &j = it.value();
        const bool failed = j.state == IPP_JSTATE_ABORTED;
        const bool gone = (j.known && !j.mine) || (!j.known && now - j.noted > kForgetUnknownMs)
                          || (j.finishedAt > 0 && now - j.finishedAt > (failed ? kShowFailedMs : kShowDoneMs));
        if (gone) {
            QFile::remove(j.notePath);
            it = m_jobs.erase(it);
        } else {
            ++it;
        }
    }
    if (m_jobs.isEmpty()) m_tick.stop();
    rebuild();
}

void PrintJobs::rebuild()
{
    QList<Job> list = m_jobs.values();
    std::sort(list.begin(), list.end(), [](const Job &a, const Job &b) { return a.id > b.id; });
    QVariantList cards;
    for (const Job &j : std::as_const(list)) {
        if (!j.known || !j.mine) continue;
        const QString title = j.title.isEmpty() ? tr("your pages") : QStringLiteral("“%1”").arg(j.title.left(80));
        QString state, heading, line, sub;
        int percent = -1;
        const int left = j.total > 0 ? qMax(0, j.total - j.done) : -1;
        switch (j.state) {
        case IPP_JSTATE_PENDING:
            state = QStringLiteral("waiting");
            heading = tr("Waiting to print %1").arg(title);
            line = tr("Next on %1").arg(j.printerLabel);
            break;
        case IPP_JSTATE_HELD:
            state = QStringLiteral("held");
            heading = tr("Held: %1").arg(title);
            line = tr("On %1, until it’s released").arg(j.printerLabel);
            break;
        case IPP_JSTATE_PROCESSING:
            state = QStringLiteral("printing");
            heading = j.stopping ? tr("Stopping %1").arg(title) : tr("Printing %1").arg(title);
            line = j.total > 0 ? tr("Page %1 of %2 on %3").arg(qMin(j.done + 1, j.total)).arg(j.total).arg(j.printerLabel) : tr("On %1").arg(j.printerLabel);
            if (j.total > 0) percent = qBound(0, 100 * j.done / j.total, 100);
            break;
        case IPP_JSTATE_STOPPED:
            state = QStringLiteral("stopped");
            heading = tr("Waiting: %1").arg(title);
            line = j.reason.isEmpty() ? tr("%1 has stopped").arg(j.printerLabel) : tr("%1: %2").arg(j.printerLabel, j.reason);
            break;
        case IPP_JSTATE_CANCELED:
            state = QStringLiteral("cancelled");
            heading = tr("Stopped %1").arg(title);
            line = tr("Nothing more goes to %1").arg(j.printerLabel);
            break;
        case IPP_JSTATE_ABORTED:
            state = QStringLiteral("failed");
            heading = tr("Didn’t print %1").arg(title);
            line = j.reason.isEmpty() ? tr("%1 couldn’t print it").arg(j.printerLabel) : j.reason;
            break;
        default:
            state = QStringLiteral("done");
            heading = tr("Printed %1").arg(title);
            line = tr("On %1").arg(j.printerLabel);
            percent = 100;
            break;
        }
        QStringList bits;
        if (!j.app.isEmpty()) bits << tr("From %1").arg(j.app);
        if (j.state == IPP_JSTATE_PROCESSING && left > 0) bits << (left == 1 ? tr("1 page to go") : tr("%1 pages to go").arg(left));
        sub = bits.join(QStringLiteral(" · "));
        cards << QVariantMap{{"job", j.id},         {"title", j.title},   {"printer", j.printer}, {"printerLabel", j.printerLabel},
                             {"app", j.app},        {"state", state},     {"done", j.done},       {"total", j.total},
                             {"percent", percent},  {"heading", heading}, {"line", line},         {"sub", sub},
                             {"stopping", j.stopping}};
    }
    if (cards != m_cards) {
        m_cards = cards;
        emit cardsChanged();
    }
}

void PrintJobs::stop(int job)
{
    if (!m_jobs.contains(job)) return;
    Job &j = m_jobs[job];
    j.stopping = true;
    const QByteArray printer = j.printer.toUtf8();
    rebuild();
    QThreadPool::globalInstance()->start([printer, job] { cupsCancelJob2(CUPS_HTTP_DEFAULT, printer.constData(), job, 0); });
    if (!m_tick.isActive()) m_tick.start();
}

void PrintJobs::dismiss(int job)
{
    if (!m_jobs.contains(job)) return;
    QFile::remove(m_jobs.value(job).notePath);
    m_jobs.remove(job);
    rebuild();
}

void PrintJobs::showQueue()
{
    zirah::launchApp(QStringLiteral("org.zirah.ControlPanel"), {QStringLiteral("--page"), QStringLiteral("printers")});
}
