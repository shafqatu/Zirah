// SPDX-License-Identifier: GPL-3.0-or-later
#include "lendinfo.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>

#include <fcntl.h>
#include <string.h>
#include <unistd.h>

namespace
{
const QString kService = QStringLiteral("org.zirah.Lend");
const QString kPath = QStringLiteral("/org/zirah/Lend");
const QString kInterface = QStringLiteral("org.zirah.Lend1");
// ZIRAH_LEND_SAMPLE=FILE: a status file of one's own, for pictures and tests (no service is asked)
QString statusPath()
{
    const QString sample = qEnvironmentVariable("ZIRAH_LEND_SAMPLE");
    return sample.isEmpty() ? QStringLiteral("/run/zirah/lend.json") : sample;
}
bool sampled() { return qEnvironmentVariableIsSet("ZIRAH_LEND_SAMPLE"); }
LendInfo *s_instance = nullptr;

QVariantMap objectOf(const QVariant &v)
{
    if (v.canConvert<QString>()) return QJsonDocument::fromJson(v.toString().toUtf8()).object().toVariantMap();
    return v.toMap();
}
QVariantList listOf(const QVariant &v)
{
    if (v.canConvert<QString>()) return QJsonDocument::fromJson(v.toString().toUtf8()).array().toVariantList();
    return v.toList();
}
// zirah-lendd's refusals by name (org.zirah.Lend.Error.*, CONTRACT.md), in the
// person's words: its own messages are English, for the journal
QString wordsFor(const QDBusMessage &reply, const QString &ownerFirst)
{
    const QString name = reply.errorName(), said = reply.errorMessage();
    if (name == QLatin1String("org.freedesktop.DBus.Error.ServiceUnknown") || name == QLatin1String("org.freedesktop.DBus.Error.NoReply")
        || name == QLatin1String("org.freedesktop.DBus.Error.Timeout"))
        return LendInfo::tr("Zirah’s lending service isn’t answering. Try again in a moment.");
    const QString what = name.startsWith(QLatin1String("org.zirah.Lend.Error.")) ? name.mid(21) : QString();
    if (what == QLatin1String("WrongPassword"))
        return ownerFirst.isEmpty() ? LendInfo::tr("That isn’t the password.") : LendInfo::tr("That isn’t %1’s password.").arg(ownerFirst);
    if (what == QLatin1String("WrongPin")) return LendInfo::tr("That isn’t the PIN.");
    if (what == QLatin1String("Wait")) {
        const int minutes = qMax(1, (said.toInt() + 59) / 60);
        return LendInfo::tr("Too many wrong tries. Try again in %n minute(s).", nullptr, minutes);
    }
    if (what == QLatin1String("NoLock")) return LendInfo::tr("Your screen has to lock first. Try again.");
    if (what == QLatin1String("NotAllowed") && said.startsWith(QLatin1String("Only an administrator")))
        return LendInfo::tr("Only an administrator can allow driver add-ons or firmware updates.");
    if (what == QLatin1String("NotAllowed") && said.startsWith(QLatin1String("Their walls")))
        return LendInfo::tr("Their walls couldn’t come back after the restart, so only the owner can go on.");
    if (what == QLatin1String("NotAllowed") || name == QLatin1String("org.freedesktop.DBus.Error.AccessDenied"))
        return LendInfo::tr("That isn’t allowed from here.");
    if (what == QLatin1String("NotNow")) {
        if (said.startsWith(QLatin1String("First decide"))) return LendInfo::tr("First decide what happens to the things from the last lending.");
        if (said.startsWith(QLatin1String("This computer is lent"))) return LendInfo::tr("This computer is lent already.");
        if (said.startsWith(QLatin1String("That desktop is lent"))) return LendInfo::tr("That desktop is lent just now.");
        if (said.startsWith(QLatin1String("Restart the computer"))) return LendInfo::tr("Restart the computer before lending it again.");
        return LendInfo::tr("That can’t be done just now.");
    }
    if (name == QLatin1String("org.freedesktop.DBus.Error.InvalidArgs")) {
        if (said.startsWith(QLatin1String("A PIN"))) return LendInfo::tr("A PIN has 4 to 8 digits.");
        if (said.startsWith(QLatin1String("Only a folder"))) return LendInfo::tr("Only a folder of yours can be shared.");
        if (said.contains(QLatin1String("end time"))) return LendInfo::tr("That end time has passed. Pick another.");
        return LendInfo::tr("Something in that isn’t right. Check it and try again.");
    }
    if (what == QLatin1String("Failed")) {
        if (said == QLatin1String("Cancelled.")) return {};
        if (said.startsWith(QLatin1String("No more desktops"))) return LendInfo::tr("No more desktops can be kept here. Remove one in Security Center › Lending.");
        if (said.startsWith(QLatin1String("That kept desktop"))) return LendInfo::tr("That kept desktop isn’t here any more.");
        if (said.contains(QLatin1String("key didn’t come"))) return LendInfo::tr("The kept desktop’s key isn’t in your keyring. Start a new desktop for them.");
        if (said.startsWith(QLatin1String("Their desktop didn’t start"))) return LendInfo::tr("Their desktop didn’t start. Your desktop is as it was.");
        if (said.contains(QLatin1String("walls"))) return LendInfo::tr("The walls couldn’t be put up, so it wasn’t lent. Your desktop is as it was.");
        if (said.startsWith(QLatin1String("Their kept desktop couldn’t be opened"))) return LendInfo::tr("Their kept desktop couldn’t be opened.");
        if (said.startsWith(QLatin1String("The PIN"))) return LendInfo::tr("The PIN couldn’t be set.");
        return LendInfo::tr("That didn’t work. Your desktop is as it was.");
    }
    return LendInfo::tr("That didn’t work.");
}
}

LendInfo::LendInfo(QObject *parent) : QObject(parent)
{
    if (!s_instance) s_instance = this;
    // The file is replaced whole: its folder is watched too
    const QString dir = QFileInfo(statusPath()).path();
    if (QFileInfo::exists(dir)) m_watch.addPath(dir);
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, &LendInfo::readStatus);
    connect(&m_watch, &QFileSystemWatcher::fileChanged, this, &LendInfo::readStatus);
    m_minute.setInterval(20 * 1000);
    connect(&m_minute, &QTimer::timeout, this, &LendInfo::clockChanged);
    m_minute.start();
    if (!sampled()) {
        QDBusConnection bus = QDBusConnection::systemBus();
        bus.connect(kService, kPath, kInterface, QStringLiteral("Changed"), this, SLOT(readStatus()));
        bus.connect(kService, kPath, kInterface, QStringLiteral("Progress"), this, SLOT(onProgress(QString)));
        bus.connect(kService, kPath, kInterface, QStringLiteral("Warn"), this, SLOT(onWarn(int)));
    }
    readStatus();
}

LendInfo *LendInfo::instance() { return s_instance; }

LendInfo *LendInfo::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance) s_instance = new LendInfo(QCoreApplication::instance());
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

void LendInfo::readStatus()
{
    QFile f(statusPath());
    QVariantMap next;
    if (f.open(QIODevice::ReadOnly)) next = QJsonDocument::fromJson(f.read(1 << 16)).object().toVariantMap();
    if (next.isEmpty()) next.insert(QStringLiteral("state"), QStringLiteral("none"));
    if (QFileInfo::exists(statusPath()) && !m_watch.files().contains(statusPath())) m_watch.addPath(statusPath());
    if (next == m_status) return;
    const bool wasPreparing = state() == QLatin1String("preparing");
    m_status = next;
    if (wasPreparing && state() != QLatin1String("preparing") && !m_step.isEmpty()) {
        m_step.clear();
        emit stepChanged();
    }
    // A warning belongs to the end time it was for
    const int warned = m_status.value(QStringLiteral("warned")).toInt();
    if (warned == 0 && m_warning != 0) {
        m_warning = 0;
        emit warningChanged();
    }
    emit statusChanged();
    emit clockChanged();
}

bool LendInfo::active() const
{
    const QString s = state();
    return s != QLatin1String("none") && s != QLatin1String("back");
}

bool LendInfo::borrower() const
{
    return active() && m_status.contains(QStringLiteral("uid")) && m_status.value(QStringLiteral("uid")).toUInt() == ::getuid();
}

bool LendInfo::owner() const
{
    return state() != QLatin1String("none") && m_status.contains(QStringLiteral("ownerUid"))
           && m_status.value(QStringLiteral("ownerUid")).toUInt() == ::getuid();
}

QString LendInfo::ownerFirst() const
{
    const QString full = ownerName().trimmed();
    const QString first = full.section(QLatin1Char(' '), 0, 0);
    return first.isEmpty() ? m_status.value(QStringLiteral("owner")).toString() : first;
}

int LendInfo::minutesLeft() const
{
    const qint64 until = m_status.value(QStringLiteral("until")).toLongLong();
    if (!active() || until <= 0) return -1;
    const qint64 left = until - QDateTime::currentSecsSinceEpoch();
    return left <= 0 ? 0 : int((left + 59) / 60);
}

int LendInfo::minutesLent() const
{
    const qint64 since = m_status.value(QStringLiteral("since")).toLongLong();
    if (since <= 0) return 0;
    return int(qMax<qint64>(0, QDateTime::currentSecsSinceEpoch() - since) / 60);
}

bool LendInfo::lastsRestart() const
{
    // Zirah's swap part, written down by the parts helper at the first start (src/admin/parts-helper.cpp)
    return QFileInfo::exists(QStringLiteral("/var/lib/zirah/disk/swap")) || QFileInfo::exists(QStringLiteral("/run/zirah/lend-swap-part"));
}

QString LendInfo::timeText(qint64 when) const
{
    if (when <= 0) return {};
    const QDateTime t = QDateTime::fromSecsSinceEpoch(when);
    const QLocale l;
    // Hours and minutes only (the C locale's short format has seconds too)
    QString format = l.timeFormat(QLocale::ShortFormat);
    format.remove(QRegularExpression(QStringLiteral("[:.]ss?")));
    const QString time = l.toString(t.time(), format);
    const qint64 days = QDate::currentDate().daysTo(t.date());
    if (days == 0) return time;
    if (days == 1) return tr("%1 tomorrow").arg(time);
    return tr("%1 on %2", "a time on a day: 14:00 on 12 Dec").arg(time, l.toString(t.date(), QStringLiteral("d MMM")));
}

void LendInfo::onProgress(const QString &step)
{
    if (m_step == step) return;
    m_step = step;
    emit stepChanged();
}

void LendInfo::onWarn(int minutes)
{
    m_warning = minutes;
    emit warningChanged();
}

void LendInfo::setBusy(bool on)
{
    if (m_busy == on) return;
    m_busy = on;
    emit busyChanged();
}

void LendInfo::setProblem(const QString &why)
{
    if (m_problem == why) return;
    m_problem = why;
    emit problemChanged();
}

void LendInfo::clearProblem() { setProblem(QString()); }

// A pipe holding the bytes, its write end closed: the reader gets them, then EOF
QDBusUnixFileDescriptor LendInfo::pipeWith(const QByteArray &bytes)
{
    int ends[2];
    if (::pipe2(ends, O_CLOEXEC) != 0) return {};
    // Small enough for the pipe's own room (64 KB): no thread needed
    const char *p = bytes.constData();
    qsizetype left = bytes.size();
    while (left > 0) {
        const ssize_t n = ::write(ends[1], p, size_t(left));
        if (n <= 0) break;
        p += n;
        left -= n;
    }
    ::close(ends[1]);
    QDBusUnixFileDescriptor fd(ends[0]);   // dup()s it
    ::close(ends[0]);
    return fd;
}

void LendInfo::call(const QString &method, const QVariantList &args, const std::function<void(const QList<QVariant> &)> &done)
{
    if (sampled()) {
        done({});
        return;
    }
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, method);
    m.setArguments(args);
    m.setInteractiveAuthorizationAllowed(true);
    setBusy(true);
    clearProblem();
    // Preparing a space can take a while (the swap part's contents go back into memory first)
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 5 * 60 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, done](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        setBusy(false);
        const QDBusMessage reply = w->reply();
        if (reply.type() == QDBusMessage::ErrorMessage) {
            const QString why = wordsFor(reply, ownerFirst());
            setProblem(why);
            emit failed(why);
            return;
        }
        done(reply.arguments());
    });
}

void LendInfo::start(const QVariantMap &plan, const QString &password, const QString &keptKey)
{
    QByteArray pw = password.toUtf8();
    QByteArray key = QByteArray::fromHex(keptKey.toLatin1());
    const QVariantList args{QVariant::fromValue(plan), QVariant::fromValue(pipeWith(pw)), QVariant::fromValue(pipeWith(key))};
    memset(pw.data(), 0, size_t(pw.size()));
    memset(key.data(), 0, size_t(key.size()));
    call(QStringLiteral("Start"), args, [this](const QList<QVariant> &out) {
        const QString id = out.value(0).toString();
        QString newKey;
        const QDBusUnixFileDescriptor fd = out.value(1).value<QDBusUnixFileDescriptor>();
        if (fd.isValid()) {
            QByteArray k(256, '\0');
            ssize_t n = ::read(fd.fileDescriptor(), k.data(), size_t(k.size()));
            if (n > 0) newKey = QString::fromLatin1(k.left(n).toHex());
            memset(k.data(), 0, size_t(k.size()));
        }
        emit started(id, newKey);
    });
}

void LendInfo::switchNow()
{
    call(QStringLiteral("Switch"), {}, [this](const QList<QVariant> &) { emit switched(); });
}

void LendInfo::cancel()
{
    call(QStringLiteral("Cancel"), {}, [](const QList<QVariant> &) {});
}

void LendInfo::giveBack(const QString &want)
{
    // "back" or "time": Sam's own lock screen opens on it (the owner's
    // password is never typed on the borrower's screen)
    call(QStringLiteral("GiveBack"), {want == QLatin1String("time") ? QStringLiteral("time") : QStringLiteral("back")}, [](const QList<QVariant> &) {});
}

void LendInfo::continueLent(const QString &pin)
{
    QByteArray p = pin.toUtf8();
    const QVariantList args{QVariant::fromValue(pipeWith(p))};
    memset(p.data(), 0, size_t(p.size()));
    call(QStringLiteral("Continue"), args, [this](const QList<QVariant> &) { emit continued(); });
}

void LendInfo::setPin(const QString &pin)
{
    QByteArray p = pin.toUtf8();
    const QVariantList args{QVariant::fromValue(pipeWith(p))};
    memset(p.data(), 0, size_t(p.size()));
    call(QStringLiteral("SetPin"), args, [this](const QList<QVariant> &) { emit pinSet(); });
}

void LendInfo::installAddon(const QString &name)
{
    call(QStringLiteral("InstallAddon"), {name}, [](const QList<QVariant> &) {});
}

void LendInfo::takeBack(const QString &password)
{
    QByteArray pw = password.toUtf8();
    const QVariantList args{QVariant::fromValue(pipeWith(pw))};
    memset(pw.data(), 0, size_t(pw.size()));
    call(QStringLiteral("TakeBack"), args, [this](const QList<QVariant> &) { emit takenBack(); });
}

void LendInfo::resume()
{
    call(QStringLiteral("Resume"), {}, [](const QList<QVariant> &) {});
}

void LendInfo::moreTime(const QString &password, qint64 until)
{
    QByteArray pw = password.toUtf8();
    const QVariantList args{QVariant::fromValue(pipeWith(pw)), QVariant::fromValue(until)};
    memset(pw.data(), 0, size_t(pw.size()));
    call(QStringLiteral("MoreTime"), args, [this](const QList<QVariant> &) { emit moreTimeGiven(); });
}

void LendInfo::fetchNote(const QString &id)
{
    if (sampled()) {
        // Beside the sample status: lend-note.json
        QFile f(QFileInfo(statusPath()).path() + QStringLiteral("/lend-note.json"));
        if (f.open(QIODevice::ReadOnly)) emit noteReady(id, QJsonDocument::fromJson(f.readAll()).object().toVariantMap());
        return;
    }
    call(QStringLiteral("Note"), {id}, [this, id](const QList<QVariant> &out) { emit noteReady(id, objectOf(out.value(0))); });
}

void LendInfo::decide(const QString &id, const QVariantMap &choices)
{
    call(QStringLiteral("Decide"), {id, QVariant::fromValue(choices)}, [this, id](const QList<QVariant> &) {
        emit decided(id);
        refreshHistory();
    });
}

void LendInfo::refreshHistory()
{
    if (sampled()) {
        QFile f(QFileInfo(statusPath()).path() + QStringLiteral("/lend-history.json"));
        if (f.open(QIODevice::ReadOnly)) m_history = QJsonDocument::fromJson(f.readAll()).array().toVariantList();
        emit historyChanged();
        return;
    }
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, QStringLiteral("History"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage reply = w->reply();
        if (reply.type() != QDBusMessage::ReplyMessage) return;
        m_history = listOf(reply.arguments().value(0));
        emit historyChanged();
    });
}

void LendInfo::refreshKept()
{
    if (sampled()) {
        QFile f(QFileInfo(statusPath()).path() + QStringLiteral("/lend-kept.json"));
        if (f.open(QIODevice::ReadOnly)) m_kept = QJsonDocument::fromJson(f.readAll()).array().toVariantList();
        emit keptChanged();
        return;
    }
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, QStringLiteral("Kept"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage reply = w->reply();
        if (reply.type() != QDBusMessage::ReplyMessage) return;
        m_kept = listOf(reply.arguments().value(0));
        emit keptChanged();
    });
}

void LendInfo::removeKept(const QString &id)
{
    call(QStringLiteral("RemoveKept"), {id}, [this](const QList<QVariant> &) { refreshKept(); });
}
