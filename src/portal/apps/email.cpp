#include "email.h"

#include "dbustypes.h"
#include "requests.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

namespace portal
{
namespace
{
constexpr int kMaxFiles = 25;
constexpr qint64 kMaxBytes = qint64(250) << 20;   // what Mail is handed; mail servers take far less

QString fromAppsDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/mail/from-apps");
}

bool privateDir(const QString &path)
{
    if (!QDir().mkpath(path)) return false;
    return QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
}

// One line, no control characters, not too long
QString oneLine(const QString &s, int max)
{
    QString out;
    out.reserve(qMin<qsizetype>(s.size(), max));
    for (const QChar c : s) {
        if (out.size() >= max) break;
        out += (c.unicode() < 0x20 || c.unicode() == 0x7f) ? QChar(u' ') : c;
    }
    return out.simplified();
}

QStringList addressList(const QVariant &v)
{
    QStringList out;
    for (const QString &a : v.toStringList()) {
        const QString clean = oneLine(a, 320);
        if (!clean.isEmpty() && out.size() < 50) out << clean;
    }
    return out;
}

QString fileName(const QString &name)
{
    QString s = name;
    for (QChar &c : s)
        if (c == u'/' || c == u'\\' || c.unicode() < 0x20) c = u'_';
    while (s.startsWith(u'.')) s.remove(0, 1);
    s = s.left(150).trimmed();
    return s.isEmpty() ? QStringLiteral("attachment") : s;
}
}

EmailPortal::EmailPortal(AppsContext *ctx, QObject *parent) : QObject(parent), m_ctx(ctx) {}

QString EmailPortal::prepare(const QString &appId, const QString &appName, const QString &appIcon, const QVariantMap &options, QString *why)
{
    QString id;
    const char *letters = "abcdefghijklmnopqrstuvwxyz234567";
    for (int i = 0; i < 26; ++i) id += QLatin1Char(letters[QRandomGenerator::system()->bounded(32)]);
    const QString dir = fromAppsDir() + u'/' + id;
    if (!privateDir(fromAppsDir()) || !privateDir(dir) || !privateDir(dir + QStringLiteral("/files"))) {
        *why = QStringLiteral("can't make Mail's folder for it");
        return {};
    }

    QStringList to = addressList(options.value(QStringLiteral("addresses")));
    const QString single = oneLine(options.value(QStringLiteral("address")).toString(), 320);
    if (!single.isEmpty() && !to.contains(single)) to.prepend(single);

    // The files: copied, so the app can't change them after you look, and so Mail reads only its own folder
    QJsonArray files;
    qint64 total = 0;
    QStringList skipped;
    for (const QString &item : options.value(QStringLiteral("attachments")).toStringList()) {
        const QString path = item.startsWith(QLatin1String("file:")) ? QUrl(item).toLocalFile() : item;
        const QFileInfo fi(path);
        if (files.size() >= kMaxFiles || !fi.isFile() || !fi.isReadable() || total + fi.size() > kMaxBytes) {
            skipped << fi.fileName();
            continue;
        }
        QString target = dir + QStringLiteral("/files/") + fileName(fi.fileName());
        for (int n = 2; QFileInfo::exists(target); ++n)
            target = dir + QStringLiteral("/files/") + QFileInfo(fileName(fi.fileName())).completeBaseName() + QStringLiteral(" %1.").arg(n) + fi.suffix();
        if (!QFile::copy(path, target)) {
            skipped << fi.fileName();
            continue;
        }
        QFile::setPermissions(target, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        total += fi.size();
        files.append(target);
    }

    const QJsonObject note{
        {"version", 1},
        {"created", QDateTime::currentSecsSinceEpoch()},
        {"app", QJsonObject{{"id", oneLine(appId, 200)}, {"name", oneLine(appName, 80)}, {"icon", oneLine(appIcon, 200)}}},
        {"to", QJsonArray::fromStringList(to)},
        {"cc", QJsonArray::fromStringList(addressList(options.value(QStringLiteral("cc"))))},
        {"bcc", QJsonArray::fromStringList(addressList(options.value(QStringLiteral("bcc"))))},
        {"subject", oneLine(options.value(QStringLiteral("subject")).toString(), 998)},
        {"body", options.value(QStringLiteral("body")).toString().left(1 << 20)},
        {"attachments", files},
        {"skipped", QJsonArray::fromStringList(skipped)},
    };
    QSaveFile f(dir + QStringLiteral("/request.json"));
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(note).toJson()) < 0 || !f.commit()) {
        QDir(dir).removeRecursively();
        *why = QStringLiteral("can't write the message for Mail");
        return {};
    }
    return id;
}

QString EmailPortal::startMail(const QString &id, const QString &activationToken)
{
    const QString url = QStringLiteral("mailto:?x-zirah-compose=") + id;
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    if (!activationToken.isEmpty() && activationToken.size() < 257) env.insert(QStringLiteral("XDG_ACTIVATION_TOKEN"), activationToken);
    else env.remove(QStringLiteral("XDG_ACTIVATION_TOKEN"));
    p.setProcessEnvironment(env);
    const QString opener = QStringLiteral("/usr/libexec/zirah-open");
    if (QFileInfo(opener).isExecutable()) {
        p.setProgram(opener);
        p.setArguments({QStringLiteral("url"), url});
    } else {
        // A development build without the opener
        p.setProgram(QStringLiteral("zirah-mail"));
        p.setArguments({url});
        return p.startDetached() ? QString() : QStringLiteral("Mail couldn't be started");
    }
    p.start();
    if (!p.waitForFinished(15000) || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0)
        return QString::fromUtf8(p.readAllStandardError()).trimmed();
    return {};
}

void EmailPortal::compose(const QDBusMessage &call, const QString &handle, const QString &appId, const QVariantMap &options)
{
    if (!acceptCall(m_ctx->portal, call)) return;
    auto *request = new Request(m_ctx->portal.bus, handle, call, this);
    const AppInfo app = identifyApp(appId, handle, m_ctx->portal.bus);
    QString why;
    const QString id = prepare(app.id.isEmpty() ? appId : app.id, app.name.isEmpty() ? appName(appId) : app.name, app.icon, options, &why);
    if (id.isEmpty()) {
        qWarning("xdg-desktop-portal-zirah-apps: Email: %s", qPrintable(why));
        request->reply(Failed);
        return;
    }
    why = startMail(id, options.value(QStringLiteral("activation_token")).toString());
    if (!why.isEmpty()) {
        qWarning("xdg-desktop-portal-zirah-apps: Email: %s", qPrintable(why));
        QDir(fromAppsDir() + u'/' + id).removeRecursively();
        request->reply(Failed);
        return;
    }
    request->reply(Success);
}
}
