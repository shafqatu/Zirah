// SPDX-License-Identifier: GPL-3.0-or-later
#include "problemsclient.h"
#include "../core/sender.h"
#include "../core/store.h"

#include <QDir>
#include <QFileInfo>
#include <QJSEngine>
#include <QLocale>
#include <QPointer>
#include <QProcess>
#include <QThread>
#include <QTimer>
#include <QUrl>

ProblemsClient::ProblemsClient(QObject *parent) : QObject(parent)
{
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { QTimer::singleShot(300, this, &ProblemsClient::refresh); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { QTimer::singleShot(300, this, &ProblemsClient::refresh); });
    refresh();
}

ProblemsClient *ProblemsClient::create(QQmlEngine *, QJSEngine *)
{
    auto *c = new ProblemsClient;
    QJSEngine::setObjectOwnership(c, QJSEngine::JavaScriptOwnership);
    return c;
}

bool ProblemsClient::available() const { return problems::available(); }
QString ProblemsClient::host() const { return QUrl(problems::receiver()).host(); }

QVariantMap ProblemsClient::blanks() const
{
    const QJsonObject o = problems::readJson(QStringLiteral("/usr/share/zirah/problems/privacy.json"));
    QVariantMap m;
    for (const char *k : {"keeper", "contact"}) m[QLatin1String(k)] = o.value(QLatin1String(k)).toString().left(300);
    return m;
}

QString ProblemsClient::mode() const { return problems::choice().mode; }
void ProblemsClient::setMode(const QString &mode)
{
    if (mode == this->mode()) return;
    problems::setChoice(mode);
    refresh();
}

QString ProblemsClient::since() const
{
    const problems::Choice c = problems::choice();
    return c.mode == QLatin1String("itself") && c.since.isValid() ? QLocale().toString(c.since.toLocalTime(), QStringLiteral("d MMM yyyy, ") + QLocale().timeFormat(QLocale::ShortFormat)) : QString();
}
int ProblemsClient::words() const { return problems::choice().words; }
int ProblemsClient::wordsNow() const { return problems::kWords; }
int ProblemsClient::sentEver() const { return problems::sentEver(); }

void ProblemsClient::refresh()
{
    QVariantList list;
    const QDate today = QDate::currentDate();
    for (const QJsonObject &r : problems::all()) {
        const QString state = r.value(QLatin1String("state")).toString();
        const QString status = r.value(QLatin1String("status")).toString();
        const QString name = r.value(QLatin1String("appName")).toString();
        const QString kind = r.value(QLatin1String("kind")).toString(), summary = r.value(QLatin1String("summary")).toString();
        // (a check of a computer, from Zirah Doctor: its summary is the computer's maker and model)
        const QString title = kind == QLatin1String("crash") ? tr("%1 stopped").arg(name)
                            : kind == QLatin1String("check") ? (summary.isEmpty() ? tr("Your check of this computer") : tr("Your check of %1", "a computer's maker and model").arg(summary))
                                                             : name + QStringLiteral(": ") + summary;
        const QDateTime made = QDateTime::fromString(r.value(QLatin1String("made")).toString(), Qt::ISODate).toLocalTime();
        const QDateTime sent = QDateTime::fromString(r.value(QLatin1String("sentAt")).toString(), Qt::ISODate).toLocalTime();
        const QString time = QLocale().toString(made.time(), QLocale::ShortFormat);
        const QString day = made.date() == today ? tr("today, %1").arg(time) : QLocale().toString(made.date(), QStringLiteral("d MMM"));
        QString line, pill, tone;
        if (state == QLatin1String("sent")) {
            const QString when = QLocale().toString((sent.isValid() ? sent : made).date(), QStringLiteral("d MMM"));
            line = (r.value(QLatin1String("sentBy")).toString() == QLatin1String("itself") ? tr("%1 · %2 · sent by itself") : tr("%1 · %2 · you sent it"))
                       .arg(r.value(QLatin1String("number")).toString(), when);
            const QString fixedIn = r.value(QLatin1String("fixedIn")).toString();
            if (status == QLatin1String("fixed")) { pill = fixedIn.isEmpty() ? tr("Fixed") : tr("Fixed in %1").arg(fixedIn); tone = QStringLiteral("ok"); }
            else if (status == QLatin1String("read")) { pill = tr("Read"); tone = QStringLiteral("info"); }
            else if (status == QLatin1String("gone")) { pill = tr("Deleted after 90 days"); tone = QStringLiteral("none"); }
            else { pill = tr("Sent"); tone = QStringLiteral("none"); }
        } else if (state == QLatin1String("refused")) {
            line = tr("Not taken · %1").arg(day);
            pill = tr("Not taken");
            tone = QStringLiteral("bad");
        } else {
            line = tr("Not sent yet · %1").arg(day);
            pill = tr("Waiting to send");
            tone = QStringLiteral("wait");
        }
        list << QVariantMap{{"id", r.value(QLatin1String("id")).toString()}, {"appId", r.value(QLatin1String("appId")).toString()}, {"title", title},
                            {"line", line}, {"state", state}, {"status", status}, {"pill", pill}, {"tone", tone},
                            {"sentBy", r.value(QLatin1String("sentBy")).toString()}, {"number", r.value(QLatin1String("number")).toString()}};
    }
    m_reports = list;
    watch();
    emit changed();
}

void ProblemsClient::watch()
{
    // Only the person's (0700), and an older folder put right; none at all while reports are off
    if (problems::available()) problems::makeFolders();
    const QString reports = problems::folder() + QStringLiteral("/reports");
    for (const QString &path : {reports, problems::folder()})
        if (QFileInfo(path).isDir() && !m_watcher.directories().contains(path)) m_watcher.addPath(path);
    // The choice file is written anew (a rename), so its folder is watched, and it again
    const QString choice = problems::choiceFile();
    const QString config = QFileInfo(choice).absolutePath();
    if (QDir(config).exists() && !m_watcher.directories().contains(config)) m_watcher.addPath(config);
    if (QFileInfo::exists(choice) && !m_watcher.files().contains(choice)) m_watcher.addPath(choice);
}

void ProblemsClient::see(const QString &id)
{
    QProcess::startDetached(QStringLiteral("zirah-problems"), {QStringLiteral("--see"), id});
}

void ProblemsClient::openPage(const QString &page)
{
    if (page == QLatin1String("privacy") || page == QLatin1String("how") || page == QLatin1String("waiting"))
        QProcess::startDetached(QStringLiteral("zirah-problems"), {QStringLiteral("--") + page});
}

void ProblemsClient::askDelete(const QString &id)
{
    if (m_busy) return;
    m_busy = true;
    m_error.clear();
    emit changed();
    QPointer<ProblemsClient> self(this);
    QThread *t = QThread::create([self, id] {
        const problems::Answer a = problems::askDelete(id);
        if (!self) return;
        QMetaObject::invokeMethod(self.data(), [self, a] {
            if (!self) return;
            self->m_busy = false;
            if (!a.ok)
                self->m_error = a.error == QLatin1String("offline") || a.error == QLatin1String("busy")
                                    ? tr("Zirah’s report server can’t be reached just now. Try again later.")
                                    : tr("Zirah’s report server didn’t delete it. Write to the address on the privacy page, with the report’s number.");
            self->refresh();
        }, Qt::QueuedConnection);
    });
    connect(t, &QThread::finished, t, &QObject::deleteLater);
    t->start();
}
