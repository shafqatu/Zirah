// SPDX-License-Identifier: GPL-3.0-or-later
#include "olderversions.h"

#include "files.h"

#include <QCoreApplication>
#include <QDBusError>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStorageInfo>
#include <QThread>

#include <fcntl.h>
#include <unistd.h>

namespace travel
{
namespace
{
QString tr(const char *text) { return QCoreApplication::translate("Travel", text); }
}

bool notHere(const QDBusMessage &reply, const QString &program)
{
    return reply.type() == QDBusMessage::ErrorMessage && QDBusError(reply).type() == QDBusError::ServiceUnknown && !QFileInfo::exists(program);
}

bool insist(const char *what, const std::function<QDBusMessage()> &ask, int pause, const std::function<bool(const QDBusMessage &)> &fine)
{
    for (int i = 0; i < 3; ++i) {
        if (i) QThread::msleep(ulong(pause));
        const QDBusMessage r = ask();
        if (r.type() == QDBusMessage::ReplyMessage || fine(r)) return true;
        qWarning("zirah-travel-engine: %s: %s", what, qPrintable(r.errorMessage()));
    }
    return false;
}

QDBusMessage OlderVersions::ask(const QString &method, const QVariantList &with)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Versions"), QStringLiteral("/org/zirah/Versions"), QStringLiteral("org.zirah.Versions1"), method);
    m.setArguments(with);
    return m_bus.call(m, QDBus::Block, 120000);
}

Outcome OlderVersions::pack(const QStringList &folders, const QByteArray &parcel)
{
    const auto unread = [] { return Outcome::bad(QStringLiteral("other"), tr("The older versions of these files couldn’t be read. Restart this computer and try again.")); };
    const auto fine = [this](const QDBusMessage &m) { return absent(m); };
    QJsonArray list;
    qint64 total = 0;
    for (const QString &folder : folders) {
        QDBusMessage r;
        if (!insist("the older versions' list", [&] { return r = ask(QStringLiteral("ListFolder"), {folder}); }, m_pause, fine)) return unread();
        if (absent(r)) {
            if (list.isEmpty()) return Outcome::good();
            return unread();                              // (it was here a moment ago)
        }
        const QJsonDocument doc = QJsonDocument::fromJson(r.arguments().value(0).toString().toUtf8());
        if (!doc.object().value("versions").isArray()) return unread();
        for (const QJsonValue &k : doc.object().value("versions").toArray()) { list.append(k); total += k.toObject().value("size").toInteger(); }
    }
    if (list.isEmpty()) return Outcome::good();
    if (QStorageInfo(QString::fromLocal8Bit(parcel)).bytesAvailable() < total + 1024LL * 1024 * 1024)
        return Outcome::bad(QStringLiteral("full"), tr("The older versions of these files are packed too, and that needs some free space here for a while. Make some room first."));
    if (!makeFolders(parcel + "/versions")) return Outcome::bad(QStringLiteral("other"), errorText(errno));
    QJsonArray out;
    int n = 0;
    for (const QJsonValue &k : std::as_const(list)) {
        QJsonObject o = k.toObject();
        // Their own rule may have let it go since the list was made ("This version isn't kept any more")
        const auto thinned = [](const QDBusMessage &m) { return m.type() == QDBusMessage::ErrorMessage && QDBusError(m).type() == QDBusError::InvalidArgs; };
        QDBusMessage r;
        if (!insist("an older version", [&] { return r = ask(QStringLiteral("Open"), {qlonglong(o.value("id").toInteger())}); }, m_pause, thinned)) return unread();
        if (thinned(r)) continue;
        const QDBusReply<QDBusUnixFileDescriptor> fd = r;
        if (!fd.isValid() || !fd.value().isValid()) return unread();
        const QByteArray name = parcel + "/versions/" + QByteArray::number(++n);
        const int to = ::open(name.constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        bool ok = to >= 0;
        char buffer[65536];
        for (off_t at = 0; ok;) {
            const ssize_t got = ::pread(fd.value().fileDescriptor(), buffer, sizeof buffer, at);
            if (got < 0) ok = false;
            if (got <= 0) break;
            ok = ::write(to, buffer, size_t(got)) == got;
            at += got;
        }
        if (to >= 0) ::close(to);
        if (!ok) return unread();
        o.insert("n", n);
        o.remove("id");
        out.append(o);
    }
    QString why;
    if (!writeFile(parcel + "/versions.json", QJsonDocument(QJsonObject{{"versions", out}}).toJson(), 0600, &why)) return Outcome::bad(QStringLiteral("other"), why);
    return Outcome::good();
}

bool OlderVersions::forget(const QStringList &folders)
{
    bool gone = true;
    for (const QString &f : folders) gone = insist("older versions aren't forgotten", [&] { return ask(QStringLiteral("ForgetFolder"), {f}); }, m_pause, [this](const QDBusMessage &m) { return absent(m); }) && gone;
    return gone;
}

void OlderVersions::back(const QByteArray &parcel, QJsonObject *report)
{
    int n = 0, missing = 0;
    const QDir packed(QString::fromLocal8Bit(parcel) + QStringLiteral("/versions"));
    // Their list was in a damaged part of the drive: nobody knows whose they are
    if (!QFileInfo::exists(QString::fromLocal8Bit(parcel) + QStringLiteral("/versions.json"))) missing = int(packed.entryList(QDir::Files).size());
    for (const QJsonValue &k : QJsonDocument::fromJson(readFile(parcel + "/versions.json")).object().value("versions").toArray()) {
        const QJsonObject o = k.toObject();
        const int fd = ::open((parcel + "/versions/" + QByteArray::number(o.value("n").toInt())).constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
        if (fd < 0) { ++missing; continue; }
        QDBusUnixFileDescriptor d;
        d.giveFileDescriptor(fd);
        QDBusMessage r;
        const bool asked = insist("an older version isn't back", [&] {
            return r = ask(QStringLiteral("PutBack"), {o.value("path").toString(), qlonglong(o.value("time").toInteger()), qlonglong(o.value("kept").toInteger()), QVariant::fromValue(d)});
        }, missing ? 0 : m_pause, [this](const QDBusMessage &m) { return absent(m); });      // (it won't get better: no long wait for each of a thousand)
        if (!asked || absent(r)) ++missing;
        else n += r.arguments().value(0).toLongLong() > 0;      // (0: past the days they're kept, as it would be here)
    }
    if (n) report->insert("versions", n);
    if (missing) report->insert("versionsMissing", missing);
}
}
