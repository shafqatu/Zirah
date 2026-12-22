#include "app.h"
#include "conditions.h"
#include "engine.h"
#include "httputil.h"
#include "listmodel.h"
#include "opener.h"
#include "settings.h"

#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJSEngine>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

namespace
{
QString groupsOfFour(const QString &hex)
{
    if (hex.size() < 24) return hex;
    auto spaced = [](const QString &s) {
        QStringList parts;
        for (int i = 0; i < s.size(); i += 4) parts << s.mid(i, 4);
        return parts.join(u' ');
    };
    return spaced(hex.left(16)) + QStringLiteral(" … ") + spaced(hex.right(8));
}

QString algoName(const QString &a) { return a == QLatin1String("sha512") ? QStringLiteral("SHA-512") : QStringLiteral("SHA-256"); }
}

static App *s_app = nullptr;

App *App::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(s_app, QJSEngine::CppOwnership);
    return s_app;
}

App::App(Engine *engine, DownloadSettings *settings, Conditions *conditions, QObject *parent)
    : QObject(parent), m_engine(engine), m_settings(settings), m_conditions(conditions),
      m_source(new DownloadList(engine, settings, this)), m_list(new DownloadFilter(m_source, this))
{
    s_app = this;
    auto update = [this] {
        emit updated();
        refreshSelected();
    };
    connect(engine, &Engine::changed, this, update);
    connect(engine, &Engine::ticked, this, update);
    connect(settings, &DownloadSettings::changed, this, update);
    connect(conditions, &Conditions::changed, this, update);
    connect(m_list, &QAbstractItemModel::modelReset, this, &App::refreshSelected);
    connect(m_list, &QAbstractItemModel::rowsInserted, this, &App::refreshSelected);
    connect(engine, &Engine::inspected, this, [this](const QVariantMap &r) {
        for (int i = 0; i < m_checked.size(); ++i) {
            QVariantMap row = m_checked.at(i).toMap();
            if (row.value("url") != r.value("url")) continue;
            const bool first = row.value("state") == QLatin1String("checking");
            for (auto it = r.constBegin(); it != r.constEnd(); ++it) row.insert(it.key(), it.value());
            if (r.contains("ok")) row.insert("state", r.value("ok").toBool() ? "ok" : "bad");
            m_checked[i] = row;
            if (first && m_pending > 0) --m_pending;
            emit checkedChanged();
            return;
        }
    });
}

QObject *App::list() const { return m_list; }
QObject *App::settings() const { return m_settings; }
QObject *App::conditions() const { return m_conditions; }
QVariantMap App::counts() const { return m_source->counts(); }

bool App::anythingToPause() const
{
    for (const Download *d : m_engine->downloads())
        if (d->hasWork() && !d->watched) return true;
    return false;
}

bool App::anythingPaused() const
{
    for (const Download *d : m_engine->downloads())
        if (d->state == Download::Paused) return true;
    return false;
}

// What's left to fetch, in words: "60 MB left", "60 MB to download" when
// nothing has arrived yet, or "" when no size is known (never "0 bytes left")
QString App::leftText() const
{
    qint64 left = 0, done = 0;
    for (const Download *d : m_engine->downloads()) {
        if (d->watched || !(d->hasWork() || d->state == Download::Paused) || d->size <= 0) continue;
        left += qMax<qint64>(0, d->size - d->doneBytes());
        done += d->doneBytes();
    }
    if (left <= 0) return {};
    return done > 0 ? tr("%1 left").arg(dl::size(left)) : tr("%1 to download").arg(dl::size(left));
}

QString App::summary() const
{
    const QVariantMap c = counts();
    const int downloading = c.value("downloading").toInt();
    const QString leftText = this->leftText();
    auto with = [&](const QString &first) { return leftText.isEmpty() ? first : first + QStringLiteral(" · ") + leftText; };
    if (downloading > 0) return with(tr("%1 downloading").arg(downloading) + QStringLiteral(" · ") + dl::speed(m_engine->totalSpeed()));
    QString why;
    for (const Download *d : m_engine->downloads()) {
        const QString w = m_engine->waitReason(d);
        if (w == QLatin1String("metered") || w == QLatin1String("battery") || w == QLatin1String("schedule")) { why = w; break; }
    }
    if (why == QLatin1String("metered")) return with(tr("Paused on a metered network"));
    if (why == QLatin1String("battery")) return with(tr("Paused: the battery is low"));
    if (why == QLatin1String("schedule")) return with(tr("Waiting for %1").arg(m_settings->scheduleFrom()));
    if (c.value("waiting").toInt() > 0) return with(tr("%1 waiting").arg(c.value("waiting").toInt()));
    if (c.value("all").toInt() > 0) return tr("Nothing downloading");
    return tr("Nothing yet. Add links, or download a big file in Firefox.");
}

QString App::summaryTone() const
{
    if (counts().value("downloading").toInt() > 0) return QStringLiteral("muted");
    for (const Download *d : m_engine->downloads()) {
        const QString w = m_engine->waitReason(d);
        if (w == QLatin1String("metered") || w == QLatin1String("battery")) return QStringLiteral("warn");
    }
    return QStringLiteral("muted");
}

QVariantMap App::banner() const
{
    QString why;
    for (const Download *d : m_engine->downloads()) {
        const QString w = m_engine->waitReason(d);
        if (w == QLatin1String("metered") || w == QLatin1String("battery") || w == QLatin1String("schedule")) { why = w; break; }
    }
    const QString left = leftText();
    const QString lead = left.isEmpty() ? QString() : left + QStringLiteral(". ");
    if (why == QLatin1String("metered")) {
        const QString net = m_conditions->networkName().isEmpty() ? tr("This network") : QStringLiteral("“%1”").arg(m_conditions->networkName());
        return {{"kind", "metered"}, {"title", tr("Paused: %1 is a metered network").arg(net)},
                {"text", lead + tr("Downloads waits for a network that isn’t metered, or for you. Nothing already downloaded is lost.")},
                {"action", tr("Download anyway")}};
    }
    if (why == QLatin1String("battery"))
        return {{"kind", "battery"}, {"title", tr("Paused: the battery is at %1%").arg(m_conditions->batteryPercent())},
                {"text", lead + tr("Downloads carries on when the computer is plugged in.")}, {"action", QString()}};
    if (why == QLatin1String("schedule"))
        return {{"kind", "schedule"}, {"title", tr("Waiting for %1").arg(m_settings->scheduleFrom())},
                {"text", tr("Downloads runs between %1 and %2. To fetch one now, use its row’s start button.").arg(m_settings->scheduleFrom(), m_settings->scheduleTo())},
                {"action", QString()}};
    return {};
}

QVariantList App::status() const
{
    QVariantList out;
    const bool carry = m_settings->carryOn();
    out << QVariantMap{{"icon", "M20 11a8 8 0 1 0-2.3 5.7 M20 5v6h-6"},
                       {"label", carry ? tr("Carries on after a restart") : tr("Doesn’t carry on after a restart")},
                       {"sub", carry ? tr("Starts by itself after you log in, while there’s work") : tr("Turned off in settings")},
                       {"tone", carry ? "ok" : "muted"}};
    const bool metered = m_conditions->metered();
    out << QVariantMap{{"icon", "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01"},
                       {"label", metered ? (m_conditions->networkName().isEmpty() ? tr("This network") : m_conditions->networkName()) : tr("This network")},
                       {"sub", metered ? (m_settings->pauseOnMetered() ? tr("Metered: downloads wait") : tr("Metered")) : tr("Not metered")},
                       {"tone", metered ? "warn" : "normal"}};
    QString label, sub;
    QString tone = QStringLiteral("normal");
    if (m_conditions->hasBattery() && m_conditions->onBattery()) {
        label = tr("On battery, %1%").arg(m_conditions->batteryPercent());
        sub = m_settings->batteryPause() ? tr("Pauses below %1%").arg(m_settings->batteryPercent()) : tr("Keeps going on battery");
        if (m_conditions->batteryLow()) tone = QStringLiteral("warn");
    } else {
        label = tr("Plugged in");
        sub = m_conditions->hasBattery() ? tr("Battery %1%").arg(m_conditions->batteryPercent())
                                         : (m_settings->batteryPause() ? tr("On battery it pauses below %1%").arg(m_settings->batteryPercent()) : QString());
    }
    out << QVariantMap{{"icon", "M9 3v5 M15 3v5 M7 8h10v4a5 5 0 0 1-10 0z M12 17v4"}, {"label", label}, {"sub", sub}, {"tone", tone}};
    return out;
}

QString App::speedLabel() const
{
    return m_settings->speedLimit() ? tr("Limit %1 MB/s").arg(QString::number(m_settings->speedLimitMB(), 'g', 3)) : tr("No speed limit");
}

QString App::scheduleLabel() const
{
    return m_settings->schedule() ? QStringLiteral("%1–%2").arg(m_settings->scheduleFrom(), m_settings->scheduleTo()) : tr("Any time");
}

void App::setSelectedId(const QString &id)
{
    if (id == m_selectedId) return;
    m_selectedId = id;
    refreshSelected();
}

void App::select(const QString &id) { setSelectedId(id); }

void App::setWindowShown(bool on)
{
    if (on == m_windowShown) return;
    m_windowShown = on;
    emit windowShownChanged();
}

void App::show(const QStringList &links)
{
    setWindowShown(true);
    refreshSelected();
    emit showRequested(links);
}

void App::refreshSelected()
{
    const Download *d = m_engine->find(m_selectedId);
    if (!d) {
        // Nothing chosen: the first row
        if (!m_selectedId.isEmpty() || m_list->rowCount() == 0) {
            if (!m_selected.isEmpty()) {
                m_selected.clear();
                emit selectedChanged();
            }
            if (!m_selectedId.isEmpty()) m_selectedId.clear();
            if (m_list->rowCount() == 0) return;
        }
        m_selectedId = m_list->idAt(0);
        d = m_engine->find(m_selectedId);
        if (!d) return;
    }
    QVariantMap m;
    const QString why = m_engine->waitReason(d);
    const qint64 done = d->doneBytes();
    const int pct = d->size > 0 ? int(100.0 * double(done) / double(d->size)) : -1;
    m["id"] = d->id;
    m["name"] = d->name;
    m["kind"] = dl::kindOf(d->name, d->mime);
    m["state"] = int(d->state);
    m["url"] = d->url.toString();
    m["finalPath"] = d->finalPath;
    const QString site = (d->finalUrl.isEmpty() ? d->url : d->finalUrl).host();

    QString line, tone = QStringLiteral("muted");
    if (d->watched && d->state == Download::Active) {
        line = d->speed > 1000 ? tr("%1 so far · %2").arg(dl::size(done), dl::speed(d->speed)) : tr("%1 so far").arg(dl::size(done));
    } else switch (d->state) {
    case Download::Done: line = QStringList{dl::size(d->size), tr("Finished %1").arg(d->finished.toString(QStringLiteral("d MMM HH:mm")))}.join(QStringLiteral(" · ")); break;
    case Download::Mismatch: line = tr("%1 · arrived, but doesn’t match").arg(dl::size(d->size)); tone = QStringLiteral("bad"); break;
    case Download::Failed: line = d->error; tone = QStringLiteral("bad"); break;
    case Download::Checking: line = tr("%1 · checking the checksum").arg(dl::size(d->size)); break;
    case Download::Paused:
        line = pct >= 0 ? tr("Paused at %1% · %2 left").arg(pct).arg(dl::size(d->size - done)) : tr("Paused");
        tone = QStringLiteral("warn");
        break;
    default:
        if (!why.isEmpty() && why != QLatin1String("slot")) {
            line = pct >= 0 ? tr("Paused at %1% · %2 left").arg(pct).arg(dl::size(d->size - done)) : tr("Paused");
            tone = QStringLiteral("warn");
        } else if (why == QLatin1String("slot")) {
            line = d->size > 0 ? tr("%1 · waiting for its turn").arg(dl::size(d->size)) : tr("Waiting for its turn");
        } else {
            QStringList parts;
            if (d->size > 0) parts << dl::size(d->size) << QStringLiteral("%1%").arg(pct);
            else if (done > 0) parts << dl::size(done);
            parts << dl::speed(d->speed);
            if (d->size > 0 && d->speed > 1000) parts << tr("%1 left").arg(dl::duration(qint64((d->size - done) / d->speed)));
            line = parts.join(QStringLiteral(" · "));
        }
    }
    m["line"] = line;
    m["lineTone"] = tone;

    const QVariantList lanes = m_engine->lanes(d->id);
    m["lanes"] = lanes;
    int finishedPieces = 0;
    for (const Piece &p : d->pieces)
        if (p.complete()) ++finishedPieces;
    m["showLanes"] = d->state == Download::Active && why.isEmpty() && d->probed && !d->watched;
    m["lanesTitle"] = !d->ranges ? tr("One connection") : tr("%1 at once").arg(lanes.size());
    m["piecesNote"] = !d->ranges
        ? tr("This site sends the file only in one piece, so it comes on one connection. If it’s stopped, it starts over.")
        : tr("Each piece is a part of the file on its own connection. When one finishes, its connection takes over half of the slowest piece.")
              + (finishedPieces > 0 ? u' ' + (finishedPieces == 1 ? tr("1 piece done so far.") : tr("%1 pieces done so far.").arg(finishedPieces)) : QString());
    m["waitNote"] = why == QLatin1String("metered") ? tr("Paused on a metered network. It carries on from %1% on the next network that isn’t metered.").arg(qMax(0, pct))
                  : why == QLatin1String("battery") ? tr("Paused while the battery is low. It carries on when the computer is plugged in.")
                  : why == QLatin1String("schedule") ? tr("Waits for the set hours, from %1.").arg(m_settings->scheduleFrom())
                  : QString();

    // Another app's: the app, its home, and that it does the transfer itself
    m["watched"] = d->watched;
    m["appName"] = d->appName;
    m["appIcon"] = d->appIcon;
    m["appHome"] = d->appKind == QLatin1String("store") ? tr("From Zirah Store, in its own walls") : tr("In the %1").arg(d->appHome);
    m["appBadge"] = d->appKind == QLatin1String("box") ? d->appBadge : QString();
    m["appHue"] = d->appHue.isEmpty() ? QStringLiteral("#64748B") : d->appHue;
    m["appNote"] = d->watched ? tr("%1 does this download itself: Downloads doesn’t pause it, speed it up or carry it on after a restart. "
                                   "It shows it here and checks its checksum when it’s done.").arg(d->appName) : QString();
    m["canRetry"] = !d->watched;
    m["watchingNow"] = d->watched && d->state == Download::Active;
    m["hasLink"] = d->url.isValid();

    // Where from, where to, its checksum, and what a restart does to it
    QVariantList info;
    QString viaSub;
    if (d->watched && site.isEmpty() && d->state == Download::Active) viaSub = tr("Browsers say so when they finish a file");
    else if (d->watched) viaSub = site.isEmpty() ? tr("%1 didn’t say where it came from").arg(d->appName) : tr("Downloaded by %1").arg(d->appName);
    else if (d->via == QLatin1String("firefox")) viaSub = tr("Handed over by Firefox: bigger than %1 MB").arg(m_settings->firefoxMinMB());
    else if (d->via.startsWith(QLatin1String("browser:")))
        viaSub = tr("Handed over by %1: bigger than %2 MB").arg(d->appName).arg(m_settings->firefoxMinMB());
    else if (d->via == QLatin1String("you") || d->via.isEmpty() || d->via == QLatin1String("test")) viaSub = tr("Added by you");
    else viaSub = tr("Asked for by %1, and you said yes").arg(d->via);
    info << QVariantMap{{"k", tr("From")}, {"v", !site.isEmpty() ? site : d->watched && d->state == Download::Active ? tr("Not known yet") : tr("Not recorded")},
                        {"sub", viaSub}};
    info << QVariantMap{{"k", tr("Saved to")}, {"v", QFileInfo(d->folder).fileName()},
                        {"sub", d->finalPath.isEmpty() ? tr("Takes its name there once it’s complete and checked") : tr("As %1").arg(QFileInfo(d->finalPath).fileName())}};
    QString sumV, sumSub;
    if (d->sumExpected.isEmpty()) {
        sumV = tr("None given");
        sumSub = m_settings->checksums() && !d->sumLookupDone ? tr("Looking next to the file") : tr("Paste one to check the file");
        if (d->watched && d->state == Download::Active)
            sumSub = d->url.isValid() && m_settings->checksums() ? tr("Looked for beside the file when %1 is done").arg(d->appName) : tr("Paste one to check it when it’s done");
        else if (d->watched && !d->url.isValid())
            sumSub = tr("Paste one to check the file");
    } else {
        const QString from = d->sumSource == QLatin1String("page") ? tr("from the download page")
                           : d->sumSource == QLatin1String("you") ? tr("you gave")
                           : tr("from %1").arg(d->sumSource);
        sumV = QStringLiteral("%1 %2").arg(algoName(d->sumAlgo), from);
        sumSub = d->sumResult == QLatin1String("match") ? tr("Matches") : d->sumResult == QLatin1String("mismatch") ? tr("Doesn’t match")
               : d->sumResult == QLatin1String("kept") ? tr("Didn’t match; kept anyway")
               : d->watched ? tr("Checked when %1 is done").arg(d->appName) : tr("Checked when the last piece arrives");
    }
    info << QVariantMap{{"k", tr("Checksum")}, {"v", sumV}, {"sub", sumSub}};
    if ((d->hasWork() || d->state == Download::Paused) && !d->watched) {
        if (!d->probed) info << QVariantMap{{"k", tr("After a restart")}, {"v", tr("Carries on")}, {"sub", tr("Starts again where it can")}};
        else if (d->ranges) info << QVariantMap{{"k", tr("After a restart")}, {"v", tr("Carries on from where it stopped")}, {"sub", tr("This site allows resuming")}};
        else info << QVariantMap{{"k", tr("After a restart")}, {"v", tr("Starts over")}, {"sub", tr("This site sends files in one piece")}};
    }
    if (d->startedOver) info << QVariantMap{{"k", tr("Started over")}, {"v", tr("The file changed on its site")}, {"sub", tr("So it began again rather than mix two versions")}};
    info << QVariantMap{{"k", d->watched ? tr("Started") : tr("Added")}, {"v", d->added.toString(QStringLiteral("d MMM HH:mm"))}, {"sub", QString()}};
    m["info"] = info;
    m["needsChecksum"] = d->sumExpected.isEmpty() && (d->state != Download::Failed);

    m["mismatch"] = d->state == Download::Mismatch;
    m["expected"] = groupsOfFour(d->sumExpected);
    m["got"] = groupsOfFour(d->sumActual);
    m["sumFrom"] = d->sumSource == QLatin1String("page") ? tr("Expected, from the download page")
                 : d->sumSource == QLatin1String("you") ? tr("Expected, as you gave it")
                 : tr("Expected, from %1").arg(d->sumSource);
    m["site"] = site;
    m["failed"] = d->state == Download::Failed;
    m["error"] = d->error;
    m["canPause"] = d->hasWork() && !d->watched;
    m["canResume"] = d->state == Download::Paused;
    // Waiting for its turn or the set hours: Start Now (as the row's own button)
    m["canStart"] = d->hasWork() && (why == QLatin1String("slot") || why == QLatin1String("schedule"));
    m["done"] = d->state == Download::Done;
    m_selected = m;
    emit selectedChanged();
}

void App::toast(const QString &text)
{
    m_message = text;
    emit messageChanged();
    QTimer::singleShot(6000, this, [this, text] {
        if (m_message != text) return;
        m_message.clear();
        emit messageChanged();
    });
}

// ---- Actions --------------------------------------------------------------------------------

void App::act(const QString &id, const QString &action)
{
    if (action == QLatin1String("pause")) pause(id);
    else if (action == QLatin1String("resume")) resume(id);
    else if (action == QLatin1String("start")) startNow(id);
    else if (action == QLatin1String("show")) showInFiles(id);
    else if (action == QLatin1String("problem")) setSelectedId(id);
}

void App::pause(const QString &id) { m_engine->pause(id); }

void App::resume(const QString &id)
{
    const Download *d = m_engine->find(id);
    if (d && m_engine->waitReason(d) == QLatin1String("metered")) m_engine->downloadAnyway();
    m_engine->resume(id);
}

void App::startNow(const QString &id) { m_engine->startNow(id); }
void App::pauseAll() { m_engine->pauseAll(); }
void App::resumeAll() { m_engine->resumeAll(); }
void App::downloadAnyway() { m_engine->downloadAnyway(); }
void App::retry(const QString &id) { m_engine->retry(id); }
void App::remove(const QString &id, bool deleteFile)
{
    if (id == m_selectedId) m_selectedId.clear();
    m_engine->remove(id, deleteFile);
}
void App::keepAnyway(const QString &id) { m_engine->keepAnyway(id); }
void App::clearFinished() { m_engine->clearFinished(); }

void App::setChecksum(const QString &id, const QString &text)
{
    if (!validChecksum(text)) {
        toast(tr("That doesn’t look like a SHA-256 or SHA-512 checksum."));
        return;
    }
    m_engine->setChecksum(id, text);
}

bool App::validChecksum(const QString &text) const
{
    QString algo;
    return !dl::normalizeChecksum(text, &algo).isEmpty();
}

void App::showInFiles(const QString &id)
{
    const Download *d = m_engine->find(id);
    if (!d) return;
    const QString path = d->finalPath.isEmpty() ? d->folder : d->finalPath;
    if (!zirah::launchApp(QStringLiteral("org.zirah.Files"), {QFileInfo(path).isDir() ? path : QFileInfo(path).absolutePath()}))
        toast(tr("Files didn’t start."));
}

void App::openFile(const QString &id)
{
    const Download *d = m_engine->find(id);
    if (!d || d->finalPath.isEmpty()) return;
    if (d->state == Download::Mismatch) {
        toast(tr("It’s locked: its checksum didn’t match. Keep it anyway first, if you trust it."));
        return;
    }
    const QString problem = zirah::openDocument(d->finalPath);
    if (!problem.isEmpty()) toast(problem);
}

void App::copyLink(const QString &id)
{
    const Download *d = m_engine->find(id);
    if (!d) return;
    QGuiApplication::clipboard()->setText(d->url.toString());
    toast(tr("Link copied"));
}

// ---- The Add sheet --------------------------------------------------------------------------

void App::check(const QString &text)
{
    QStringList urls;
    for (QString line : text.split(QRegularExpression(QStringLiteral("[\\s,]+")), Qt::SkipEmptyParts)) {
        line = line.trimmed();
        if (line.isEmpty() || urls.contains(line)) continue;
        bool known = false;
        for (const QVariant &v : std::as_const(m_checked))
            if (v.toMap().value("url").toString() == line) known = true;
        if (!known) urls << line;
        if (urls.size() + m_checked.size() >= 50) break;
    }
    // Links no longer in the box go
    QVariantList kept;
    for (const QVariant &v : std::as_const(m_checked))
        if (text.contains(v.toMap().value("url").toString())) kept << v;
    m_checked = kept;
    for (const QString &u : urls) m_checked << QVariantMap{{"url", u}, {"state", "checking"}, {"checksum", QString()}};
    m_pending = 0;
    for (const QVariant &v : std::as_const(m_checked))
        if (v.toMap().value("state") == QLatin1String("checking")) ++m_pending;
    emit checkedChanged();
    if (!urls.isEmpty()) m_engine->inspect(urls);
}

void App::setLinkChecksum(int row, const QString &text)
{
    if (row < 0 || row >= m_checked.size()) return;
    QVariantMap m = m_checked.at(row).toMap();
    QString algo;
    const QString hex = dl::normalizeChecksum(text, &algo);
    if (hex.isEmpty() && !text.trimmed().isEmpty()) {
        toast(tr("That doesn’t look like a SHA-256 or SHA-512 checksum."));
        return;
    }
    m.insert("checksum", hex.isEmpty() ? QString() : algo + u':' + hex);
    m_checked[row] = m;
    emit checkedChanged();
}

int App::addChecked(const QString &folder, bool startNow)
{
    int n = 0;
    QString first;
    for (const QVariant &v : std::as_const(m_checked)) {
        const QVariantMap m = v.toMap();
        if (m.value("state") != QLatin1String("ok")) continue;
        Engine::NewDownload d;
        d.url = QUrl(m.value("url").toString());
        d.size = m.value("size").toLongLong() > 0 ? m.value("size").toLongLong() : -1;   // as the check found it
        d.folder = folder;
        d.checksum = m.value("checksum").toString();
        d.checksumSource = m.value("checksumFound").toString().isEmpty() ? QStringLiteral("you") : m.value("checksumFound").toString();
        d.startNow = startNow;
        const QString id = m_engine->add(d);
        if (!id.isEmpty()) {
            ++n;
            if (first.isEmpty()) first = id;
        }
    }
    clearChecked();
    if (!first.isEmpty()) setSelectedId(first);
    return n;
}

void App::clearChecked()
{
    m_checked.clear();
    m_pending = 0;
    emit checkedChanged();
}

QVariantList App::folderChoices() const
{
    QVariantList out;
    const QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    QStringList seen;
    auto add = [&](const QString &label, const QString &path) {
        if (path.isEmpty() || seen.contains(path) || !QFileInfo(path).isDir()) return;
        seen << path;
        out << QVariantMap{{"label", label}, {"path", path}};
    };
    add(tr("Downloads"), downloads);
    add(m_settings->folderName(), m_settings->folderPath());
    add(tr("Desktop"), QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));
    add(tr("Documents"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
    add(tr("Home"), QDir::homePath());
    return out;
}
