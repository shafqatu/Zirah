#include "diskkey.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>

namespace {
const QString kHelper = QStringLiteral("/usr/libexec/zirah/zirah-disk-helper");
// Tests only: ZIRAH_DISK_STATUS_TEST names a status file to show instead
const QString kStatus = qEnvironmentVariableIsSet("ZIRAH_DISK_STATUS_TEST") ? qEnvironmentVariable("ZIRAH_DISK_STATUS_TEST")
                                                                             : QStringLiteral("/run/zirah/disk.json");

QVariantMap readStatus()
{
    QFile f(kStatus);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QVariantMap m = QJsonDocument::fromJson(f.readAll()).object().toVariantMap();
    if (!m.isEmpty()) m.insert(QStringLiteral("known"), true);
    return m;
}

// Overwrites a secret before letting it go
void wipe(QByteArray &b) { b.fill('\0'); b.clear(); }
}   // namespace

DiskKey::DiskKey(QObject *parent) : QObject(parent) { refresh(); }

QString DiskKey::unlocksWith() const
{
    if (!m_status.value("encrypted").toBool()) return {};
    if (m_status.value("chip").toBool()) return m_status.value("hasPin").toBool() ? QStringLiteral("chip+pin") : QStringLiteral("chip");
    if (m_status.value("hasPassword").toBool()) return QStringLiteral("password");
    return QStringLiteral("none");
}

QString DiskKey::needs() const
{
    if (managed()) return {};   // the management key gets in
    const QString u = unlocksWith();
    if (u == QLatin1String("chip+pin")) return QStringLiteral("pin");
    if (u == QLatin1String("password")) return QStringLiteral("password");
    // The chip's key on a computer whose chip is gone, or doesn't unlock any more: only the recovery key gets in
    if (u == QLatin1String("chip") && (!m_status.value("tpm").toBool() || chipFailed())) return QStringLiteral("password");
    return {};
}

QString DiskKey::testDialog() const { return qEnvironmentVariable("ZIRAH_TEST_DIALOG"); }

bool DiskKey::levelHasPin() const
{
    return m_status.value("encrypted").toBool() && m_status.value("chip").toBool() && m_status.value("tpm").toBool();
}

void DiskKey::refresh()
{
    const QVariantMap s = readStatus();
    if (!s.isEmpty()) {
        m_status = s;
        emit changed();
        return;
    }
    // Not written at start-up (a build that isn't sealed): ask, which needs no password
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus st) {
        const QVariantMap m = QJsonDocument::fromJson(p->readAllStandardOutput()).object().toVariantMap();
        if (st == QProcess::NormalExit && code == 0 && !m.isEmpty()) {
            m_status = m;
            m_status.insert(QStringLiteral("known"), true);
            emit changed();
        }
        p->deleteLater();
    });
    connect(p, &QProcess::errorOccurred, p, [p](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) p->deleteLater(); });
    p->start(QStringLiteral("pkexec"), {kHelper, QStringLiteral("status")});
}

// pkexec zirah-disk-helper ARGS, the secrets on its standard input; `what`
// is what `done` says afterwards. The helper's last words are the error.
void DiskKey::runHelper(const QString &what, const QStringList &args, QByteArray input, const QString &failed,
                        const std::function<void(const QString &)> &ok)
{
    if (m_busy) { wipe(input); return; }
    m_busy = true;
    m_error.clear();
    m_done.clear();
    emit changed();
    auto *p = new QProcess(this);
    connect(p, &QProcess::started, p, [p, input]() mutable { p->write(input); p->closeWriteChannel(); wipe(input); });
    wipe(input);
    connect(p, &QProcess::finished, this, [this, p, what, failed, ok](int code, QProcess::ExitStatus st) {
        m_busy = false;
        const QString out = QString::fromUtf8(p->readAllStandardOutput()).trimmed();
        if (st == QProcess::NormalExit && code == 0) {
            m_done = what;
            if (ok) ok(out);
        } else if (st == QProcess::NormalExit && (code == 126 || code == 127)) {
            m_error = tr("That needs an administrator’s password.");
        } else {
            const QStringList lines = QString::fromUtf8(p->readAllStandardError()).trimmed().split('\n');
            m_error = lines.isEmpty() || lines.last().isEmpty() ? failed : lines.last();
        }
        p->deleteLater();
        const QVariantMap s = readStatus();
        if (!s.isEmpty()) m_status = s;
        emit changed();
    });
    connect(p, &QProcess::errorOccurred, this, [this, p, failed](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        m_busy = false;
        m_error = failed + QLatin1Char(' ') + tr("(pkexec isn’t there.)");
        p->deleteLater();
        emit changed();
    });
    p->start(QStringLiteral("pkexec"), QStringList{kHelper} + args);
}

void DiskKey::makeRecoveryKey(const QString &secret)
{
    m_key.clear();
    runHelper(QStringLiteral("key"), {QStringLiteral("make-recovery-key")}, secret.toUtf8() + '\n', tr("The recovery key wasn’t made."),
              [this](const QString &out) {
                  static const QRegularExpression shape(QStringLiteral("^([cbdefghijklnrtuv]{8}-){7}[cbdefghijklnrtuv]{8}$"));
                  const QString key = out.section('\n', -1);
                  if (shape.match(key).hasMatch()) m_key = key;
                  else { m_done.clear(); m_error = tr("The recovery key was made, but it couldn’t be read back. Make another."); }
              });
}

void DiskKey::setPin(const QString &pin, const QString &current)
{
    runHelper(QStringLiteral("pin"), {QStringLiteral("set-pin")}, pin.toUtf8() + '\n' + current.toUtf8() + '\n', tr("The PIN wasn’t changed."));
}

void DiskKey::setPassword(const QString &password, const QString &current)
{
    runHelper(QStringLiteral("password"), {QStringLiteral("set-password")}, password.toUtf8() + '\n' + current.toUtf8() + '\n',
              tr("The start-up password wasn’t changed."));
}

void DiskKey::renewChip(const QString &recoveryKey, const QString &pin)
{
    runHelper(QStringLiteral("chip"), {QStringLiteral("set-up-chip")}, pin.toUtf8() + '\n' + recoveryKey.trimmed().toUtf8() + '\n',
              tr("The security chip wasn’t set up."));
}

void DiskKey::setLevel(const QString &level, const QString &pin, const QString &current)
{
    if (level != QLatin1String("standard") && level != QLatin1String("strict")) return;
    runHelper(QStringLiteral("level"), {QStringLiteral("set-level"), level}, pin.toUtf8() + '\n' + current.trimmed().toUtf8() + '\n',
              tr("The level wasn’t changed."));
}

void DiskKey::resetComputer()
{
    runHelper(QStringLiteral("reset"), {QStringLiteral("reset")}, QByteArrayLiteral("erase\n"), tr("This computer wasn’t reset."));
}

void DiskKey::forget()
{
    m_key.fill(QChar(' '));
    m_key.clear();
    m_error.clear();
    m_done.clear();
    emit changed();
}
