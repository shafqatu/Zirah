// SPDX-License-Identifier: GPL-3.0-or-later
#include "checkup.h"
#include "virus.h"
#include "area.h"
#include "doctorapp.h"
#include "viruscheck.h"

#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QJsonArray>
#include <QLocale>

#include <algorithm>

static Checkup *g_checkup = nullptr;

namespace
{
struct Step
{
    const char *key;
    const char *label;
    const char *detail;
    int seconds;     // about how long it takes, for "about a minute left"
    int most;        // the longest it may take before it's let go
};
// The order of the board (DoctorMain › Checking)
const Step kSteps[] = {
    {"speed", QT_TRANSLATE_NOOP("Checkup", "Speed right now"), QT_TRANSLATE_NOOP("Checkup", "Memory, the processor and its heat"), 4, 60},
    {"startup", QT_TRANSLATE_NOOP("Checkup", "Start-up and sign-in apps"), QT_TRANSLATE_NOOP("Checkup", "How long starting takes, and what starts with you"), 4, 60},
    {"space", QT_TRANSLATE_NOOP("Checkup", "Space and leftovers"), QT_TRANSLATE_NOOP("Checkup", "What fills the disk, and what can go"), 25, 300},
    {"copies", QT_TRANSLATE_NOOP("Checkup", "Exact copies of files"), QT_TRANSLATE_NOOP("Checkup", "Files that are the same, byte for byte"), 45, 900},
    {"temps", QT_TRANSLATE_NOOP("Checkup", "Temporary files"), QT_TRANSLATE_NOOP("Checkup", "Only those older than 10 days and not open"), 6, 120},
    {"health", QT_TRANSLATE_NOOP("Checkup", "Disk health and battery"), QT_TRANSLATE_NOOP("Checkup", "The disk’s own report, and the battery’s own numbers"), 4, 60},
    {"repair", QT_TRANSLATE_NOOP("Checkup", "Updates, the seal and backup"), QT_TRANSLATE_NOOP("Checkup", "Is the system as it was signed?"), 4, 60},
    {"safety", QT_TRANSLATE_NOOP("Checkup", "Safety settings"), QT_TRANSLATE_NOOP("Checkup", "Firewall, Secure Boot, encryption, screen lock, USB guard"), 4, 60},
    {"virus", QT_TRANSLATE_NOOP("Checkup", "Quick virus check of Downloads"), QT_TRANSLATE_NOOP("Checkup", "Virus check is added, so Downloads is checked too"), 40, 1200},
    {"net", QT_TRANSLATE_NOOP("Checkup", "Internet"), QT_TRANSLATE_NOOP("Checkup", "Wi-Fi or cable, router, names, VPN"), 6, 90},
};
QString words(const char *s) { return QCoreApplication::translate("Checkup", s); }
const Step *stepOf(const QString &key)
{
    for (const Step &s : kSteps)
        if (key == QLatin1String(s.key)) return &s;
    return nullptr;
}
int toneRank(const QString &tone)
{
    return tone == QLatin1String("bad") ? 0 : tone == QLatin1String("warn") ? 1 : tone == QLatin1String("info") ? 2 : 3;
}
QString dayOf(qint64 when)
{
    const QDate d = QDateTime::fromSecsSinceEpoch(when).date(), today = QDate::currentDate();
    if (d == today) return words(QT_TRANSLATE_NOOP("Checkup", "Today"));
    if (d == today.addDays(-1)) return words(QT_TRANSLATE_NOOP("Checkup", "Yesterday"));
    return QLocale().toString(d, d.year() == today.year() ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy"));
}
}

Checkup::Checkup(QObject *parent) : QObject(parent)
{
    m_record = m_store.latest();
    m_guard.setSingleShot(true);
    connect(&m_guard, &QTimer::timeout, this, [this] { stepDone({}, {}, true); });
}

Checkup *Checkup::instance()
{
    if (!g_checkup) g_checkup = new Checkup(qApp);
    QJSEngine::setObjectOwnership(g_checkup, QJSEngine::CppOwnership);
    return g_checkup;
}

void Checkup::start() { begin(false); }
void Checkup::startMonthly() { begin(true); }

void Checkup::begin(bool monthly)
{
    if (m_running) return;
    m_running = true;
    m_monthly = monthly;
    m_stopping = false;
    m_found.clear();
    m_fine.clear();
    m_steps.clear();
    // Pick P7: only when Virus check is added, and the person hasn't taken Downloads out of it
    const bool virus = zirah::viruses::engineHere() && VirusScan::downloadsInCheckUp();
    for (const Step &s : kSteps) {
        const QString key = QLatin1String(s.key);
        if (key == QLatin1String("virus") && !virus) continue;
        // The monthly one, with nobody there, knocks on nothing: a moment's internet isn't
        // worth a look a week later, and at Strict the firewall would ask about Doctor then
        if (key == QLatin1String("net") && monthly) continue;
        if (!DoctorApp::instance()->area(key)) continue;
        m_steps << QVariantMap{{"key", key}, {"label", words(s.label)}, {"detail", words(s.detail)}, {"state", "wait"},
                               {"tone", "none"}, {"result", QString()}, {"fraction", -1.0}};
    }
    m_at = -1;
    m_clock.start();
    emit changed();
    next();
}

void Checkup::next()
{
    disconnect(m_done);
    disconnect(m_progress);
    ++m_at;
    if (m_stopping || m_at >= m_steps.size()) { finish(); return; }
    const QString key = m_steps.at(m_at).toMap().value("key").toString();
    m_current = qobject_cast<DoctorArea *>(DoctorApp::instance()->area(key));
    if (!m_current) { setStep(m_at, {{"state", "skipped"}}); next(); return; }
    setStep(m_at, {{"state", "now"}, {"fraction", -1.0}});
    m_done = connect(m_current, &DoctorArea::checkedUp, this, [this](const QVariantList &f, const QVariantList &ok) { stepDone(f, ok, false); },
                     Qt::QueuedConnection);
    m_progress = connect(m_current, &DoctorArea::checkUpProgress, this, [this](const QString &words, double fraction) {
        QVariantMap over{{"fraction", fraction}};
        if (!words.isEmpty()) over.insert("detail", words);
        setStep(m_at, over);
    });
    const Step *s = stepOf(key);
    m_guard.start((s ? s->most : 120) * 1000);
    m_current->checkUp();
}

void Checkup::stepDone(const QVariantList &found, const QVariantList &fine, bool timedOut)
{
    if (!m_running || m_at < 0 || m_at >= m_steps.size()) return;
    m_guard.stop();
    disconnect(m_done);
    disconnect(m_progress);
    if (timedOut && m_current) m_current->stopCheckUp();
    const QString key = m_steps.at(m_at).toMap().value("key").toString();
    QString tone = QStringLiteral("ok");
    for (const QVariant &v : found) {
        QVariantMap f = v.toMap();
        if (!f.contains("area")) f.insert("area", key);
        if (toneRank(f.value("tone").toString()) < toneRank(tone)) tone = f.value("tone").toString();
        m_found << f;
    }
    if (timedOut) tone = QStringLiteral("none");
    const bool stoppedHere = m_stopping && (timedOut || found.isEmpty());   // not "Fine": it didn't finish looking
    for (const QVariant &v : fine) {
        QVariantMap f = v.toMap();
        if (!f.contains("area")) f.insert("area", key);
        m_fine << f;
    }
    // The row's result: a finding's own short words ("39.9 GB can go"), or how many
    QString result;
    const QString shortWords = found.size() == 1 ? found.first().toMap().value("short").toString() : QString();
    if (stoppedHere) result = tr("Stopped");
    else if (timedOut) result = tr("Took too long, so it was left out");
    else if (found.isEmpty()) result = tr("Fine", "result");
    else if (!shortWords.isEmpty()) result = shortWords;
    else if (found.size() == 1) result = tr("1 thing");
    else result = tr("%n things", nullptr, int(found.size()));
    // A finished row says again what it looked at, not its last "Looking at…"
    const Step *st = stepOf(key);
    setStep(m_at, {{"state", "done"}, {"tone", tone}, {"result", result}, {"fraction", 1.0}, {"detail", st ? words(st->detail) : QString()}});
    next();
}

void Checkup::stop()
{
    if (!m_running) return;
    m_stopping = true;
    if (!m_current) { next(); return; }
    m_current->stopCheckUp();                    // it ends with checkedUp: what it found so far
    m_guard.start(5000);                         // and if it doesn't, the check-up ends anyway
}

void Checkup::setStep(int i, const QVariantMap &over)
{
    if (i < 0 || i >= m_steps.size()) return;
    QVariantMap s = m_steps.at(i).toMap();
    for (auto it = over.cbegin(); it != over.cend(); ++it) s.insert(it.key(), it.value());
    m_steps[i] = s;
    emit changed();
}

void Checkup::finish()
{
    m_guard.stop();
    m_running = false;
    m_current = nullptr;
    // Nothing looked at: stopped before any part had, or no part answered in time (each took too
    // long). Nothing to keep, and the last check-up stays the last; a results page would only say
    // "Nothing needs your time" about nothing
    if (m_found.isEmpty() && m_fine.isEmpty()) {
        const bool stopped = m_stopping;
        m_stopping = false;
        m_showing = false;
        emit changed();
        DoctorApp::instance()->say(stopped ? tr("Stopped before anything was looked at. The last check-up stays as it was.")
                                           : tr("Nothing could be looked at this time. The last check-up stays as it was."));
        emit finished();
        return;
    }
    // Most useful first: what to do today, then what's worth a look, then good to know; heavier first in each
    std::stable_sort(m_found.begin(), m_found.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        const int tx = toneRank(x.value("tone").toString()), ty = toneRank(y.value("tone").toString());
        if (tx != ty) return tx < ty;
        return x.value("weight").toInt() > y.value("weight").toInt();
    });
    QJsonObject rec{{"when", QDateTime::currentSecsSinceEpoch()}, {"monthly", m_monthly}, {"stopped", m_stopping},
                    {"findings", QJsonArray::fromVariantList(m_found)}, {"fine", QJsonArray::fromVariantList(m_fine)},
                    {"later", QJsonArray()}, {"fixed", QJsonArray()}};
    m_store.add(rec);
    m_record = rec;
    m_stopping = false;
    m_showing = true;
    emit changed();
    emit finished();
}

QVariantList Checkup::findings() const
{
    QStringList gone;
    for (const QJsonValue &v : m_record.value(QLatin1String("later")).toArray()) gone << v.toString();
    for (const QJsonValue &v : m_record.value(QLatin1String("fixed")).toArray()) gone << v.toString();
    QVariantList out;
    for (const QJsonValue &v : m_record.value(QLatin1String("findings")).toArray())
        if (!gone.contains(v.toObject().value(QLatin1String("id")).toString())) out << v.toObject().toVariantMap();
    return out;
}

QVariantList Checkup::fine() const
{
    QVariantList out;
    QStringList fixedIds;
    for (const QJsonValue &v : m_record.value(QLatin1String("fixed")).toArray()) fixedIds << v.toString();
    // Fixed ones are fine now, first
    for (const QJsonValue &v : m_record.value(QLatin1String("findings")).toArray()) {
        const QJsonObject f = v.toObject();
        if (fixedIds.contains(f.value(QLatin1String("id")).toString()))
            out << QVariantMap{{"area", f.value(QLatin1String("area")).toString()}, {"text", tr("Fixed: %1").arg(f.value(QLatin1String("title")).toString())}, {"fixed", true}};
    }
    for (const QJsonValue &v : m_record.value(QLatin1String("fine")).toArray()) out << v.toObject().toVariantMap();
    return out;
}

bool Checkup::stopped() const { return m_record.value(QLatin1String("stopped")).toBool(); }
int Checkup::laterCount() const { return int(m_record.value(QLatin1String("later")).toArray().size()); }
qint64 Checkup::lastWhen() const { return qint64(m_record.value(QLatin1String("when")).toDouble()); }

QString Checkup::lastLine() const
{
    if (m_record.isEmpty()) return {};
    const int fixedN = m_record.value(QLatin1String("fixed")).toArray().size();
    const int worth = m_record.value(QLatin1String("findings")).toArray().size();
    const QString day = dayOf(lastWhen());
    if (fixedN == 1) return tr("%1, 1 thing fixed").arg(day);
    if (fixedN > 1) return tr("%1, %n things fixed", nullptr, fixedN).arg(day);
    if (worth == 1) return tr("%1, 1 thing worth a look").arg(day);
    if (worth > 1) return tr("%1, %n things worth a look", nullptr, worth).arg(day);
    return tr("%1, all fine").arg(day);
}

QVariantList Checkup::past() const
{
    QVariantList out;
    for (const QJsonValue &v : m_store.all()) {
        const QJsonObject r = v.toObject();
        const int worth = r.value(QLatin1String("findings")).toArray().size();
        const int fixedN = r.value(QLatin1String("fixed")).toArray().size();
        QString words;
        if (worth == 0) words = tr("Nothing worth a look");
        else if (fixedN >= worth) words = worth == 1 ? tr("1 thing worth a look; fixed") : tr("%n things worth a look; all fixed", nullptr, worth);
        else if (fixedN > 0) words = tr("%n things worth a look; %1 fixed", nullptr, worth).arg(fixedN);
        else if (worth == 1) words = tr("1 thing: %1").arg(r.value(QLatin1String("findings")).toArray().first().toObject().value(QLatin1String("title")).toString());
        else words = tr("%n things worth a look", nullptr, worth);
        out << QVariantMap{{"when", r.value(QLatin1String("when")).toDouble()}, {"day", dayOf(qint64(r.value(QLatin1String("when")).toDouble()))},
                           {"tone", worth == 0 || fixedN >= worth ? "ok" : "warn"}, {"words", words},
                           {"monthly", r.value(QLatin1String("monthly")).toBool()}};
    }
    return out;
}

void Checkup::watchParts()
{
    // A fix from a page (Space, Updates…) takes its finding off the list
    for (const Step &st : kSteps) {
        auto *a = qobject_cast<DoctorArea *>(DoctorApp::instance()->area(QLatin1String(st.key)));
        if (a) connect(a, &DoctorArea::fixed, this, &Checkup::onFixed, Qt::UniqueConnection);
    }
}

void Checkup::setShowing(bool on)
{
    if (on == m_showing) return;
    m_showing = on;
    emit changed();
}

void Checkup::later(const QString &id)
{
    QJsonArray l = m_record.value(QLatin1String("later")).toArray();
    if (l.contains(QJsonValue(id))) return;
    l.append(id);
    m_record.insert(QStringLiteral("later"), l);
    m_store.updateLatest(m_record);
    emit changed();
}

void Checkup::onFixed(const QString &id)
{
    bool known = false;
    for (const QJsonValue &v : m_record.value(QLatin1String("findings")).toArray()) known = known || v.toObject().value(QLatin1String("id")).toString() == id;
    QJsonArray f = m_record.value(QLatin1String("fixed")).toArray();
    if (!known || f.contains(QJsonValue(id))) return;
    f.append(id);
    m_record.insert(QStringLiteral("fixed"), f);
    m_store.updateLatest(m_record);
    emit changed();
}

double Checkup::progress() const
{
    if (m_steps.isEmpty()) return 0;
    double all = 0, done = 0;
    for (int i = 0; i < m_steps.size(); ++i) {
        const QVariantMap s = m_steps.at(i).toMap();
        const Step *st = stepOf(s.value("key").toString());
        const double w = st ? st->seconds : 5;
        all += w;
        const QString state = s.value("state").toString();
        if (state == QLatin1String("done") || state == QLatin1String("skipped")) done += w;
        else if (state == QLatin1String("now")) done += w * qBound(0.0, s.value("fraction").toDouble(), 1.0) * 0.9;
    }
    return all > 0 ? done / all : 0;
}

QString Checkup::left() const
{
    if (!m_running) return {};
    double seconds = 0;
    for (const QVariant &v : m_steps) {
        const QVariantMap s = v.toMap();
        const Step *st = stepOf(s.value("key").toString());
        const double w = st ? st->seconds : 5;
        const QString state = s.value("state").toString();
        if (state == QLatin1String("wait")) seconds += w;
        else if (state == QLatin1String("now")) seconds += w * (1 - qBound(0.0, s.value("fraction").toDouble(), 0.9));
    }
    if (seconds < 20) return tr("a few seconds left");
    if (seconds < 50) return tr("under a minute left");
    if (seconds < 90) return tr("about a minute left");
    return tr("about %n minutes left", nullptr, int(seconds / 60 + 0.5));
}
