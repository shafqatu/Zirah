// SPDX-License-Identifier: GPL-3.0-or-later
#include "travelinfo.h"
#include "opener.h"
#include "tripwords.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QLocale>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSet>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

using namespace zirah::travel;

namespace
{
const QString kSecurity = QStringLiteral("org.zirah.Security");
TravelInfo *s_instance = nullptr;

QVariantMap map(const QString &json) { return QJsonDocument::fromJson(json.toUtf8()).object().toVariantMap(); }
QVariantList list(const QString &json) { return QJsonDocument::fromJson(json.toUtf8()).array().toVariantList(); }

QDBusMessage call(const QString &method)
{
    return QDBusMessage::createMethodCall(QLatin1String(kService), QLatin1String(kPath), QLatin1String(kInterface), method);
}
QDBusMessage security(const QString &method)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kSecurity, QStringLiteral("/org/zirah/Security"), QStringLiteral("org.zirah.Security1"), method);
    m.setInteractiveAuthorizationAllowed(true);
    return m;
}
}

TravelInfo::TravelInfo(QObject *parent) : QObject(parent)
{
    if (!s_instance) s_instance = this;
    const QString sampled = qEnvironmentVariable("ZIRAH_TRAVEL_SAMPLE");
    if (!sampled.isEmpty()) { m_sample = true; sample(sampled); return; }
    m_reread.setSingleShot(true);
    m_reread.setInterval(80);
    connect(&m_reread, &QTimer::timeout, this, &TravelInfo::readTrip);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_reread.start(); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_reread.start(); });
    readTrip();
}

TravelInfo *TravelInfo::instance() { return s_instance; }

TravelInfo *TravelInfo::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance) s_instance = new TravelInfo(QCoreApplication::instance());
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

// ---- the state file ---------------------------------------------------------------------------------

void TravelInfo::watch()
{
    // The file is replaced whole, and is gone between trips: its folder is watched, or the nearest one that's there
    const QString dir = QFileInfo(statePath()).path();
    QDir().mkpath(dir);
    if (!m_watcher.directories().contains(dir)) m_watcher.addPath(dir);
    if (QFile::exists(statePath()) && !m_watcher.files().contains(statePath())) m_watcher.addPath(statePath());
}

void TravelInfo::readTrip()
{
    watch();
    m_state = readState();
    QVariantMap t = m_state.toJson().toVariantMap();
    t.insert(QStringLiteral("leftText"), dayText(m_state.left));
    t.insert(QStringLiteral("leftWeekday"), weekdayText(m_state.left));
    t.insert(QStringLiteral("backText"), dayText(m_state.back));
    t.insert(QStringLiteral("keepText"), dayText(m_state.keepUntil));
    if (t == m_trip) return;
    m_trip = t;
    emit tripChanged();
}

// ---- the engine -------------------------------------------------------------------------------------

void TravelInfo::setProblem(const QString &words)
{
    if (m_problem == words) return;
    m_problem = words;
    emit problemChanged();
}

void TravelInfo::clearProblem() { setProblem({}); }

void TravelInfo::ask(const QString &method, const QVariantList &args, const std::function<void(const QString &)> &then, int timeout)
{
    if (m_sample) return;
    QDBusMessage m = call(method);
    m.setArguments(args);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, timeout), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, then](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() == QDBusMessage::ErrorMessage) { setProblem(tr("Travel isn’t answering: %1").arg(r.errorMessage())); return; }
        if (then) then(r.arguments().value(0).toString());
    });
}

void TravelInfo::askWith(const QString &method, const QVariantList &args, const QString &password, const std::function<void(const QString &)> &then)
{
    if (m_sample) return;
    // Through a pipe, never over the bus: what's said on a bus can be listened to
    int ends[2];
    if (::pipe2(ends, O_CLOEXEC) != 0) return;
    QByteArray bytes = password.toUtf8();
    if (bytes.size() <= 1024) (void)!::write(ends[1], bytes.constData(), size_t(bytes.size()));
    ::explicit_bzero(bytes.data(), size_t(bytes.size()));
    ::close(ends[1]);
    QVariantList all = args;
    all << QVariant::fromValue(QDBusUnixFileDescriptor(ends[0]));
    ::close(ends[0]);
    ask(method, all, then);
}

void TravelInfo::setFollow(bool on)
{
    if (on == m_follow) return;
    m_follow = on;
    emit followChanged();
    if (m_sample) return;
    QDBusConnection bus = QDBusConnection::sessionBus();
    const struct { const char *name, *slot; } signals_[] = {{"Changed", SLOT(onChanged(QString))}, {"Sizes", SLOT(onSizes(QString))}, {"Fetched", SLOT(onFetched(QString))}};
    for (const auto &s : signals_) {
        if (on) bus.connect(QLatin1String(kService), QLatin1String(kPath), QLatin1String(kInterface), QLatin1String(s.name), this, s.slot);
        else bus.disconnect(QLatin1String(kService), QLatin1String(kPath), QLatin1String(kInterface), QLatin1String(s.name), this, s.slot);
    }
    if (on) ask(QStringLiteral("State"), {}, [this](const QString &s) { onChanged(s); });
}

void TravelInfo::onChanged(const QString &state)
{
    m_live = map(state);
    emit liveChanged();
    readTrip();
}

void TravelInfo::onSizes(const QString &sizes) { m_sizes = map(sizes); emit sizesChanged(); }

void TravelInfo::onFetched(const QString &answer)
{
    const QVariantMap a = map(answer);
    if (a.contains(QStringLiteral("files"))) emit inside(a.value(QStringLiteral("files")).toList());
    if (a.contains(QStringLiteral("made"))) emit fetched(a.value(QStringLiteral("made")).toString());
}

void TravelInfo::lookAround()
{
    ask(QStringLiteral("Look"), {}, [this](const QString &s) {
        m_look = map(s);
        m_drives = m_look.value(QStringLiteral("drives")).toList();
        m_disk = m_look.value(QStringLiteral("disk")).toMap();
        emit lookChanged();
        emit drivesChanged();
        emit locksChanged();
    });
}

void TravelInfo::lookForDrives()
{
    ask(QStringLiteral("Drives"), {}, [this](const QString &s) {
        const QVariantList d = list(s);
        ask(QStringLiteral("Found"), {}, [this, d](const QString &f) {
            QVariantList found = list(f);
            for (QVariant &v : found) {
                QVariantMap m = v.toMap();
                m.insert(QStringLiteral("sealedText"), dayText(QDate::fromString(m.value(QStringLiteral("sealed")).toString(), Qt::ISODate)));
                v = m;
            }
            if (d == m_drives && found == m_found) return;
            m_drives = d;
            m_found = found;
            emit drivesChanged();
        });
    });
}

void TravelInfo::openDrives()
{
    if (m_sample) return;
    const QString udisks = QStringLiteral("org.freedesktop.UDisks2");
    QDBusMessage m = QDBusMessage::createMethodCall(udisks, QStringLiteral("/org/freedesktop/UDisks2/Manager"), QStringLiteral("org.freedesktop.UDisks2.Manager"), QStringLiteral("GetBlockDevices"));
    m << QVariantMap{};
    auto *watch = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [udisks](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QList<QDBusObjectPath>> r = *w;
        if (r.isError()) return;
        for (const QDBusObjectPath &p : r.value()) {
            // The same ones as the desktop's own (src/shell/drives.cpp); one that's open already says so, and that's that
            QDBusInterface block(udisks, p.path(), QStringLiteral("org.freedesktop.UDisks2.Block"), QDBusConnection::systemBus());
            if (!block.property("HintAuto").toBool() || block.property("HintSystem").toBool() || block.property("HintIgnore").toBool()
                || block.property("IdUsage").toString() != QLatin1String("filesystem")) continue;
            QDBusMessage mount = QDBusMessage::createMethodCall(udisks, p.path(), QStringLiteral("org.freedesktop.UDisks2.Filesystem"), QStringLiteral("Mount"));
            mount << QVariantMap{{QStringLiteral("auth.no_user_interaction"), true}};
            QDBusConnection::systemBus().asyncCall(mount);
        }
    });
}

void TravelInfo::readPasswords()
{
    m_passwordsProblem.clear();
    emit passwordsChanged();
    ask(QStringLiteral("Passwords"), {}, [this](const QString &s) {
        const QVariantMap m = map(s);
        m_passwordsProblem = m.value(QStringLiteral("error")).toString();
        if (m_passwordsProblem.isEmpty()) {
            m_passwords = m.value(QStringLiteral("passwords")).toList();
            m_passwordsRead = true;
        }
        emit passwordsChanged();
    }, 10 * 60 * 1000);
}

void TravelInfo::pack(const QVariantMap &plan, const QString &password)
{
    setProblem({});
    askWith(QStringLiteral("Pack"), {QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(plan)).toJson(QJsonDocument::Compact))}, password, [this](const QString &why) { setProblem(why); });
}

void TravelInfo::unpack(const QVariantMap &place, const QString &password)
{
    setProblem({});
    askWith(QStringLiteral("Unpack"), {place.isEmpty() ? QString() : QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(place)).toJson(QJsonDocument::Compact))}, password,
            [this](const QString &why) { setProblem(why); });
}

void TravelInfo::stop() { ask(QStringLiteral("Stop"), {}, {}); }
void TravelInfo::giveUp() { setProblem({}); ask(QStringLiteral("GiveUp"), {}, [this](const QString &why) { setProblem(why); }); }
void TravelInfo::goOn() { setProblem({}); ask(QStringLiteral("GoOn"), {}, [this](const QString &why) { setProblem(why); }); }
void TravelInfo::empty() { setProblem({}); ask(QStringLiteral("Empty"), {}, [this](const QString &why) { setProblem(why); }); }
void TravelInfo::eject() { setProblem({}); ask(QStringLiteral("Eject"), {}, [this](const QString &why) { if (why.isEmpty()) emit ejected(); else setProblem(why); }, 120000); }
void TravelInfo::listInside(const QString &password) { setProblem({}); askWith(QStringLiteral("List"), {}, password, [this](const QString &why) { setProblem(why); }); }
void TravelInfo::fetch(const QString &path, const QString &password) { setProblem({}); askWith(QStringLiteral("Fetch"), {path}, password, [this](const QString &why) { setProblem(why); }); }

void TravelInfo::setHidden(bool hidden)
{
    ask(QStringLiteral("SetHidden"), {hidden}, [this](const QString &) { readTrip(); });
}

// ---- the stricter locks (zirah-securityd) ----------------------------------------------------------

void TravelInfo::onSecurity() { readLocks(); }

void TravelInfo::readLocks()
{
    if (m_sample) return;
    static bool listening = false;
    if (!listening) {
        listening = true;
        QDBusConnection::systemBus().connect(kSecurity, QStringLiteral("/org/zirah/Security"), QStringLiteral("org.zirah.Security1"), QStringLiteral("Changed"), this, SLOT(onSecurity()));
    }
    QFile f(QStringLiteral("/run/zirah/disk.json"));
    if (f.open(QIODevice::ReadOnly)) m_disk = QJsonDocument::fromJson(f.readAll()).object().toVariantMap();
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(security(QStringLiteral("Travel")), 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QString> r = *w;
        if (r.isError()) return;
        m_locks = map(r.value());
        emit locksChanged();
    });
}

void TravelInfo::setLock(const QString &name, bool on)
{
    if (m_sample) { m_locks.insert(name, on); emit locksChanged(); return; }
    setProblem({});
    QDBusMessage m = security(QStringLiteral("SetTravelLock"));
    m << name << on;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 10 * 60 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        readLocks();                            // refused, or the password wasn't typed: the switch goes back
    });
}

// A PIN is the disk's, not this account's: what's remembered here is only that it came with the trip,
// so that unpacking can offer to take it away, and never one that was there before
static QString pinMark() { return QFileInfo(statePath()).path() + QStringLiteral("/pin-for-trip"); }

bool TravelInfo::pinForTrip() const
{
    if (m_sample) return m_locks.value(QStringLiteral("pinMine")).toBool();
    return m_disk.value(QStringLiteral("hasPin")).toBool() && m_locks.value(QStringLiteral("level")).toString() != QLatin1String("strict") && QFile::exists(pinMark());
}

void TravelInfo::setPinForTrip(bool on)
{
    if (m_sample) return;
    if (on) {
        QDir().mkpath(QFileInfo(pinMark()).path());
        QFile f(pinMark());
        if (f.open(QIODevice::WriteOnly)) f.write("The start-up PIN was added for a trip (Control Panel > Travel).\n");
    } else QFile::remove(pinMark());
    emit locksChanged();
}

// ---- other programs ---------------------------------------------------------------------------------

void TravelInfo::openWindow(const QStringList &args)
{
    if (m_sample) return;
    zirah::launchDetached(QStringList{QStringLiteral("zirah-travel")} + args, QStringLiteral("zirah-travel"));
}

void TravelInfo::openPage(const QString &page)
{
    if (m_sample) return;
    zirah::launchDetached(QStringList{QStringLiteral("zirah-control-panel"), QStringLiteral("--page"), page}, QStringLiteral("zirah-control-panel"));
}

void TravelInfo::turnOff()
{
    // The shell's own menu: what's still open is closed first, as always
    if (m_sample) return;
    zirah::launchDetached(QStringList{QStringLiteral("zirah-shell"), QStringLiteral("--power-menu")}, QStringLiteral("zirah-shell"));
}

// ---- words ------------------------------------------------------------------------------------------

QString TravelInfo::newPassword() const
{
    QStringList out;
    while (out.size() < 5) {
        const QString w = QLatin1String(kTripWords[QRandomGenerator::system()->bounded(int(std::size(kTripWords)))]);
        if (!out.contains(w)) out << w;
    }
    return out.join(u'-');
}

int TravelInfo::strength(const QString &password) const
{
    // Made of words, or of signs: the smaller of the two guesses counts
    if (password.size() < 8) return password.isEmpty() ? 0 : 1;
    static const QRegularExpression between(QStringLiteral("[\\s\\-_.,]+"));
    const QStringList words = password.split(between, Qt::SkipEmptyParts);
    int kinds = 0;
    bool lower = false, upper = false, digit = false, other = false;
    for (const QChar c : password) (c.isLower() ? lower : c.isUpper() ? upper : c.isDigit() ? digit : other) = true;
    kinds = (lower ? 26 : 0) + (upper ? 26 : 0) + (digit ? 10 : 0) + (other ? 20 : 0);
    QSet<QChar> seen;
    for (const QChar c : password) seen.insert(c);
    double bits = std::min<double>(password.size(), seen.size() * 1.6) * std::log2(std::max(2, kinds));
    const QSet<QString> different(words.cbegin(), words.cend());
    if (words.size() >= 2 && std::all_of(words.cbegin(), words.cend(), [](const QString &w) { return w.size() >= 3 && std::all_of(w.cbegin(), w.cend(), [](QChar c) { return c.isLetter(); }); }))
        bits = std::min(bits, double(different.size()) * 10.3);
    else if (words.size() == 1 && !digit && !other)
        bits = std::min(bits, 22.0);
    return bits >= 48 ? 4 : bits >= 38 ? 3 : bits >= 28 ? 2 : 1;
}

QString TravelInfo::sizeText(double bytes) const
{
    static const char *const units[] = {"B", "kB", "MB", "GB", "TB"};
    int u = 0;
    while (bytes >= 999.5 && u < 4) { bytes /= 1000; ++u; }
    return QLocale().toString(bytes, 'f', u > 1 && bytes < 100 && std::abs(bytes - std::round(bytes)) >= 0.05 ? 1 : 0) + QChar(0xA0) + QLatin1String(units[u]);
}

QString TravelInfo::timeText(double seconds) const
{
    const int minutes = int(std::ceil(seconds / 60));
    if (minutes <= 1) return tr("About a minute left");
    if (minutes < 60) return tr("About %n minutes left", nullptr, minutes);
    const int hours = int(std::lround(minutes / 60.0));
    return hours == 1 ? tr("About an hour left") : tr("About %n hours left", nullptr, hours);
}

QString TravelInfo::dayText(const QDate &day) const
{
    if (!day.isValid()) return {};
    // The language's own long date without its year and weekday
    static const QRegularExpression rest(QStringLiteral("[,،]?\\s*(?:'[^']*'\\s*)*y+(?:\\s*'[^']*')*\\s*[,،]?|d{3,4}\\s*[,،]?\\s*"));
    QString format = QLocale().dateFormat(QLocale::LongFormat);
    format.remove(rest);
    format = format.trimmed();
    if (!format.contains(u'd') || !format.contains(u'M')) format = QStringLiteral("d MMMM");
    return QLocale().toString(day, format);
}

QString TravelInfo::monthTrip(const QDate &day) const { return tr("%1 trip", "a month's name, as in January trip").arg(QLocale().standaloneMonthName(day.month())); }

QString TravelInfo::weekdayText(const QDate &day) const
{
    // The language's own long date without its year ("Saturday 2 January"): the order and the commas are its own
    static const QRegularExpression year(QStringLiteral("[,،]?\\s*(?:'[^']*'\\s*)*y+(?:\\s*'[^']*')*"));
    QString format = QLocale().dateFormat(QLocale::LongFormat);
    format = format.remove(year).trimmed();
    if (!format.contains(u"dddd") || !format.contains(u'M')) format = QStringLiteral("dddd d MMMM");
    return day.isValid() ? QLocale().toString(day, format) : QString();
}

void TravelInfo::countMade()
{
    if (m_sample) { m_made = {{"photos", 318}, {"documents", 3}, {"other", 0}}; emit madeChanged(); return; }
    if (!m_state.left.isValid()) return;
    const QDateTime since = m_state.leftAt > 0 ? QDateTime::fromSecsSinceEpoch(m_state.leftAt) : m_state.left.startOfDay();
    QThread *t = QThread::create([this, since] {
        static const QSet<QString> photos{"jpg", "jpeg", "png", "heic", "heif", "webp", "avif", "raw", "dng", "cr2", "cr3", "nef", "arw", "mp4", "mov", "gif"},
                                   documents{"pdf", "odt", "ods", "odp", "doc", "docx", "xls", "xlsx", "ppt", "pptx", "txt", "md", "rtf", "csv", "fxboard", "epub"};
        int p = 0, d = 0, o = 0, seen = 0;
        for (const QFileInfo &top : QDir::home().entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
            if (top.fileName() == QLatin1String("Clouds")) continue;
            QDirIterator it(top.filePath(), QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
            while (it.hasNext() && ++seen < 300000) {
                const QFileInfo f = it.nextFileInfo();
                const QDateTime made = f.birthTime().isValid() ? f.birthTime() : f.lastModified();
                if (made < since) continue;
                const QString s = f.suffix().toLower();
                ++(photos.contains(s) ? p : documents.contains(s) ? d : o);
            }
        }
        QMetaObject::invokeMethod(this, [this, p, d, o] { m_made = {{"photos", p}, {"documents", d}, {"other", o}}; emit madeChanged(); });
    });
    connect(t, &QThread::finished, t, &QObject::deleteLater);
    t->start(QThread::LowPriority);
}

// ---- made up, for pictures (ZIRAH_TRAVEL_SAMPLE=pack, sealing, away…) ------------------------------

void TravelInfo::sample(const QString &name)
{
    const QDate left(2027, 1, 1), back(2027, 1, 14);
    const auto gb = [](double g) { return g * 1e9; };
    State s;
    s.phase = name == QLatin1String("away") || name == QLatin1String("ready") ? QStringLiteral("away") : name == QLatin1String("unpack") || name == QLatin1String("inside") ? QStringLiteral("away")
              : name == QLatin1String("home") ? QStringLiteral("home") : name == QLatin1String("sealing") ? QStringLiteral("packing") : QString();
    s.left = left; s.back = back; s.placeKind = QStringLiteral("drive"); s.place = tr("Blue drive"); s.folders = 4; s.bytes = qint64(gb(42.6)); s.files = 18204;
    s.passwordsHome = 212; s.passwordsHere = 14; s.accounts = {tr("Work mail"), tr("Cloud drives")}; s.keepUntil = back.addDays(30);
    m_state = s;
    m_trip = s.toJson().toVariantMap();
    m_trip.insert("leftText", dayText(s.left)); m_trip.insert("leftWeekday", weekdayText(s.left)); m_trip.insert("backText", dayText(s.back)); m_trip.insert("keepText", dayText(s.keepUntil));
    m_live = {{"phase", s.phase}, {"name", monthTrip(left)}, {"working", name == QLatin1String("sealing")}, {"step", "comparing"}, {"done", gb(26.4)}, {"total", gb(42.6)}, {"filesDone", 11290}, {"files", 18204},
              {"secondsLeft", 350}, {"disk", QVariantMap{{"ssd", true}, {"encrypted", true}, {"chip", true}}},
              {"report", QVariantMap{{"files", 18204}, {"both", 2}, {"bothNames", QVariantList{"Trips/Packing list.txt", "Trips/Costs.ods"}}, {"passwords", 212}}}};
    const auto folder = [](const char *path, const char *standard, QVariantList inside = {}) { return QVariantMap{{"path", path}, {"name", path}, {"standard", standard}, {"inside", inside}}; };
    m_look = {{"folders", QVariantList{folder("Documents", "documents"), folder("Downloads", "downloads"), folder("Music", "music"), folder("Pictures", "pictures", {"Pictures/2026", "Pictures/Family"}),
                                       folder("Taxes", ""), folder("Trips", ""), folder("Work", "")}},
              {"accounts", QVariantList{QVariantMap{{"key", "mail:a"}, {"kind", "mail"}, {"label", "Post"}, {"detail", "anna@post.example"}}, QVariantMap{{"key", "mail:b"}, {"kind", "mail"}, {"label", tr("Work mail")}, {"detail", "anna@work.example"}},
                                        QVariantMap{{"key", "clouds"}, {"kind", "clouds"}, {"label", tr("Cloud drives")}}, QVariantMap{{"key", "sites"}, {"kind", "sites"}, {"label", tr("Signed-in sites")}, {"detail", "Firefox"}}}},
              {"clouds", QVariantList{QVariantMap{{"id", "x"}, {"label", "Nimbus"}, {"detail", "anna@post.example"}}}}, {"ssh", "anna@desk"},
              {"backup", QVariantMap{{"ready", true}, {"kind", "drive"}, {"drive", "Archive"}, {"last", "2026-12-30"}}}};
    m_drives = {QVariantMap{{"uuid", "AA"}, {"label", tr("Blue drive")}, {"free", gb(812)}, {"size", gb(1000)}, {"usb", true}, {"backup", false}}};
    m_found = {QVariantMap{{"id", "b"}, {"label", tr("Blue drive")}, {"sealedText", dayText(left)}, {"driveUuid", "AA"}, {"folder", "Zirah Travel/b"}, {"mine", true}}};
    const auto size = [](double bytes) { return QVariantMap{{"bytes", bytes}, {"files", 100}}; };
    m_sizes = {{"Documents", size(gb(0.3))}, {"Downloads", size(gb(6))}, {"Music", size(gb(38))}, {"Pictures", size(gb(95))}, {"Pictures/2026", size(gb(64))}, {"Pictures/Family", size(gb(31))},
               {"Taxes", size(gb(2.1))}, {"Trips", size(gb(1.2))}, {"Work", size(gb(9.4))}};
    const struct { const char *title, *user, *use; } sites[] = {{"Skyline Air", "anna@post.example", "ticket"}, {"Casa do Rio", "anna", "hotel"}, {"Northbank", "anna 4417", "bank"}, {"Tally card", "anna", "bank"},
        {"City Trains", "anna", "ticket"}, {"Post", "anna@post.example", "mail"}, {"Maps", "anna", "way"}, {"Phone company", "+44 7700 900123", "phone"}, {"Trip insurance", "20418", "papers"}, {"Harbour Wi-Fi", "Network", "way"},
        {"Ferry line", "anna", "ticket"}, {"Second card", "anna", "bank"}, {"Car rental", "anna", "way"}, {"Clinic", "anna", "papers"}};
    int i = 0;
    for (const auto &p : sites) m_passwords << QVariantMap{{"id", QString::number(++i)}, {"title", p.title}, {"username", p.user}, {"use", p.use}, {"suggested", true}};
    for (; i < 226;) { ++i; m_passwords << QVariantMap{{"id", QString::number(i)}, {"title", tr("Site %1").arg(i)}, {"username", "anna"}, {"use", ""}, {"suggested", false}}; }
    m_passwordsRead = true;
    m_locks = {{"away", s.gone()}, {"usb", true}, {"finger", true}, {"idle", true}, {"vpn", true}, {"hidden", true}, {"vpns", 1}, {"level", "standard"}};
    m_disk = {{"encrypted", true}, {"chip", true}, {"hasPin", true}};
}
