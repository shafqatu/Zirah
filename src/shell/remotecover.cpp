#include "remotecover.h"
#include "remotecoverrules.h"
#include "remotedesktop.h"
#include "language.h"
#include "lendinfo.h"
#include "lockscreen.h"
#include "shell.h"
#include "trust.hpp"
#include "wayfire.h"

#include <QDateTime>
#include <QJsonArray>
#include <QPointer>
#include <QProcess>
#include <QQmlEngine>
#include <QSocketNotifier>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <memory>

namespace {
RemoteCover *s_instance = nullptr;
// The password check: PAM for this account only, as for signing in (remotedesktop.cpp)
const QString kCheck = QStringLiteral("/usr/libexec/zirah/zirah-remote-desktop-check");
constexpr int kShownMs = 5000;            // the most the cover's first frames are waited for
constexpr int kAnswerMs = 15000;          // the lock screen's PAM
constexpr int kUnlockedMs = 15000;        // the compositor saying it's unlocked, once it was given back
constexpr int kRelockEveryMs = 10000;     // the lock asked for again, while it doesn't come
constexpr int kLockWatchMs = 1000;        // while someone's in covered: how often the lock is looked at
constexpr int kMostTyped = 256;
const QString kLocked = QStringLiteral("locked");
const QString kNoCover = QStringLiteral("no-cover");

void wipe(QByteArray &b)
{
    b.fill('\0');
    b.clear();
}

void wipe(QString &s)
{
    s.fill(QChar(u'\0'));
    s.clear();
}

QStringList namesOf(const QJsonArray &a)
{
    QStringList out;
    for (const QJsonValue &v : a) out << v.toString();
    return out;
}

// A Unix socket connected to path, made while this process holds the
// shell's group, so the other end knows it's the protected shell's own
// (trust.hpp, peer_held_group): never without it. Not waiting: -1 if the
// other end isn't taking connections now
int connectHolding(const QByteArray &path, int type)
{
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.isEmpty() || size_t(path.size()) >= sizeof addr.sun_path) return -1;
    std::memcpy(addr.sun_path, path.constData(), size_t(path.size()));
    if (!zirah_trust::hold_group(zirah_trust::protected_program::shell, true)) return -1;
    const int fd = ::socket(AF_UNIX, type | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    const bool ok = fd >= 0 && ::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) == 0;
    if (!zirah_trust::hold_group(zirah_trust::protected_program::shell, false)) {
        qCritical("zirah-shell: couldn't give the group back after connecting");
        ::_exit(1);
    }
    if (!ok) {
        if (fd >= 0) ::close(fd);
        return -1;
    }
    return fd;
}

// The lock screen's door for this (src/lock/remoteunlock.h): its socket, and
// only if the protected lock screen made it while holding its group. -1: none
int lockDoor()
{
    const QByteArray runtime = qgetenv("XDG_RUNTIME_DIR");
    if (runtime.isEmpty()) return -1;
    const int fd = connectHolding(runtime + "/zirah-lock-remote.sock", SOCK_SEQPACKET);
    if (fd >= 0 && !zirah_trust::peer_held_group(fd, zirah_trust::protected_program::lock)) {
        qWarning("zirah-shell: covered screen: what listens at the lock screen's door isn't the protected lock screen");
        ::close(fd);
        return -1;
    }
    return fd;
}
}   // namespace

RemoteCover::RemoteCover(QObject *parent) : QObject(parent), m_ipc(new WayfireIpc(this))
{
    s_instance = this;
    // The covered screen's methods take a connection made while holding the
    // group (src/capture/ipc-server.cpp)
    m_ipc->setConnector([](const QByteArray &path) { return connectHolding(path, SOCK_STREAM); });
    m_shownWait.setSingleShot(true);
    m_shownWait.setInterval(kShownMs);
    m_lockWait.setInterval(250);
    connect(&m_lockWait, &QTimer::timeout, this, &RemoteCover::lockWaitTick);
    m_lockWatch.setInterval(kLockWatchMs);
    connect(&m_lockWatch, &QTimer::timeout, this, &RemoteCover::lockWatchTick);
    m_fitWait.setSingleShot(true);
    connect(&m_fitWait, &QTimer::timeout, this, &RemoteCover::applyFits);
    m_clock.start();
    m_doorWait.setSingleShot(true);
    connect(&m_doorWait, &QTimer::timeout, this, [this] {
        // (no answer from the lock screen: nothing was given back, and with
        // the door closed nothing will be)
        if (m_doorStage == Door::Asked) {
            qWarning("zirah-shell: covered screen: the lock screen didn't answer");
            const quint64 serial = m_doorFor;
            closeDoor();
            finish(serial, kLocked);
        }
    });
    connect(m_ipc, &WayfireIpc::connectedChanged, this, [this] {
        if (m_ipc->connected()) {
            connected();
            return;
        }
        // The compositor takes the shell for gone: it locks, then uncovers by
        // itself. Whoever is in covered ends now; the cover stays up here
        // until it says it's uncovered
        if (m_covered) coverGone("the connection to the compositor broke");
    });
    connect(m_ipc, &WayfireIpc::event, this, &RemoteCover::onEvent);
}

RemoteCover::~RemoteCover()
{
    wipe(m_typed);
    for (Pending &p : m_pending) wipe(p.password);
    if (m_door >= 0) ::close(m_door);
    if (s_instance == this) s_instance = nullptr;
}

RemoteCover *RemoteCover::instance() { return s_instance; }

RemoteCover *RemoteCover::create(QQmlEngine *engine, QJSEngine *js)
{
    // (made by RemoteDesktop, which owns it)
    if (!s_instance) RemoteDesktop::create(engine, js);
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

QString RemoteCover::sinceText() const
{
    if (!m_since) return {};
    const QVariantMap prefs = ShellController::instance() ? ShellController::instance()->prefs() : QVariantMap();
    const QString formats = prefs.value(QStringLiteral("region.formats")).toString();
    return zirah::language::date(QDateTime::fromSecsSinceEpoch(m_since),
                                 zirah::language::clockFormat(prefs.value(QStringLiteral("clock.hours")).toString(), formats), formats);
}

void RemoteCover::setQuiet(bool on)
{
    if (on == m_quiet) return;
    m_quiet = on;
    emit changed();
}

// ---- the compositor ------------------------------------------------------------

// zirah-capture/cover (src/capture/cover.hpp): its answer, with "error" if it had one
void RemoteCover::ask(const QJsonObject &data, std::function<void(const QJsonObject &)> then)
{
    m_ipc->call(QStringLiteral("zirah-capture/cover"), data, [then = std::move(then)](const QJsonObject &reply) {
        QJsonObject r = reply.value(QLatin1String("result")).toObject();
        if (reply.contains(QLatin1String("error"))) r.insert(QStringLiteral("error"), reply.value(QLatin1String("error")));
        if (then) then(r);
    });
}

void RemoteCover::connected()
{
    // A shell started again while its screen was covered (a crash): the
    // compositor locks it, then uncovers; until then the cover shows here
    ask({}, [this](const QJsonObject &r) {
        if (r.contains(QLatin1String("error"))) {
            qWarning("zirah-shell: covered screen: the compositor can't cover (%s)", qPrintable(r.value(QLatin1String("error")).toString()));
            return;
        }
        read(r);
        if (m_covered && r.value(QLatin1String("orphan")).toBool()) m_lockWait.start();
    });
}

void RemoteCover::read(const QJsonObject &state)
{
    // (a twin went that the compositor didn't take away: the cover stays
    // until the lock is up, its windows or not)
    const bool lockdown = state.value(QLatin1String("lockdown")).toBool();
    const bool covered = state.value(QLatin1String("covered")).toBool() || lockdown;
    if (lockdown && !m_lockWait.isActive()) m_lockWait.start();
    const QStringList real = namesOf(state.value(QLatin1String("real")).toArray());
    QStringList twins;
    QHash<QString, QString> twinOf;
    for (const QJsonValue &v : state.value(QLatin1String("screens")).toArray()) {
        const QJsonObject o = v.toObject();
        twins << o.value(QLatin1String("name")).toString();
        twinOf.insert(o.value(QLatin1String("of")).toString(), o.value(QLatin1String("name")).toString());
    }
    if (covered == m_covered && real == m_real && twins == m_twins) return;
    const bool was = m_covered;
    m_covered = covered;
    m_real = real;
    m_twins = twins;
    m_twinOf = twinOf;
    if (!m_covered) {
        m_views.clear();
        m_showing.clear();
        m_fitted.clear();
        m_fitAt.clear();
        m_scaleAt.clear();
        m_fitWait.stop();
        // Not by the shell's word (behind the lock, by itself): theirs end
        if (was && !m_back && !m_uncovering) coverGone("uncovered by the compositor");
        m_ids.clear();
        m_shownOn.clear();
        m_since = 0;
        m_who.clear();
        clearTyped();
        m_back = false;
        m_relocking = false;
        m_lockWait.stop();
        m_lockWatch.stop();
        // (whoever waited: in turn, once this is done)
        QTimer::singleShot(0, this, &RemoteCover::next);
    }
    // The bar, the dock and the panels: on the twin of the main screen while
    // covered (where they are seen), back on this computer's own after
    if (ShellController *shell = ShellController::instance())
        shell->coverMain(m_covered ? m_twinOf.value(shell->ownMainScreen(), m_twins.value(0)) : QString());
    emit changed();
}

// Whoever is in covered ends, as "relocked" (remotedesktop.cpp)
void RemoteCover::coverGone(const char *why)
{
    if (m_ids.isEmpty()) return;
    qWarning("zirah-shell: covered screen: %s; the covered connections end", why);
    const QStringList ids(m_ids.cbegin(), m_ids.cend());
    m_ids.clear();
    m_lockWatch.stop();
    emit lost(ids);
}

void RemoteCover::onEvent(const QString &name, const QJsonObject &data)
{
    if (name == QLatin1String("zirah-capture/cover-key")) {
        typedKey(data);
    } else if (name == QLatin1String("zirah-capture/cover-changed")) {
        // (a screen plugged in, a twin gone, uncovered by itself)
        ask({}, [this](const QJsonObject &r) {
            if (!r.contains(QLatin1String("error"))) read(r);
        });
    }
}

// ---- letting someone in --------------------------------------------------------

void RemoteCover::admit(const QString &id, const QString &name, QByteArray &password, bool sharedHere, Admitted done)
{
    Pending p{id, name, password, std::move(done), sharedHere, ++m_serial};
    wipe(password);
    m_pending.append(std::move(p));
    next();
}

// The first one waiting, if nothing else is going on
void RemoteCover::next()
{
    // (not while it's being locked again to be uncovered, or uncovered: after)
    if (m_admitting || m_relocking || m_uncovering || m_back || m_pending.isEmpty()) return;
    m_admitting = true;
    ask({}, [this](const QJsonObject &r) { decide(r); });
}

void RemoteCover::decide(const QJsonObject &state)
{
    if (m_pending.isEmpty()) {
        m_admitting = false;
        return;
    }
    const quint64 serial = m_pending.front().serial;
    if (state.contains(QLatin1String("error"))) {
        // The compositor can't say whether anyone is here, or cover: never
        // let in uncovered instead (nor opened for them while it's locked)
        qWarning("zirah-shell: covered screen: the compositor can't cover (%s)", qPrintable(state.value(QLatin1String("error")).toString()));
        finish(serial, zirahLockScreenUp() ? kLocked : kNoCover);
        return;
    }
    read(state);
    const bool locked = state.value(QLatin1String("locked")).toBool();
    m_lockedAtAdmit = locked;
    const LendInfo *lend = LendInfo::instance();
    using zirah::cover::Way;
    switch (zirah::cover::way(lend && lend->active(), m_covered, state.value(QLatin1String("orphan")).toBool(), locked,
                              state.value(QLatin1String("idle")).toInteger(), m_pending.front().sharedHere)) {
    case Way::AsBefore:
        // In use here: as before (Screen shared and Stop in the top bar, nothing covered)
        finish(serial, {});
        return;
    case Way::StaysLocked:
        // Lent (src/lend): its own lock rules
        finish(serial, kLocked);
        return;
    case Way::Share:
        m_pending.front().wantCover = true;
        finish(serial, {});
        return;
    case Way::ShareUnlock:
        m_pending.front().wantCover = true;
        unlockThen();
        return;
    case Way::Cover:
        m_pending.front().wantCover = true;
        coverNow();
        return;
    }
}

void RemoteCover::coverNow()
{
    const quint64 serial = m_pending.front().serial;
    ask(QJsonObject{{QStringLiteral("on"), true}}, [this, serial](const QJsonObject &r) {
        if (!stillWanted(serial) && m_pending.value(0).serial != serial) return;
        if (r.contains(QLatin1String("error"))) {
            qWarning("zirah-shell: covered screen: couldn't cover (%s)", qPrintable(r.value(QLatin1String("error")).toString()));
            // Never let in uncovered instead
            finish(serial, m_lockedAtAdmit ? kLocked : kNoCover);
            return;
        }
        read(r);
        const Pending &p = m_pending.front();
        m_who = p.name;
        m_since = QDateTime::currentSecsSinceEpoch();
        emit changed();
        const bool locked = r.value(QLatin1String("locked")).toBool();
        qInfo("zirah-shell: covered screen: covered for %s (%s)", qPrintable(p.name), locked ? "it was locked" : "nobody here for 5 minutes");
        // (Security Center keeps 40 letters, digits and spaces of a line)
        if (log)
            log((locked ? QStringLiteral("Unlocked and covered for %1") : QStringLiteral("Screen covered for %1")).arg(p.name));
        // The cover on every real screen first, then the lock may open; not
        // shown in time: not let in (the screens may show what's under it)
        auto once = std::make_shared<bool>(false);
        auto go = [this, serial, locked, once](bool shownAll) {
            if (*once) return;
            *once = true;
            if (m_shownOnce) m_shownOnce->deleteLater();
            m_shownOnce = nullptr;
            m_shownWait.stop();
            if (m_pending.value(0).serial != serial) return;
            if (!shownAll) {
                qWarning("zirah-shell: covered screen: the cover didn't show on every screen in time");
                finish(serial, locked ? kLocked : kNoCover);
            } else if (locked) {
                unlockThen();
            } else {
                finish(serial, {});
            }
        };
        if (std::all_of(m_real.cbegin(), m_real.cend(), [this](const QString &s) { return m_shownOn.contains(s); })) {
            go(true);
            return;
        }
        if (m_shownOnce) m_shownOnce->deleteLater();
        m_shownOnce = new QObject(this);
        connect(this, &RemoteCover::shown, m_shownOnce, [go] { go(true); });
        connect(&m_shownWait, &QTimer::timeout, m_shownOnce, [go] { go(false); });
        m_shownWait.start();
    });
}

void RemoteCover::screenShown(const QString &name)
{
    if (!m_covered || m_shownOn.contains(name)) return;
    m_shownOn.insert(name);
    if (std::all_of(m_real.cbegin(), m_real.cend(), [this](const QString &s) { return m_shownOn.contains(s); })) emit shown();
}

bool RemoteCover::stillWanted(quint64 serial) const
{
    return !m_pending.isEmpty() && m_pending.front().serial == serial && m_pending.front().done && m_covered && !m_back;
}

void RemoteCover::unlockThen()
{
    if (m_pending.isEmpty()) return;
    const quint64 serial = m_pending.front().serial;
    // The password they signed in with, to the lock screen, which tries it as
    // if typed there: only to the protected one
    const int fd = lockDoor();
    if (fd < 0) {
        qWarning("zirah-shell: covered screen: no lock screen to open");
        finish(serial, kLocked);
        return;
    }
    QByteArray msg = QByteArrayLiteral("unlock ") + m_pending.front().password;
    const bool sent = ::send(fd, msg.constData(), size_t(msg.size()), MSG_NOSIGNAL | MSG_DONTWAIT) == msg.size();
    wipe(msg);
    wipe(m_pending.front().password);
    if (!sent) {
        ::close(fd);
        finish(serial, kLocked);
        return;
    }
    m_door = fd;
    m_doorFor = serial;
    m_doorStage = Door::Asked;
    m_doorNotifier = new QSocketNotifier(qintptr(fd), QSocketNotifier::Read, this);
    connect(m_doorNotifier, &QSocketNotifier::activated, this, [this] {
        char buf[16] = {};
        const ssize_t got = ::recv(m_door, buf, sizeof buf - 1, MSG_DONTWAIT);
        if (got < 0 && (errno == EAGAIN || errno == EINTR)) return;
        doorSaid(got > 0 ? QByteArray(buf, int(got)) : QByteArray());
    });
    m_doorWait.start(kAnswerMs);
}

void RemoteCover::closeDoor()
{
    m_doorWait.stop();
    if (m_doorNotifier) {
        m_doorNotifier->setEnabled(false);
        m_doorNotifier->deleteLater();
        m_doorNotifier = nullptr;
    }
    if (m_door >= 0) ::close(m_door);
    m_door = -1;
    m_doorStage = Door::None;
}

void RemoteCover::doorSaid(const QByteArray &word)
{
    const quint64 serial = m_doorFor;
    if (m_doorStage == Door::Asked) {
        m_doorWait.stop();
        if (word != "ok") {
            qWarning("zirah-shell: covered screen: the lock screen didn't open (%s)", word.isEmpty() ? "it hung up" : word.constData());
            closeDoor();
            finish(serial, kLocked);
            return;
        }
        // PAM said yes: given back only if they're still to be let in, and
        // still covered. Not: the door closes, and nothing is unlocked
        if (!stillWanted(serial)) {
            qInfo("zirah-shell: covered screen: not opening the lock after all");
            closeDoor();
            finish(serial, kLocked);
            return;
        }
        if (::send(m_door, "go", 2, MSG_NOSIGNAL | MSG_DONTWAIT) != 2) {
            closeDoor();
            finish(serial, kLocked);
            return;
        }
        // From here the lock screen has the last word: it says whether it
        // gave the session back (after the keyring, up to 10 s) or the door
        // closes as it ends. Nothing is uncovered meanwhile
        m_doorStage = Door::Going;
        return;
    }
    if (m_doorStage != Door::Going) return;
    closeDoor();
    if (word == "given") {
        waitUnlocked(serial);
        return;
    }
    qWarning("zirah-shell: covered screen: the lock screen didn't give the session back");
    finish(serial, kLocked);
}

// Open when the compositor says so
void RemoteCover::waitUnlocked(quint64 serial)
{
    auto *poll = new QTimer(this);
    auto tries = std::make_shared<int>(0);
    connect(poll, &QTimer::timeout, this, [this, poll, tries, serial] {
        ask({}, [this, poll, tries, serial](const QJsonObject &r) {
            if (!poll->isActive()) return;
            // (no answer: not let in)
            const bool failed = r.contains(QLatin1String("error"));
            const bool locked = r.value(QLatin1String("locked")).toBool();
            if (failed || !locked || ++*tries > kUnlockedMs / 200) {
                poll->stop();
                poll->deleteLater();
                finish(serial, failed || locked ? kLocked : QString());
            }
        });
    });
    poll->start(200);
}

void RemoteCover::finish(quint64 serial, const QString &failure)
{
    if (m_pending.isEmpty() || m_pending.front().serial != serial) return;
    Pending p = m_pending.takeFirst();
    wipe(p.password);
    // Someone here came back meanwhile (the password on the cover): theirs ends too
    QString why = m_back && failure.isEmpty() ? QStringLiteral("back") : failure;
    // To be let in covered, and the cover went meanwhile (behind the lock): not let in
    if (why.isEmpty() && p.wantCover && !m_covered) why = kLocked;
    // Covered and they're in: theirs too, until they leave (not if they went meanwhile)
    const bool covered = why.isEmpty() && m_covered && p.done;
    if (covered) {
        m_ids.insert(p.id);
        applyFits();   // (two in now: their own sizes again)
        if (!m_lockWatch.isActive()) m_lockWatch.start();
    }
    if (p.done) p.done(covered ? m_twins : QStringList(), why);
    m_admitting = false;
    // Covered for them only, and they're not let in: locked again, then uncovered
    if (m_covered && m_ids.isEmpty() && !m_back) {
        relockThenUncover();
        return;
    }
    next();
}

// ---- they leave ----------------------------------------------------------------

QString RemoteCover::left(const QString &id)
{
    for (Pending &p : m_pending)
        if (p.id == id) p.done = nullptr;   // (gone while waiting: not let in)
    m_views.remove(id);
    m_showing.remove(id);
    if (!m_ids.remove(id)) return {};
    if (!m_ids.isEmpty()) {
        applyFits();   // (the one left: theirs again)
        return QStringLiteral("shared");   // others still in, covered
    }
    if (m_back) return QStringLiteral("back");               // (uncovered by check(), unlocked)
    // Someone else being let in meanwhile: covered for them, or (not let
    // in) locked again then, by finish()
    if (m_admitting) return QStringLiteral("shared");
    relockThenUncover();
    return kLocked;
}

void RemoteCover::carry(const QString &from, const QString &to)
{
    // (the same person: their windows' sizes too, until its screen program asks again)
    if (!m_ids.remove(from)) return;
    m_ids.insert(to);
    if (m_views.contains(from)) m_views.insert(to, m_views.take(from));
    if (m_showing.contains(from)) m_showing.insert(to, m_showing.take(from));
}

void RemoteCover::relockThenUncover()
{
    // Locked first: the desktop comes back to these screens only behind the lock
    if (m_relocking) return;
    m_relocking = true;   // (whoever signs in meanwhile waits: next())
    m_lockTries = 0;
    QProcess::startDetached(QStringLiteral("loginctl"), {QStringLiteral("lock-session")});
    m_lockWait.start();
}

void RemoteCover::lockWaitTick()
{
    ask({}, [this](const QJsonObject &r) {
        if (r.contains(QLatin1String("error"))) return;
        read(r);
        if (!m_relocking) {
            // (a shell started again, or a twin went: until the compositor
            // uncovered by itself, or the lock is up)
            if (!m_covered || !(r.value(QLatin1String("orphan")).toBool() || r.value(QLatin1String("lockdown")).toBool()))
                m_lockWait.stop();
            return;
        }
        if (!m_covered) return;   // (uncovered by itself: read() did the rest)
        // The lock up (not only asked for), and no unlock of the lock
        // screen's on its way, nor anyone being let in
        if (r.value(QLatin1String("lockUp")).toBool() && m_door < 0 && !m_admitting) {
            m_lockWait.stop();
            m_relocking = false;
            uncover();
            return;
        }
        // (asked again now and then: a lock that didn't come)
        if (++m_lockTries % (kRelockEveryMs / 250) == 0 && m_door < 0)
            QProcess::startDetached(QStringLiteral("loginctl"), {QStringLiteral("lock-session")});
    });
}

// While someone's in covered, the lock up by itself (nothing typed for its
// lock time, or locked from the menu): their sessions end, as "relocked",
// and it's uncovered behind the lock, as when the last one leaves. The
// compositor keeps the cover up behind a lock; only the shell ends theirs
void RemoteCover::lockWatchTick()
{
    if (!m_covered || m_ids.isEmpty()) {
        m_lockWatch.stop();
        return;
    }
    if (m_lockAsked) return;
    m_lockAsked = true;
    ask({}, [this](const QJsonObject &r) {
        m_lockAsked = false;
        if (r.contains(QLatin1String("error"))) return;
        read(r);
        const bool locked = r.value(QLatin1String("locked")).toBool() || r.value(QLatin1String("lockUp")).toBool();
        const bool busy = m_admitting || m_relocking || m_uncovering || m_back || m_door >= 0;
        if (!zirah::cover::lockedByItself(m_covered, !m_ids.isEmpty(), locked, busy)) return;
        coverGone("it locked by itself");
        relockThenUncover();
    });
}

void RemoteCover::uncover()
{
    // The compositor uncovers only behind the lock, or on "back": the
    // password was typed on the cover (src/capture/cover.hpp)
    if (m_uncovering) return;
    m_uncovering = true;
    ask(QJsonObject{{QStringLiteral("on"), false}, {QStringLiteral("back"), m_back}}, [this](const QJsonObject &r) {
        if (r.contains(QLatin1String("error")))
            qWarning("zirah-shell: covered screen: couldn't uncover (%s)", qPrintable(r.value(QLatin1String("error")).toString()));
        else
            read(r);
        m_uncovering = false;
        m_back = false;
        // (still covered: the compositor wouldn't; asked again as it goes)
        if (m_covered && m_ids.isEmpty() && !m_admitting) relockThenUncover();
        next();
    });
}

// ---- the app window's size (W4) ------------------------------------------------

void RemoteCover::fit(const QString &id, const QJsonObject &view)
{
    if (!m_ids.contains(id)) return;
    const QString twin = view.value(QLatin1String("screen")).toString();
    // (one of the cover's twins, and one this connection's windows show)
    if (!m_twins.contains(twin) || !m_showing.value(id).contains(twin)) return;
    m_views[id].insert(twin, view);
    applyFits();
}

// A twin no window shows keeps the size it was set to (back to it is then
// at once); a fit is taken only for one shown
void RemoteCover::showing(const QString &id, const QStringList &twins)
{
    if (!m_ids.contains(id)) return;
    QStringList mine;
    for (const QString &t : twins)
        if (m_twins.contains(t) && !mine.contains(t)) mine << t;
    m_showing.insert(id, mine);
}

// One in: the twin they see at their window's size; the others, and every
// twin with two or more in, their real screens' size (the compositor checks
// the numbers: cover.hpp "cover-fit"). Each twin a new size at most every
// 500 ms and a new scale at most every 3 s, the last one asked once its turn
// comes: each one has every app there lay itself out and draw itself again
// (and the screen's program make a whole picture), so a restless or hostile
// app can't keep the desktop doing that. Their real screens' size again (a
// second one in) at once
void RemoteCover::applyFits()
{
    static constexpr qint64 kFitEveryMs = 500, kScaleEveryMs = 3000;
    if (!m_covered || m_back || m_uncovering) return;
    QHash<QString, QJsonObject> want;
    if (m_ids.size() == 1) {
        const QHash<QString, QJsonObject> views = m_views.value(*m_ids.cbegin());
        for (auto v = views.cbegin(); v != views.cend(); ++v)
            if (m_twins.contains(v.key()))
                want.insert(v.key(), QJsonObject{{QStringLiteral("screen"), v.key()},
                                                 {QStringLiteral("width"), v->value(QLatin1String("width")).toInt()},
                                                 {QStringLiteral("height"), v->value(QLatin1String("height")).toInt()},
                                                 {QStringLiteral("scale"), v->value(QLatin1String("scale")).toDouble()}});
    }
    const qint64 at = m_clock.elapsed();
    qint64 wake = -1;
    for (const QString &twin : m_twins) {
        const QJsonObject to = want.value(twin, QJsonObject{{QStringLiteral("screen"), twin}, {QStringLiteral("own"), true}});
        const QJsonObject was = m_fitted.value(twin, QJsonObject{{QStringLiteral("screen"), twin}, {QStringLiteral("own"), true}});
        if (to == was) continue;
        const bool fitted = !to.contains(QLatin1String("own"));
        const bool newScale = fitted && (!was.contains(QLatin1String("scale")) ||
                                         qAbs(was.value(QLatin1String("scale")).toDouble() - to.value(QLatin1String("scale")).toDouble()) > 0.001);
        if (fitted) {
            qint64 due = m_fitAt.contains(twin) ? m_fitAt.value(twin) + kFitEveryMs : at;
            if (newScale && m_scaleAt.contains(twin)) due = qMax(due, m_scaleAt.value(twin) + kScaleEveryMs);
            if (at < due) {
                wake = wake < 0 ? due : qMin(wake, due);
                continue;
            }
        }
        m_fitAt.insert(twin, at);
        if (newScale) m_scaleAt.insert(twin, at);
        m_fitted.insert(twin, to);
        m_ipc->call(QStringLiteral("zirah-capture/cover-fit"), to, [this, twin](const QJsonObject &reply) {
            if (!reply.contains(QLatin1String("error"))) return;
            qWarning("zirah-shell: covered screen: %s keeps its size (%s)", qPrintable(twin), qPrintable(reply.value(QLatin1String("error")).toString()));
            // (not known what it has: set again with the next, whatever that is)
            m_fitted.insert(twin, QJsonObject{});
        });
    }
    if (wake >= 0 && (!m_fitWait.isActive() || m_fitWait.remainingTime() > wake - at)) m_fitWait.start(int(qMax<qint64>(wake - at, 1)));
}

// ---- the password field --------------------------------------------------------

void RemoteCover::clearTyped()
{
    const bool had = !m_typed.isEmpty() || !m_note.isEmpty();
    wipe(m_typed);
    m_note.clear();
    if (had) emit typedChanged();
}

void RemoteCover::typedKey(const QJsonObject &data)
{
    if (!m_covered || m_check || m_back) return;
    const QString key = data.value(QLatin1String("key")).toString();
    if (key == QLatin1String("enter")) {
        check();
        return;
    }
    // Esc with nothing typed: ends the connections that are away (their app may come back)
    if (key == QLatin1String("escape") && m_typed.isEmpty() && m_note.isEmpty()) {
        emit endAway();
        return;
    }
    QString text = data.value(QLatin1String("text")).toString();
    const bool changed = zirah::cover::edit(m_typed, key, text, kMostTyped);
    wipe(text);
    if (!changed && m_note.isEmpty()) return;
    m_note.clear();
    emit typedChanged();
}

void RemoteCover::check()
{
    if (m_typed.isEmpty() || m_check) return;
    // PAM, for this account only (unix_chkpwd lets a program check no other):
    // the password goes in on a pipe of its own, then it's wiped here
    int pipefd[2];
    if (pipe2(pipefd, O_CLOEXEC) != 0) return;
    QByteArray pw = m_typed.toUtf8();
    pw.append('\n');
    const ssize_t w = ::write(pipefd[1], pw.constData(), size_t(pw.size()));
    wipe(pw);
    wipe(m_typed);
    ::close(pipefd[1]);
    if (w < 0) {
        ::close(pipefd[0]);
        return;
    }
    auto *p = new QProcess(this);
    m_check = p;
    p->setStandardInputFile(QProcess::nullDevice());
    p->setChildProcessModifier([in = pipefd[0]] {
        if (::dup2(in, 0) != 0) ::_exit(126);
    });
    auto done = [this, p](bool ok) {
        p->deleteLater();
        if (m_check != p) return;
        m_check = nullptr;
        if (!m_covered) return;
        if (!ok) {
            qInfo("zirah-shell: covered screen: a wrong password was typed here");
            if (log) log(QStringLiteral("A wrong password typed on the cover"));
            m_note = tr("That password isn’t right. Try again.");
            emit typedChanged();
            return;
        }
        // Someone here came back: every covered connection ends at once,
        // and the desktop is back on these screens, unlocked
        qInfo("zirah-shell: covered screen: the password was typed here; the connection ends");
        if (log) log(QStringLiteral("Ended by the password typed here"));
        m_back = true;   // (whoever signs in meanwhile waits until it's uncovered: next())
        m_relocking = false;
        m_lockWait.stop();
        emit typedChanged();
        emit cameBack();
        // (their screen programs were stopped then: their keys and pointer are gone first)
        QTimer::singleShot(300, this, [this] {
            if (m_back && m_covered) uncover();
        });
    };
    connect(p, &QProcess::finished, this, [p, done](int code, QProcess::ExitStatus status) {
        done(status == QProcess::NormalExit && code == 0 && p->readAllStandardOutput().startsWith("OK"));
    });
    connect(p, &QProcess::errorOccurred, this, [done](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) done(false);
    });
    emit typedChanged();
    p->start(kCheck, {});
    ::close(pipefd[0]);
}
