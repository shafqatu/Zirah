#include "lockscreen.h"
#include "language.h"
#include "clockrule.h"
#include "lendinfo.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <pwd.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <utility>

extern char **environ;

namespace
{
LockScreen *s_instance = nullptr;
const QString kHelper = QStringLiteral("/usr/libexec/zirah/zirah-lock-auth");
// The login keyring's command (src/keyring/main.cpp): --unlock reads the password from standard input
const char kKeyring[] = "/usr/libexec/zirah/zirah-keyring";
// A borrower's account (src/lend/CONTRACT.md, "The borrower's account")
constexpr uid_t kLentFirst = 59000, kLentLast = 59099;

void wipe(QByteArray &b)
{
    if (!b.isEmpty()) explicit_bzero(b.data(), size_t(b.size()));
    b.clear();
}
void wipe(QString &s)
{
    if (!s.isEmpty()) explicit_bzero(s.data(), size_t(s.size()) * sizeof(QChar));
    s.clear();
}

// Control Panel › Language & Region, as the top bar reads it (shell.json "prefs")
QJsonObject shellPrefs()
{
    static QDateTime seen;
    static QJsonObject prefs;
    const QString path = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/zirah/shell.json");
    const QDateTime changed = QFileInfo(path).lastModified();
    if (changed != seen) {
        seen = changed;
        QFile f(path);
        prefs = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("prefs")).toObject() : QJsonObject();
    }
    return prefs;
}
QString clockText(const QDateTime &when)
{
    // The person's choice, else their formats' language's (clockrule.h):
    // "3:16 AM" in American English, "3:16" in German (the lock's big clock
    // has no leading zero)
    const QJsonObject prefs = shellPrefs();
    const QString formats = prefs.value(QLatin1String("region.formats")).toString();
    const QString hours = zirah::clockrule::choice(prefs.value(QLatin1String("clock.hours")).toVariant(), prefs.value(QLatin1String("clock.24h")).toVariant());
    return zirah::language::date(when, zirah::language::clockFormat(hours, formats, false), formats);
}

QString readFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    return QString::fromUtf8(f.readAll()).trimmed();
}

}   // namespace

LockScreen::LockScreen(QObject *parent) : QObject(parent)
{
    s_instance = this;
    if (const passwd *pw = getpwuid(getuid())) {
        m_user = QString::fromLocal8Bit(pw->pw_name);
        m_fullName = QString::fromLocal8Bit(pw->pw_gecos).section(u',', 0, 0).trimmed();
    }
    if (m_fullName.isEmpty()) m_fullName = m_user;
    // Their picture (Control Panel › Users), round already
    const QString pic = QStringLiteral("/var/lib/zirah/users/%1.png").arg(m_user);
    if (QFileInfo::exists(pic)) m_picture = QUrl::fromLocalFile(pic).toString();

    // The finger broker says how a finger goes, by the token PAM's step gave
    QDBusConnection::systemBus().connect(QStringLiteral("org.zirah.Security"), QStringLiteral("/org/zirah/Security/Fingers"),
                                         QStringLiteral("org.zirah.Security.Fingers1"), QStringLiteral("State"), this,
                                         SLOT(fingerState(QString,QString,QString)));
    m_again.setSingleShot(true);
    m_again.setInterval(1200);
    connect(&m_again, &QTimer::timeout, this, &LockScreen::startHelper);

    tick();
    m_clock.start(this, [this] { tick(); });       // once a minute: no seconds are shown
    refreshFacts();
    // The charger and the network as they change; everything every 30 s anyway
    m_news.start(this, [this](const QString &) { refreshFacts(); });
    // … and the count of notifications when the list is written
    auto *notes = new QFileSystemWatcher({QDir::homePath() + QStringLiteral("/.local/state/zirah")}, this);
    auto *soon = new QTimer(this);
    soon->setSingleShot(true);
    soon->setInterval(500);
    connect(notes, &QFileSystemWatcher::directoryChanged, soon, qOverload<>(&QTimer::start));
    connect(soon, &QTimer::timeout, this, &LockScreen::refreshFacts);
    m_facts.setInterval(30000);
    connect(&m_facts, &QTimer::timeout, this, &LockScreen::refreshFacts);
    m_facts.start();

    // Lend it safely: the status file, and zirah-lendd's answers to what this lock asked
    LendInfo *lend = LendInfo::instance() ? LendInfo::instance() : LendInfo::create(nullptr, nullptr);
    connect(lend, &LendInfo::statusChanged, this, &LockScreen::lendStatus);
    connect(lend, &LendInfo::takenBack, this, [this] { lendAnswered(true, {}); });
    connect(lend, &LendInfo::moreTimeGiven, this, [this] { lendAnswered(true, {}); });
    connect(lend, &LendInfo::failed, this, [this](const QString &why) { lendAnswered(false, why); });
    // The switching face's longest stay
    m_switchCap.setSingleShot(true);
    connect(&m_switchCap, &QTimer::timeout, this, [this] { if (m_switch == Switch::Starting) setSwitch(Switch::None); });
    // The borrower's things, counted again now and then while the time's-up face shows
    m_thingsTimer.setInterval(60000);
    connect(&m_thingsTimer, &QTimer::timeout, this, &LockScreen::countThings);
    m_lastLendMode = lendMode();
    m_lastLendState = lend->state();
    if (m_lastLendMode == QLatin1String("timeup")) countThings();
    if (m_lastLendMode == QLatin1String("takeback") && !borrowerAccount()) m_ownPicture = findOwnPicture();
}

LockScreen::~LockScreen()
{
    if (m_helper) {
        m_helper->disconnect(this);
        m_helper->kill();
        m_helper->waitForFinished(500);
    }
    m_typed.fill('\0');
    wipe(m_kept);
    if (s_instance == this) s_instance = nullptr;
}

LockScreen *LockScreen::instance() { return s_instance; }

LockScreen *LockScreen::create(QQmlEngine *, QJSEngine *)
{
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

void LockScreen::begin()
{
    if (m_demo) return;
    m_begun = true;
    startHelper();
    // A borrower without a PIN has nothing to lock
    lendStatus();
}

// The switching face's stages (see m_switch)
void LockScreen::setSwitch(int stage)
{
    if (m_switch == stage) return;
    m_switch = stage;
    m_switchCap.stop();
    // Starting: zirah-lendd's "switching" flag is up; it stays at most 40 s
    // (zirah-lendd waits 5 s for this lock, then tries 30 s), in case the
    // flag never comes down
    if (stage == Switch::Starting) m_switchCap.start(40000);
    // Didn't come through: the next unlock opens the keyring again too
    if (stage == Switch::Failed) {
        m_lendBusy = false;
        if (m_state == QLatin1String("busy")) setState(QStringLiteral("ready"));
    }
    m_lastLendMode = QStringLiteral("?");   // (switchFailed changes even when the face doesn't)
    lendMaybeChanged();
}

QString LockScreen::sizeText(double bytes) const
{
    return bytes > 0 ? QLocale().formattedDataSize(qint64(bytes), 0, QLocale::DataSizeSIFormat) : QString();
}

void LockScreen::setState(const QString &s, const QString &m)
{
    if (m_state == s && m_message == m) return;
    m_state = s;
    m_message = m;
    emit stateChanged();
}

void LockScreen::setFinger(const QString &state, int tries, const QString &note)
{
    if (m_finger == state && m_fingerTries == tries && m_fingerNote == note) return;
    m_finger = state;
    m_fingerTries = tries;
    m_fingerNote = note;
    emit fingerChanged();
}

// One PAM conversation per try, in its own process
void LockScreen::startHelper()
{
    // (a remote try still waiting gets its answer: not this time, and its
    // password isn't kept for the next conversation's prompt)
    if (auto done = std::exchange(m_remoteDone, nullptr)) {
        forgetRemote();
        done(false);
    }
    if (m_helper) {
        m_helper->disconnect(this);
        m_helper->kill();
        m_helper->deleteLater();
        m_helper = nullptr;
    }
    m_buffer.clear();
    m_promptPending = false;
    m_fingerToken.clear();
    setFinger({});
    m_helper = new QProcess(this);
    m_helper->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    connect(m_helper, &QProcess::readyReadStandardOutput, this, &LockScreen::readHelper);
    connect(m_helper, &QProcess::finished, this, [this] {
        // Ended without a verdict (killed, crashed): ask again
        if (m_state != QLatin1String("unlocking")) m_again.start();
    });
    m_helper->start(kHelper, {});
    if (m_state == QLatin1String("starting")) setState(QStringLiteral("ready"));
}

void LockScreen::readHelper()
{
    if (!m_helper) return;
    m_buffer += m_helper->readAllStandardOutput();
    while (true) {
        const int nl = m_buffer.indexOf('\n');
        if (nl < 0) return;
        const QString line = QString::fromUtf8(m_buffer.left(nl));
        m_buffer.remove(0, nl + 1);
        if (const QLatin1String pre("INFO zirah-finger:"); line.startsWith(pre)) {
            m_fingerToken = line.mid(pre.size()).trimmed();
            setFinger(QStringLiteral("waiting"));
        } else if (const QLatin1String off("INFO zirah-finger-off:"); line.startsWith(off)) {
            m_fingerToken.clear();
            setFinger({}, 0, line.mid(off.size()).trimmed());
        } else if (line.startsWith(QLatin1String("PROMPT "))) {
            if (!m_typed.isEmpty()) {
                QByteArray t = m_typed;
                m_typed.fill('\0');
                m_typed.clear();
                m_lastWasFinger = false;
                setState(QStringLiteral("busy"));
                m_helper->write(t + '\n');
                t.fill('\0');
            } else if (m_finger == QLatin1String("matched") && !passwordOnly()) {
                m_lastWasFinger = true;
                m_then = Then::Unlock;
                m_keyringToo = false;
                setState(QStringLiteral("busy"));
                m_helper->write("\n");
            } else {
                m_promptPending = true;
                if (m_state != QLatin1String("error")) setState(QStringLiteral("ready"));
            }
        } else if (line == QLatin1String("DONE OK")) {
            m_helper->disconnect(this);
            if (auto done = std::exchange(m_remoteDone, nullptr)) {
                // Zirah Remote's: given back only when the shell says go (remoteGo)
                m_remoteHeld = true;
                done(true);
                return;
            }
            proved();
            return;
        } else if (line.startsWith(QLatin1String("DONE"))) {
            m_helper->disconnect(this);
            if (auto done = std::exchange(m_remoteDone, nullptr)) {
                forgetRemote();
                done(false);
            }
            wipe(m_kept);
            m_then = Then::Unlock;
            m_keyringToo = false;
            if (m_lendBusy) {
                m_lendBusy = false;
                lendMaybeChanged();
            }
            setState(QStringLiteral("error"), m_lastWasFinger ? tr("Not a match. Try again, or type your password.")
                                              : lendMode() == QLatin1String("borrower") ? tr("That isn’t the PIN. Try again.")
                                                                                        : tr("That password isn’t right. Try again."));
            m_lastWasFinger = false;
            m_again.start();
        }
    }
}

void LockScreen::fingerState(const QString &token, const QString &state, const QString &json)
{
    if (token.isEmpty() || token != m_fingerToken) return;
    const QJsonObject o = QJsonDocument::fromJson(json.toUtf8()).object();
    if (state == QLatin1String("stopped")) { setFinger({}); return; }
    setFinger(state, o.value(QLatin1String("tries")).toInt(), state == QLatin1String("password") ? o.value(QLatin1String("reason")).toString() : QString());
    // A match: answer the waiting prompt with nothing; PAM's step then asks
    // the broker itself whether it was a match. (Not while it's lent: the
    // password unlocks the keyring again, a finger can't)
    if (state == QLatin1String("matched") && m_promptPending && m_helper && !passwordOnly()) {
        m_promptPending = false;
        m_lastWasFinger = true;
        m_then = Then::Unlock;
        m_keyringToo = false;
        setState(QStringLiteral("busy"));
        m_helper->write("\n");
    }
}

void LockScreen::submit(const QString &password, bool thenLend)
{
    if (m_demo || password.isEmpty() || m_state == QLatin1String("busy") || m_state == QLatin1String("unlocking")) return;
    // The owner's lock while it's lent only takes it back (takeBack), and the
    // borrower's time's-up face opens nothing of the borrower's
    const QString mode = lendMode();
    if (mode == QLatin1String("takeback") || mode == QLatin1String("timeup") || mode == QLatin1String("switching")) return;
    QByteArray pw = password.toUtf8();
    if (pw.contains('\n')) { wipe(pw); return; }
    const LendInfo *lend = LendInfo::instance();
    sendPassword(pw, thenLend && canLend() && !(lend && lend->active()) ? Then::Lend : Then::Unlock);
    wipe(pw);
}

bool LockScreen::tryForRemote(const QByteArray &password, std::function<void(bool)> answered)
{
    if (m_demo || m_remoteDone || m_remoteHeld || m_remoteStill || m_givenBack || password.isEmpty() || password.contains('\n'))
        return false;
    if (m_state == QLatin1String("busy") || m_state == QLatin1String("unlocking")) return false;
    // Lent (src/lend/CONTRACT.md): its own rules, not this
    if (!lendMode().isEmpty()) return false;
    sendPassword(password, Then::Unlock);
    // (after: a helper started by it answers the try before)
    m_remoteDone = std::move(answered);
    return true;
}

void LockScreen::forgetRemote()
{
    wipe(m_kept);
    wipe(m_typed);
    m_then = Then::Unlock;
    m_keyringToo = false;
}

void LockScreen::remoteGo(bool go, std::function<bool()> stillWanted, std::function<void(bool)> given)
{
    if (!m_remoteHeld) return;
    m_remoteHeld = false;
    if (!go) {
        qInfo("zirah-lock: Zirah Remote's try isn't wanted any more; nothing was unlocked");
        forgetRemote();
        setState(QStringLiteral("ready"));
        startHelper();
        return;
    }
    m_remoteStill = std::move(stillWanted);
    m_remoteGiven = std::move(given);
    proved();
}

// One try of the PAM conversation with this password, and what follows its yes
void LockScreen::sendPassword(const QByteArray &given, Then then)
{
    m_again.stop();
    m_then = then;
    // Kept for what it opens next: zirah-lendd's own check, the keyring
    m_keyringToo = then == Then::TakeBack || keyringAfter();
    wipe(m_kept);
    if (m_keyringToo || then == Then::TakeBack) m_kept = QByteArray(given.constData(), given.size());
    if (m_promptPending && m_helper) {
        m_promptPending = false;
        m_lastWasFinger = false;
        setState(QStringLiteral("busy"));
        m_helper->write(given);
        m_helper->write("\n", 1);
        return;
    }
    // Not asked yet (the helper is starting): it goes in when asked
    wipe(m_typed);
    m_typed = QByteArray(given.constData(), given.size());
    setState(QStringLiteral("busy"));
    if (!m_helper || m_helper->state() == QProcess::NotRunning) startHelper();
}

void LockScreen::restart() { QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("reboot"), QStringLiteral("--no-wall")}); }
void LockScreen::shutDown() { QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("poweroff"), QStringLiteral("--no-wall")}); }

void LockScreen::tick()
{
    const QDateTime now = QDateTime::currentDateTime();
    // As the top bar writes it: Control Panel › Language & Region (24-hour clock,
    // formats), with the names and digits the person reads (src/language)
    const QString t = clockText(now);
    const QString d = zirah::language::date(now, QStringLiteral("dddd, d MMMM"), shellPrefs().value(QLatin1String("region.formats")).toString());
    if (t != m_timeText || d != m_dateText) { m_timeText = t; m_dateText = d; emit clockChanged(); }
}

void LockScreen::refreshFacts()
{
    if (m_demo) return;
    QVariantMap net{{"up", false}, {"type", "none"}};
    const QDir ifs(QStringLiteral("/sys/class/net"));
    for (const QString &name : ifs.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (name == QLatin1String("lo")) continue;
        if (readFile(ifs.filePath(name + QStringLiteral("/operstate"))) == QLatin1String("up")) {
            net["up"] = true;
            net["type"] = QFileInfo::exists(ifs.filePath(name + QStringLiteral("/wireless"))) ? "wifi" : "wired";
            break;
        }
    }
    QVariantMap bat{{"present", false}};
    const QDir ps(QStringLiteral("/sys/class/power_supply"));
    for (const QString &name : ps.entryList({QStringLiteral("BAT*")}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        bat["present"] = true;
        bat["percent"] = readFile(ps.filePath(name + QStringLiteral("/capacity"))).toInt();
        const QString st = readFile(ps.filePath(name + QStringLiteral("/status")));
        bat["charging"] = (st == QLatin1String("Charging") || st == QLatin1String("Full"));
        break;
    }
    // Only how many notifications came, never what they say (the shell's list)
    int unread = 0;
    QFile f(QDir::homePath() + QStringLiteral("/.local/state/zirah/notifications.json"));
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        const QJsonArray items = doc.isArray() ? doc.array() : doc.object().value(QLatin1String("items")).toArray();
        for (const QJsonValue &v : items)
            if (!v.toObject().value(QLatin1String("read")).toBool()) ++unread;
    }
    if (net != m_network || bat != m_battery || unread != m_notifications) {
        m_network = net;
        m_battery = bat;
        m_notifications = unread;
        emit factsChanged();
    }
    // Phone link's counts: only how many from each phone (Zirah Phone lets
    // the lock screen ask for nothing else), nothing when it isn't there
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Phone"), QStringLiteral("/org/zirah/Phone"),
                                                    QStringLiteral("org.zirah.Phone1"), QStringLiteral("Call"));
    m << QStringLiteral("LockCounts") << QStringLiteral("[]");
    m.setAutoStartService(false);   // never start the phone service for someone without a phone
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, 2000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QString> r = *w;
        QVariantList counts;
        if (!r.isError())
            for (const QJsonValue &v : QJsonDocument::fromJson(r.value().toUtf8()).array()) {
                const QJsonObject o = v.toObject();
                if (o.value(QLatin1String("count")).toInt() > 0)
                    counts << QVariantMap{{"phone", o.value(QLatin1String("phone")).toString().left(40)}, {"count", o.value(QLatin1String("count")).toInt()}};
            }
        if (counts != m_phoneCounts) { m_phoneCounts = counts; emit factsChanged(); }
    });
}

QString LockScreen::keyboardLayout() const
{
    for (const QString &line : readFile(QStringLiteral("/etc/zirah/wayfire.ini")).split(u'\n'))
        if (line.trimmed().startsWith(QLatin1String("xkb_layout"))) return line.section(u'=', 1).trimmed().section(u',', 0, 0).toUpper();
    return QStringLiteral("US");
}

QString LockScreen::version() const
{
    for (const QString &line : readFile(QStringLiteral("/usr/lib/os-release")).split(u'\n'))
        if (line.startsWith(QLatin1String("PRETTY_NAME="))) return line.mid(12).remove(u'"');
    return QStringLiteral("Zirah");
}

void LockScreen::demo(const QString &kind)
{
    // Snapshots: the board's people and states, nothing real
    m_demo = true;
    m_demoKind = kind;
    m_fullName = QStringLiteral("Alex Morgan");
    m_user = QStringLiteral("alex");
    m_picture.clear();
    m_network = {{"up", true}, {"type", "wifi"}};
    m_battery = {{"present", true}, {"percent", 64}, {"charging", false}};
    m_notifications = 3;
    m_phoneCounts = {QVariantMap{{"phone", QStringLiteral("Alex’s phone")}, {"count", 2}}};
    m_state = QStringLiteral("ready");
    // Lend it safely's faces (with ZIRAH_LEND_SAMPLE): the owner Sam, or the borrower Alex
    if (kind.startsWith(QLatin1String("lend"))) {
        m_fullName = kind == QLatin1String("lend-borrower") ? QStringLiteral("Alex") : QStringLiteral("Sam Lee");
        m_user = kind == QLatin1String("lend-borrower") ? QStringLiteral("zlent0") : QStringLiteral("sam");
        m_notifications = 0;
        m_phoneCounts.clear();
        m_things = {{"count", 3}, {"bytes", 24000000}, {"size", QLocale().formattedDataSize(24000000, 0, QLocale::DataSizeSIFormat)}};
        // The owner's switching face (lend-switching), and the switch that
        // didn't come through (lend-failed)
        if (kind == QLatin1String("lend-switching")) {
            m_switch = Switch::Starting;
        } else if (kind == QLatin1String("lend-failed")) {
            m_switch = Switch::Failed;
        }
        m_lastLendMode = lendMode();
        setFinger({});
        emit lendChanged();
    } else if (kind == QLatin1String("missed")) setFinger(QStringLiteral("missed"), 1);
    else if (kind == QLatin1String("restart")) setFinger({}, 0, QStringLiteral("restart"));
    else if (kind == QLatin1String("misses")) setFinger({}, 0, QStringLiteral("misses"));
    else if (kind == QLatin1String("password")) setFinger({});
    else setFinger(QStringLiteral("waiting"));
    emit factsChanged();
    emit stateChanged();
}

// The lock screen's own on-screen keyboard is a later piece (the shell's is
// a layer-shell surface, which never shows above a session lock): the button
// appears when the person turned the keyboard on and that program exists

bool LockScreen::keyboardButton() const
{
    QFile f(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/zirah/shell.json"));
    if (!f.open(QIODevice::ReadOnly)) return false;
    return QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("prefs")).toObject().value(QLatin1String("a11y.osk")).toBool();
}

// (the keyboard is the lock screen's own, in Main.qml)
void LockScreen::showKeyboard() {}

// Fcitx's profile: the ways in their order, and the one new windows start with
// (Language & Region › Typing writes both); only keyboard layouts, since the
// lock screen types without Fcitx
QStringList LockScreen::keyboardWays() const
{
    QFile f(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/fcitx5/profile"));
    QStringList ways;
    QString first;
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        bool inItem = false, inGroup = false;
        for (const QString &raw : QString::fromUtf8(f.readAll()).split(u'\n')) {
            const QString line = raw.trimmed();
            if (line.startsWith(u'[')) {
                inItem = line.startsWith(QLatin1String("[Groups/0/Items/"));
                inGroup = line == QLatin1String("[Groups/0]");
                continue;
            }
            const QString key = line.section(u'=', 0, 0).trimmed(), value = line.section(u'=', 1).trimmed();
            if (inItem && key == QLatin1String("Name") && value.startsWith(QLatin1String("keyboard-")) && !ways.contains(value)) ways << value;
            if (inGroup && key == QLatin1String("DefaultIM")) first = value;
        }
    }
    if (ways.contains(first)) ways.move(ways.indexOf(first), 0);
    if (ways.isEmpty()) ways << QStringLiteral("keyboard-us");
    return ways;
}

// ---- Lend it safely (src/lend/CONTRACT.md) ------------------------------------------------

bool LockScreen::borrowerAccount() const
{
    const uid_t uid = ::getuid();
    return uid >= kLentFirst && uid <= kLentLast;
}

QString LockScreen::lendMode() const
{
    const LendInfo *lend = LendInfo::instance();
    if (!lend) return {};
    // The owner's take-back on its way: its face stays until the session is back
    if (m_lendBusy) return QStringLiteral("takeback");
    // The owner's lock while it switches to the borrower: no password
    if (m_switch == Switch::Starting) return QStringLiteral("switching");
    const QString s = lend->state();
    if (lend->borrower()) {
        if (s == QLatin1String("timeup") || s == QLatin1String("handing")) return QStringLiteral("timeup");
        if (s == QLatin1String("lent") || s == QLatin1String("restarted")) return QStringLiteral("borrower");
        return {};
    }
    if (lend->owner() && (s == QLatin1String("lent") || s == QLatin1String("handing") || s == QLatin1String("timeup")))
        return QStringLiteral("takeback");
    return {};
}

// The owner's own wallpaper, from their home (which a borrower can't read): the
// sign that this is the owner's own lock, not a copy drawn on the borrower's
// screen. A picture of theirs only; Zirah's own wallpapers anyone can draw.
QString LockScreen::findOwnPicture() const
{
    const QString home = QDir::homePath();
    const QString homeReal = QFileInfo(home).canonicalFilePath();
    if (homeReal.isEmpty() || homeReal == QLatin1String("/")) return {};
    static const QStringList kinds{QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png"), QStringLiteral("webp")};
    auto ours = [&](const QString &path) {
        const QFileInfo fi(path);
        const QString real = fi.canonicalFilePath();
        return !real.isEmpty() && real.startsWith(homeReal + u'/') && QFileInfo(real).isFile() && fi.isReadable()
               && kinds.contains(fi.suffix().toLower()) && fi.size() < 64LL * 1024 * 1024;
    };
    // The one on their desktop now (shell.json: wallpapers[theme], when it's a picture of theirs)
    QFile f(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/zirah/shell.json"));
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(f.read(1024 * 1024)).object();
        const QString theme = o.value(QLatin1String("theme")).toString(QStringLiteral("Frosted"));
        const QString now = o.value(QLatin1String("wallpapers")).toObject().value(theme).toString();
        if (now.startsWith(u'/') && ours(now)) return QUrl::fromLocalFile(QFileInfo(now).canonicalFilePath()).toString();
    }
    // Else the newest of their own wallpapers (~/.local/share/zirah/wallpapers)
    const QDir dir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/wallpapers"));
    for (const QFileInfo &fi : dir.entryInfoList(QDir::Files | QDir::Readable, QDir::Time))
        if (ours(fi.absoluteFilePath())) return QUrl::fromLocalFile(fi.canonicalFilePath()).toString();
    return {};
}

void LockScreen::lendMaybeChanged()
{
    const QString mode = lendMode();
    if (mode == m_lastLendMode) return;
    m_lastLendMode = mode;
    if (mode == QLatin1String("takeback") && !borrowerAccount()) m_ownPicture = findOwnPicture();
    if (mode == QLatin1String("timeup")) {
        countThings();
        m_thingsTimer.start();
    } else {
        m_thingsTimer.stop();
    }
    emit lendChanged();
}

// No finger while it's lent: the owner's password opens the keyring again, and
// a borrower's account has no fingers
bool LockScreen::passwordOnly() const { return !lendMode().isEmpty() || keyringAfter(); }

// Taken back elsewhere (the borrower's side, a hand-over that came too late):
// the keyring is still locked, so the owner's unlock opens it too
bool LockScreen::keyringAfter() const
{
    const LendInfo *lend = LendInfo::instance();
    if (!lend || !lend->owner() || borrowerAccount()) return false;
    // (or the switch to the borrower didn't come through: the shell had locked it)
    return lend->state() == QLatin1String("back") || m_switch == Switch::Failed;
}

bool LockScreen::canLend() const
{
    if (m_demo) return true;
    const uid_t uid = ::getuid();
    if (uid < 1000 || uid >= 60000 || borrowerAccount()) return false;
    // Trying Zirah from the install stick: nobody to lend it to but the guest itself
    if (m_user == QLatin1String("zirah-guest") || ::access("/run/zirah/guest", F_OK) == 0) return false;
    return QFileInfo::exists(QStringLiteral("/usr/libexec/zirah/zirah-lendd"));
}

QString LockScreen::clockAt(qint64 secs) const
{
    if (secs <= 0) return {};
    return clockText(QDateTime::fromSecsSinceEpoch(secs));
}

QString LockScreen::pictureOf(const QString &user) const
{
    static const QRegularExpression name(QStringLiteral("^[a-z_][a-z0-9_.-]{0,31}$"));
    if (!name.match(user).hasMatch()) return {};
    const QString pic = QStringLiteral("/var/lib/zirah/users/%1.png").arg(user);
    return QFileInfo::exists(pic) ? QUrl::fromLocalFile(pic).toString() : QString();
}

void LockScreen::lendStatus()
{
    lendMaybeChanged();
    LendInfo *lend = LendInfo::instance();
    if (!lend) return;
    const QString was = m_lastLendState, s = lend->state();
    m_lastLendState = s;
    if (m_demo || !m_begun || m_givenBack) return;
    const bool lentAgain = s == QLatin1String("lent") || s == QLatin1String("restarted");
    const bool pin = lend->status().value(QStringLiteral("pin")).toBool();
    // The owner's switch: zirah-lendd's "switching" flag is up from the call
    // until the borrower's desktop is in front (the face goes), or the switch
    // failed: back to "ready" (It wasn't lent, and the normal unlock)
    if (!borrowerAccount() && lend->owner()) {
        if (lend->switching()) setSwitch(Switch::Starting);
        else if (m_switch == Switch::Starting && s == QLatin1String("ready")) setSwitch(Switch::Failed);
        else if (m_switch == Switch::Starting) setSwitch(Switch::None);
        else if (m_switch == Switch::Failed && s != QLatin1String("ready")) setSwitch(Switch::None);
    } else if (m_switch != Switch::None) {
        setSwitch(Switch::None);
    }
    // The borrower's time's-up face, and the owner gave more time on their own
    // lock: zirah-lendd unlocks the borrower's session in logind too, but this
    // lock doesn't follow logind, so this is the one way it opens. (Not when
    // the borrower had locked it themselves with their PIN: then their PIN
    // face comes back.)
    if (borrowerAccount() && lend->borrower() && lentAgain && (was == QLatin1String("timeup") || was == QLatin1String("handing"))
        && !(m_borrowerLocked && pin)) {
        qInfo("zirah-lock: more time for the borrower: their desktop opens again");
        giveSessionBack();
        return;
    }
    if (borrowerAccount() && lendMode() == QLatin1String("borrower")) m_borrowerLocked = true;
    // A borrower without a PIN has nothing of theirs to lock while it's lent
    if (borrowerAccount() && lend->borrower() && !pin && lentAgain) {
        qInfo("zirah-lock: a borrower without a PIN: nothing to lock");
        giveSessionBack();
        return;
    }
}

void LockScreen::takeBack(const QString &password)
{
    if (m_demo || password.isEmpty() || m_state == QLatin1String("busy") || m_state == QLatin1String("unlocking") || !m_lendCall.isEmpty()) return;
    // The owner's own lock only: the owner's password is never typed on the
    // borrower's screen (a borrower's app could draw a copy of it)
    if (!LendInfo::instance() || lendMode() != QLatin1String("takeback") || borrowerAccount()) return;
    QByteArray pw = password.toUtf8();
    if (pw.contains('\n')) { wipe(pw); return; }
    // The owner's lock: PAM first, as for any unlock (proved() goes on)
    m_lendBusy = true;
    lendMaybeChanged();
    sendPassword(pw, Then::TakeBack);
    wipe(pw);
}

void LockScreen::moreTime(const QString &password, qint64 until)
{
    if (m_demo || password.isEmpty() || until < 0 || m_state == QLatin1String("busy") || m_state == QLatin1String("unlocking") || !m_lendCall.isEmpty()) return;
    LendInfo *lend = LendInfo::instance();
    if (!lend || lendMode() != QLatin1String("takeback") || borrowerAccount()) return;
    // zirah-lendd checks the owner's password itself
    m_lendCall = QStringLiteral("moretime");
    setState(QStringLiteral("busy"));
    lend->moreTime(password, until);
}

// PAM said yes
void LockScreen::proved()
{
    switch (m_then) {
    case Then::Unlock:
    case Then::Lend:
        // It was lent while PAM checked: the owner's lock then only takes it
        // back, and the time's-up face opens nothing
        if (!lendMode().isEmpty() && lendMode() != QLatin1String("borrower")) {
            m_remoteStill = nullptr;
            if (auto given = std::exchange(m_remoteGiven, nullptr)) given(false);
            wipe(m_kept);
            setState(QStringLiteral("ready"));
            startHelper();
            return;
        }
        m_thenLend = m_then == Then::Lend;
        if (m_keyringToo) openKeyringThenGiveBack();
        else giveSessionBack();
        return;
    case Then::TakeBack: {
        // Then zirah-lendd, which checks the password again (password only) and ends the lending
        LendInfo *lend = LendInfo::instance();
        if (!lend) { lendAnswered(false, {}); return; }
        m_newHelper = true;
        m_lendCall = QStringLiteral("takeback");
        setState(QStringLiteral("busy"));
        QString pw = QString::fromUtf8(m_kept);
        lend->takeBack(pw);
        wipe(pw);
        return;
    }
    }
}

void LockScreen::lendAnswered(bool ok, const QString &why)
{
    if (m_lendCall.isEmpty()) return;   // nothing this lock asked
    const QString call = m_lendCall;
    m_lendCall.clear();
    if (!ok) {
        wipe(m_kept);
        if (m_lendBusy) {
            m_lendBusy = false;
            lendMaybeChanged();
        }
        // zirah-lendd's refusal in the client's words ("That isn’t Sam’s
        // password.", "Too many wrong tries…"); none when it was cancelled
        if (why.isEmpty()) setState(QStringLiteral("ready"));
        else setState(QStringLiteral("error"), why);
        // PAM's conversation ended with its yes: a new one for the next try
        if (m_newHelper) {
            m_newHelper = false;
            m_again.start();
        }
        return;
    }
    if (call == QLatin1String("takeback")) {
        // The keyring with the same password, then the session
        if (m_lendBusy && m_then == Then::TakeBack) {
            m_newHelper = false;
            openKeyringThenGiveBack();
            return;
        }
        setState(QStringLiteral("ready"));
        return;
    }
    // More time: zirah-lendd goes back to the borrower's desktop by itself; the
    // owner's lock stays as it is, and the borrower's opens when the state goes
    // back to "lent" (lendStatus: one way only)
    setState(QStringLiteral("ready"));
}

// The borrower's time's-up face: "Give it back" ("back") or "Ask Sam for more
// time" ("time"). zirah-lendd switches to the owner's own lock, which opens on
// that choice; the owner's password goes there, never here.
void LockScreen::giveBack(const QString &want)
{
    if (m_demo || m_state == QLatin1String("busy") || m_state == QLatin1String("unlocking") || !m_lendCall.isEmpty()) return;
    LendInfo *lend = LendInfo::instance();
    if (!lend || lendMode() != QLatin1String("timeup") || !borrowerAccount()) return;
    m_lendCall = QStringLiteral("giveback");
    setState(QStringLiteral("busy"));
    lend->giveBack(want == QLatin1String("time") ? QStringLiteral("time") : QStringLiteral("back"));
    readySoon(m_lendCall);
}

// The owner's own lock, once it was given back or the time's up: "Back to
// Alex’s desktop" (no password: it only goes back to the borrower, as it was)
void LockScreen::resume()
{
    if (m_demo || m_state == QLatin1String("busy") || m_state == QLatin1String("unlocking") || !m_lendCall.isEmpty() || m_lendBusy) return;
    LendInfo *lend = LendInfo::instance();
    if (!lend || lendMode() != QLatin1String("takeback") || borrowerAccount()) return;
    if (lend->state() != QLatin1String("handing") && lend->state() != QLatin1String("timeup") && lend->state() != QLatin1String("lent")) return;
    m_lendCall = QStringLiteral("resume");
    setState(QStringLiteral("busy"));
    lend->resume();
    readySoon(m_lendCall);
}

// GiveBack and Resume answer nothing when they worked (the screen switches to
// the other desktop): this face is ready again soon, for when it comes back
void LockScreen::readySoon(const QString &call)
{
    QTimer::singleShot(4000, this, [this, call] {
        if (m_lendCall != call) return;
        m_lendCall.clear();
        if (m_state == QLatin1String("busy")) setState(QStringLiteral("ready"));
    });
}

// zirah-keyring --unlock reads the password from its standard input, here a
// pipe holding it (never argv), and hands it over the keyring's control socket
// as the person (src/keyring/FORMAT.md, "Login hand-off"): LockAll is undone.
// The session goes back once it answered, or after 10 s whatever it said.
void LockScreen::openKeyringThenGiveBack()
{
    setState(QStringLiteral("unlocking"));
    pid_t pid = -1;
    int ends[2];
    if (!m_kept.isEmpty() && ::pipe2(ends, O_CLOEXEC) == 0) {
        // (far less than a pipe holds: no reader is needed while writing)
        const auto writeAll = [fd = ends[1]](const char *p, size_t left) {
            while (left > 0) {
                const ssize_t n = ::write(fd, p, left);
                if (n < 0 && errno == EINTR) continue;
                if (n <= 0) return false;
                p += n;
                left -= size_t(n);
            }
            return true;
        };
        const bool written = writeAll(m_kept.constData(), size_t(m_kept.size())) && writeAll("\n", 1);
        ::close(ends[1]);
        if (written) {
            posix_spawn_file_actions_t fa;
            posix_spawn_file_actions_init(&fa);
            posix_spawn_file_actions_adddup2(&fa, ends[0], 0);
            posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
            char arg0[] = "zirah-keyring", arg1[] = "--unlock";
            char *argv[] = {arg0, arg1, nullptr};
            if (::posix_spawn(&pid, kKeyring, &fa, nullptr, argv, environ) != 0) pid = -1;
            posix_spawn_file_actions_destroy(&fa);
        }
        ::close(ends[0]);
    }
    wipe(m_kept);
    if (pid <= 0) {
        qWarning("zirah-lock: the keyring couldn't be asked to open");
        giveSessionBack();
        return;
    }
    auto *poll = new QTimer(this);
    auto ticks = std::make_shared<int>(0);
    poll->setInterval(100);
    connect(poll, &QTimer::timeout, this, [this, poll, pid, ticks] {
        int status = 0;
        const pid_t r = ::waitpid(pid, &status, WNOHANG);
        if (r == 0 && ++*ticks < 100) return;
        poll->stop();
        poll->deleteLater();
        if (r == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0) qInfo("zirah-lock: the keyring is open again");
        else qWarning("zirah-lock: the keyring didn't open (%s)", r == 0 ? "no answer in 10 s" : "refused");
        giveSessionBack();
    });
    poll->start();
}

void LockScreen::giveSessionBack()
{
    if (m_givenBack) return;
    // Zirah Remote's: only while the shell that asked is still there (if it
    // went, its screens may be uncovered by now)
    if (auto still = std::exchange(m_remoteStill, nullptr)) {
        auto given = std::exchange(m_remoteGiven, nullptr);
        if (!still()) {
            qWarning("zirah-lock: the shell went before the session was given back for Zirah Remote; it stays locked");
            forgetRemote();
            setState(QStringLiteral("ready"));
            startHelper();
            if (given) given(false);
            return;
        }
        if (given) given(true);
    }
    m_givenBack = true;
    wipe(m_kept);
    wipe(m_typed);
    qInfo("zirah-lock: the person is back");
    setState(QStringLiteral("unlocking"));
    if (m_helper) m_helper->disconnect(this);
    emit unlocked();
    if (onUnlocked) QMetaObject::invokeMethod(this, [this] { onUnlocked(); }, Qt::QueuedConnection);
    else qWarning("zirah-lock: nothing to give the session back to");
}

void LockScreen::afterUnlock()
{
    // "Lend this computer" on the lock: the shell opens its Lend sheet
    if (m_thenLend) QProcess::startDetached(QStringLiteral("zirah-shell"), {QStringLiteral("--lend")});
}

// What the borrower saved, for "Alex's things are kept · 3 items · 24 MB": the
// files in their own space (their home), not hidden ones, not what's mounted
// in it (the owner's folder to look at); zirah-lendd's count when it gives one
void LockScreen::countThings()
{
    if (m_demo) return;
    const LendInfo *lend = LendInfo::instance();
    QVariantMap next;
    const QVariantMap given = lend ? lend->status().value(QStringLiteral("things")).toMap() : QVariantMap();
    qint64 count = 0, bytes = 0;
    if (given.contains(QStringLiteral("files"))) {
        count = given.value(QStringLiteral("files")).toLongLong();
        bytes = given.value(QStringLiteral("bytes")).toLongLong();
    } else {
        const QByteArray home = QFile::encodeName(QDir::homePath());
        struct stat top {};
        if (::lstat(home.constData(), &top) == 0 && S_ISDIR(top.st_mode)) {
            QList<QByteArray> folders{home};
            int looked = 0;
            while (!folders.isEmpty() && looked < 50000) {
                const QByteArray dir = folders.takeLast();
                const QStringList names = QDir(QFile::decodeName(dir)).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
                for (const QString &n : names) {
                    if (n.startsWith(u'.') || ++looked >= 50000) continue;
                    const QByteArray path = dir + '/' + QFile::encodeName(n);
                    struct stat st {};
                    if (::lstat(path.constData(), &st) != 0 || st.st_dev != top.st_dev) continue;
                    if (S_ISDIR(st.st_mode)) folders << path;
                    else if (S_ISREG(st.st_mode)) {
                        ++count;
                        bytes += st.st_size;
                    }
                }
            }
        }
    }
    next.insert(QStringLiteral("count"), count);
    next.insert(QStringLiteral("bytes"), bytes);
    next.insert(QStringLiteral("size"), QLocale().formattedDataSize(bytes, 0, QLocale::DataSizeSIFormat));
    if (next == m_things) return;
    m_things = next;
    emit lendChanged();
}
