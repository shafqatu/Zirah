#include "firmware.h"
#include "../firmware/fwupdbus.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

#include <algorithm>

namespace
{
const QString kHelper = QStringLiteral("/usr/libexec/zirah/zirah-firmware-helper");
const QString kConfig = QStringLiteral("/etc/zirah/firmware.conf");

QString dismissedPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/firmware-dismissed");
}

// What kind of part, for the drawing and the words
QString kindOf(const QVariantMap &d)
{
    const QString plugin = d.value(QStringLiteral("Plugin")).toString();
    const QString name = d.value(QStringLiteral("Name")).toString();
    const quint64 f = fwupd::flags(d);
    if (plugin == QLatin1String("uefi_dbx") || plugin == QLatin1String("uefi_db") || plugin == QLatin1String("uefi_kek")) return QStringLiteral("dbx");
    if (plugin == QLatin1String("uefi_capsule") && (f & fwupd::Internal)) return QStringLiteral("uefi");
    if (plugin == QLatin1String("nvme") || plugin == QLatin1String("ata") || plugin == QLatin1String("scsi")) return QStringLiteral("disk");
    if (name.contains(QLatin1String("Fingerprint"), Qt::CaseInsensitive)) return QStringLiteral("fingerprint");
    if (name.contains(QLatin1String("Dock"), Qt::CaseInsensitive) || plugin == QLatin1String("thunderbolt")
        || plugin.startsWith(QLatin1String("dell_dock")) || plugin == QLatin1String("vli") || plugin == QLatin1String("realtek_mst"))
        return QStringLiteral("dock");
    return QStringLiteral("other");
}

int kindRank(const QString &k)
{
    static const QStringList order{QStringLiteral("uefi"), QStringLiteral("disk"), QStringLiteral("fingerprint"), QStringLiteral("dock"),
                                   QStringLiteral("other"), QStringLiteral("dbx")};
    return order.indexOf(k);
}

// The words of fwupd's security checks (HSI), the ones that matter most
QString attrWords(const QString &id)
{
    static const QHash<QString, const char *> words{
        {QStringLiteral("org.fwupd.hsi.Uefi.SecureBoot"), QT_TRANSLATE_NOOP("Firmware", "Secure Boot is on")},
        {QStringLiteral("org.fwupd.hsi.Uefi.Pk"), QT_TRANSLATE_NOOP("Firmware", "Secure Boot’s own key isn’t a test key")},
        {QStringLiteral("org.fwupd.hsi.Uefi.Db"), QT_TRANSLATE_NOOP("Firmware", "Secure Boot’s trust list is current")},
        {QStringLiteral("org.fwupd.hsi.Uefi.BootserviceVars"), QT_TRANSLATE_NOOP("Firmware", "Start-up settings can’t be read once Linux runs")},
        {QStringLiteral("org.fwupd.hsi.Spi.Bioswe"), QT_TRANSLATE_NOOP("Firmware", "Firmware chip is write-protected")},
        {QStringLiteral("org.fwupd.hsi.Spi.Ble"), QT_TRANSLATE_NOOP("Firmware", "Firmware chip lock is on")},
        {QStringLiteral("org.fwupd.hsi.Spi.SmmBwp"), QT_TRANSLATE_NOOP("Firmware", "Firmware chip is guarded while running")},
        {QStringLiteral("org.fwupd.hsi.Spi.Descriptor"), QT_TRANSLATE_NOOP("Firmware", "Firmware chip’s layout is locked")},
        {QStringLiteral("org.fwupd.hsi.Tpm.Version20"), QT_TRANSLATE_NOOP("Firmware", "Security chip: TPM 2.0")},
        {QStringLiteral("org.fwupd.hsi.Tpm.ReconstructionPcr0"), QT_TRANSLATE_NOOP("Firmware", "Security chip’s start-up record adds up")},
        {QStringLiteral("org.fwupd.hsi.Tpm.EmptyPcr"), QT_TRANSLATE_NOOP("Firmware", "Security chip records every start-up step")},
        {QStringLiteral("org.fwupd.hsi.Iommu"), QT_TRANSLATE_NOOP("Firmware", "Memory protection (IOMMU)")},
        {QStringLiteral("org.fwupd.hsi.PrebootDma"), QT_TRANSLATE_NOOP("Firmware", "Start-up guarded against plugged-in devices")},
        {QStringLiteral("org.fwupd.hsi.IntelBootguard.Enabled"), QT_TRANSLATE_NOOP("Firmware", "Intel Boot Guard is on")},
        {QStringLiteral("org.fwupd.hsi.IntelBootguard.Verified"), QT_TRANSLATE_NOOP("Firmware", "Intel Boot Guard checks the firmware")},
        {QStringLiteral("org.fwupd.hsi.IntelBootguard.Acm"), QT_TRANSLATE_NOOP("Firmware", "Intel Boot Guard’s first step is checked")},
        {QStringLiteral("org.fwupd.hsi.IntelBootguard.Policy"), QT_TRANSLATE_NOOP("Firmware", "Intel Boot Guard stops a bad start")},
        {QStringLiteral("org.fwupd.hsi.IntelBootguard.Otp"), QT_TRANSLATE_NOOP("Firmware", "Intel Boot Guard’s settings are fused")},
        {QStringLiteral("org.fwupd.hsi.Mei.ManufacturingMode"), QT_TRANSLATE_NOOP("Firmware", "The maker’s factory mode is off")},
        {QStringLiteral("org.fwupd.hsi.Mei.OverrideStrap"), QT_TRANSLATE_NOOP("Firmware", "The management engine can’t be overridden")},
        {QStringLiteral("org.fwupd.hsi.Mei.Version"), QT_TRANSLATE_NOOP("Firmware", "The management engine is current")},
        {QStringLiteral("org.fwupd.hsi.PlatformDebugEnabled"), QT_TRANSLATE_NOOP("Firmware", "Hardware debugging is off")},
        {QStringLiteral("org.fwupd.hsi.PlatformDebugLocked"), QT_TRANSLATE_NOOP("Firmware", "Hardware debugging is locked")},
        {QStringLiteral("org.fwupd.hsi.PlatformFusing"), QT_TRANSLATE_NOOP("Firmware", "The processor’s settings are fused")},
        {QStringLiteral("org.fwupd.hsi.Amd.RollbackProtection"), QT_TRANSLATE_NOOP("Firmware", "Old firmware can’t be put back")},
        {QStringLiteral("org.fwupd.hsi.Amd.SpiWriteProtection"), QT_TRANSLATE_NOOP("Firmware", "Firmware chip is write-protected")},
        {QStringLiteral("org.fwupd.hsi.Amd.SpiReplayProtection"), QT_TRANSLATE_NOOP("Firmware", "Firmware chip can’t be replayed")},
        {QStringLiteral("org.fwupd.hsi.EncryptedRam"), QT_TRANSLATE_NOOP("Firmware", "Memory is encrypted")},
        {QStringLiteral("org.fwupd.hsi.SuspendToRam"), QT_TRANSLATE_NOOP("Firmware", "Sleep doesn’t leave memory open")},
        {QStringLiteral("org.fwupd.hsi.SuspendToIdle"), QT_TRANSLATE_NOOP("Firmware", "Sleep keeps the processor guarded")},
        {QStringLiteral("org.fwupd.hsi.Kernel.Lockdown"), QT_TRANSLATE_NOOP("Firmware", "Linux keeps the firmware locked down")},
        {QStringLiteral("org.fwupd.hsi.Kernel.Tainted"), QT_TRANSLATE_NOOP("Firmware", "Linux runs only checked parts")},
        {QStringLiteral("org.fwupd.hsi.Kernel.Swap"), QT_TRANSLATE_NOOP("Firmware", "Swap is encrypted")},
        {QStringLiteral("org.fwupd.hsi.Fwupd.Plugins"), QT_TRANSLATE_NOOP("Firmware", "fwupd runs only its own plugins")},
        {QStringLiteral("org.fwupd.hsi.Cet.Enabled"), QT_TRANSLATE_NOOP("Firmware", "Control-flow protection (CET)")},
        {QStringLiteral("org.fwupd.hsi.SupportedCpu"), QT_TRANSLATE_NOOP("Firmware", "fwupd knows this processor")},
    };
    const char *w = words.value(id);
    if (w) return QCoreApplication::translate("Firmware", w);
    QString tail = id.section(QLatin1Char('.'), 3);
    return tail.isEmpty() ? id : tail.replace(QLatin1Char('.'), QLatin1Char(' '));
}

QByteArray readSmall(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.read(4096) : QByteArray();
}
}   // namespace

Firmware::Firmware(QObject *parent) : QObject(parent)
{
    const QStringList dismissed = QString::fromUtf8(readSmall(dismissedPath())).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    m_dismissed = QSet<QString>(dismissed.begin(), dismissed.end());
    m_watch = new QFileSystemWatcher(this);
    if (QFile::exists(kConfig)) m_watch->addPath(kConfig);
    else if (QFile::exists(QStringLiteral("/etc/zirah"))) m_watch->addPath(QStringLiteral("/etc/zirah"));
    connect(m_watch, &QFileSystemWatcher::fileChanged, this, [this] { readCheck(); emit changed(); });
    connect(m_watch, &QFileSystemWatcher::directoryChanged, this, [this] {
        if (QFile::exists(kConfig) && !m_watch->files().contains(kConfig)) m_watch->addPath(kConfig);
        readCheck();
        emit changed();
    });
    // fwupd says when its devices or list change
    QDBusConnection bus = QDBusConnection::systemBus();
    for (const char *sig : {"Changed", "DeviceAdded", "DeviceRemoved", "DeviceChanged"})
        bus.connect(fwupd::kService, fwupd::kPath, fwupd::kInterface, QString::fromLatin1(sig), this, SLOT(refresh()));
    readCheck();
    if (readSample()) return;
    QTimer::singleShot(0, this, &Firmware::refresh);
}

// Pictures: everything from the sample file instead of fwupd (see firmware.h)
bool Firmware::readSample()
{
    const QString path = qEnvironmentVariable("ZIRAH_FIRMWARE_SAMPLE");
    if (path.isEmpty()) return false;
    QFile f(path);
    const QVariantMap s = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object().toVariantMap() : QVariantMap();
    m_service = s.value(QStringLiteral("service"), true).toBool();
    m_loaded = true;
    m_check = s.value(QStringLiteral("check")).toString();
    m_listTime = s.value(QStringLiteral("listTime")).toLongLong();
    // Times in the sample may be "-3600" (seconds before now)
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    auto fix = [now](QVariantList l) {
        for (QVariant &v : l) {
            QVariantMap m = v.toMap();
            for (const char *k : {"when", "created"})
                if (m.value(QLatin1String(k)).toLongLong() < 0) m.insert(QLatin1String(k), now + m.value(QLatin1String(k)).toLongLong());
            v = m;
        }
        return l;
    };
    if (m_listTime < 0) m_listTime += now;
    m_parts = fix(s.value(QStringLiteral("parts")).toList());
    m_history = fix(s.value(QStringLiteral("history")).toList());
    m_deviceList = s.value(QStringLiteral("devices")).toList();
    m_noUpdates = s.value(QStringLiteral("noUpdates")).toStringList();
    m_security = s.value(QStringLiteral("security")).toMap();
    m_samplePower = s.value(QStringLiteral("power")).toMap();
    m_sampleWindows = s.value(QStringLiteral("windows")).toBool() ? 1 : 0;
    m_job = s.value(QStringLiteral("job")).toMap();
    return true;
}

void Firmware::readCheck()
{
    const QString text = QString::fromUtf8(readSmall(kConfig));
    const QRegularExpression re(QStringLiteral("^Check=(\\w+)\\s*$"), QRegularExpression::MultilineOption);
    QString how;
    for (auto it = re.globalMatch(text); it.hasNext();) how = it.next().captured(1);
    m_check = how == QLatin1String("daily") || how == QLatin1String("manual") || how == QLatin1String("never") ? how : QString();
}

void Firmware::refresh()
{
    if (qEnvironmentVariableIsSet("ZIRAH_FIRMWARE_SAMPLE")) {
        emit changed();
        return;
    }
    // fwupd starts when asked (D-Bus activation); a computer without it says so
    QDBusConnectionInterface *bi = QDBusConnection::systemBus().interface();
    const QStringList activatable = bi ? bi->activatableServiceNames().value() : QStringList();
    m_service = activatable.contains(fwupd::kService) || (bi && bi->isServiceRegistered(fwupd::kService).value());
    m_loaded = true;
    if (!m_service) {
        emit changed();
        return;
    }
    QString error;
    const QList<QVariantMap> devices = fwupd::callList(QStringLiteral("GetDevices"), {}, &error);
    QList<QVariantMap> history = fwupd::callList(QStringLiteral("GetHistory"), {}, nullptr);
    QHash<QString, QVariantMap> lastOf;   // each part's latest history entry
    for (const QVariantMap &h : history) {
        const QString id = h.value(QStringLiteral("DeviceId")).toString();
        if (!lastOf.contains(id) || h.value(QStringLiteral("Modified")).toLongLong() > lastOf.value(id).value(QStringLiteral("Modified")).toLongLong())
            lastOf.insert(id, h);
    }
    const QString running = m_job.value(QStringLiteral("done")).toBool() ? QString() : m_job.value(QStringLiteral("id")).toString();
    const qint64 dayStart = QDateTime(QDate::currentDate(), QTime(0, 0)).toSecsSinceEpoch();

    QList<QVariantMap> parts;
    m_noUpdates.clear();
    m_releases.clear();
    m_devices.clear();
    for (const QVariantMap &d : devices) {
        const quint64 f = fwupd::flags(d);
        const QString id = d.value(QStringLiteral("DeviceId")).toString();
        if (!(f & (fwupd::Updatable | fwupd::UpdatableHidden))) continue;
        m_devices.insert(id, d);
        const QString kind = kindOf(d);
        QVariantMap p{{QStringLiteral("id"), id},
                      {QStringLiteral("name"), d.value(QStringLiteral("Name")).toString()},
                      {QStringLiteral("vendor"), d.value(QStringLiteral("Vendor")).toString()},
                      {QStringLiteral("version"), d.value(QStringLiteral("Version")).toString()},
                      {QStringLiteral("summary"), d.value(QStringLiteral("Summary")).toString()},
                      {QStringLiteral("kind"), kind},
                      {QStringLiteral("internal"), bool(f & fwupd::Internal)},
                      {QStringLiteral("needsRestart"), bool(f & (fwupd::NeedsReboot | fwupd::NeedsShutdown))},
                      {QStringLiteral("requireAc"), bool(f & fwupd::RequireAc)},
                      {QStringLiteral("affectsDisk"), bool(f & fwupd::AffectsFde) || kind == QLatin1String("uefi") || kind == QLatin1String("dbx")}};
        // The newest update fwupd offers for it (its list is newest first)
        const QList<QVariantMap> ups = (f & fwupd::Updatable) ? fwupd::callList(QStringLiteral("GetUpgrades"), {id}, nullptr) : QList<QVariantMap>();
        QVariant update;
        if (!ups.isEmpty()) {
            const QVariantMap r = ups.first();
            m_releases.insert(id, r);
            const QStringList issues = fwupd::strings(r.value(QStringLiteral("Issues")));
            update = QVariantMap{{QStringLiteral("version"), r.value(QStringLiteral("Version")).toString()},
                                 {QStringLiteral("size"), r.value(QStringLiteral("Size")).toLongLong()},
                                 {QStringLiteral("summary"), r.value(QStringLiteral("Summary")).toString()},
                                 {QStringLiteral("description"), r.value(QStringLiteral("Description")).toString().remove(QRegularExpression(QStringLiteral("<[^>]*>"))).simplified()},
                                 {QStringLiteral("security"), int(issues.size())},
                                 {QStringLiteral("urgency"), r.value(QStringLiteral("Urgency")).toUInt()},
                                 {QStringLiteral("minutes"), int((r.value(QStringLiteral("InstallDuration")).toUInt() + 59) / 60)}};
        }
        p.insert(QStringLiteral("update"), update);
        // Where it stands
        const QVariantMap last = lastOf.value(id);
        const uint lastState = last.value(QStringLiteral("UpdateState")).toUInt();
        const qint64 lastWhen = last.value(QStringLiteral("Modified")).toLongLong();
        const QString mark = id + QLatin1Char(':') + QString::number(lastWhen);
        const uint state = d.value(QStringLiteral("UpdateState")).toUInt();
        QString st = update.isValid() ? QStringLiteral("upd") : QStringLiteral("ok");
        if (id == running) st = QStringLiteral("run");
        else if (state == fwupd::StatePending || state == fwupd::StateNeedsReboot || lastState == fwupd::StatePending || lastState == fwupd::StateNeedsReboot)
            st = QStringLiteral("ready");
        else if ((lastState == fwupd::StateFailed || lastState == fwupd::StateFailedTransient) && !m_dismissed.contains(mark))
            st = QStringLiteral("fail");
        else if (lastState == fwupd::StateSuccess && lastWhen >= dayStart && !update.isValid())
            st = QStringLiteral("done");
        p.insert(QStringLiteral("state"), st);
        p.insert(QStringLiteral("error"), last.value(QStringLiteral("UpdateError")).toString());
        p.insert(QStringLiteral("when"), lastWhen);
        p.insert(QStringLiteral("mark"), mark);
        if (st == QLatin1String("fail") || st == QLatin1String("done") || st == QLatin1String("ready")) {
            const QList<QVariantMap> rel = fwupd::mapList(last.value(QStringLiteral("Release")));
            p.insert(QStringLiteral("triedVersion"), rel.isEmpty() ? QString() : rel.first().value(QStringLiteral("Version")).toString());
        }
        if (!update.isValid() && st == QLatin1String("ok") && !(f & fwupd::Updatable)) m_noUpdates << p.value(QStringLiteral("name")).toString();
        parts << p;
    }
    // Every part with a firmware version, for Hardware's list (the processor's microcode comes
    // with Zirah's packages; parts no maker publishes for say so)
    QList<QVariantMap> listed;
    for (const QVariantMap &d : devices) {
        const QString version = d.value(QStringLiteral("Version")).toString();
        if (version.isEmpty()) continue;
        const quint64 f = fwupd::flags(d);
        const QString id = d.value(QStringLiteral("DeviceId")).toString();
        const QString plugin = d.value(QStringLiteral("Plugin")).toString();
        QString source = QStringLiteral("none");
        if (f & (fwupd::Updatable | fwupd::UpdatableHidden)) source = QStringLiteral("lvfs");
        else if (plugin == QLatin1String("cpu") || plugin == QLatin1String("msr") || plugin == QLatin1String("linux_display")) source = QStringLiteral("zirah");
        const QVariantMap r = m_releases.value(id);
        listed << QVariantMap{{QStringLiteral("id"), id},
                              {QStringLiteral("name"), d.value(QStringLiteral("Name")).toString()},
                              {QStringLiteral("version"), version},
                              {QStringLiteral("kind"), plugin == QLatin1String("cpu") ? QStringLiteral("cpu") : kindOf(d)},
                              {QStringLiteral("source"), source},
                              {QStringLiteral("ready"), r.isEmpty() ? QString() : r.value(QStringLiteral("Version")).toString()}};
    }
    std::stable_sort(listed.begin(), listed.end(), [](const QVariantMap &a, const QVariantMap &b) {
        auto rank = [](const QVariantMap &m) {
            const QString s = m.value(QStringLiteral("source")).toString();
            return s == QLatin1String("lvfs") ? kindRank(m.value(QStringLiteral("kind")).toString()) : s == QLatin1String("zirah") ? 10 : 20;
        };
        return rank(a) < rank(b);
    });
    m_deviceList.clear();
    for (const QVariantMap &m : listed) m_deviceList << m;

    std::stable_sort(parts.begin(), parts.end(), [](const QVariantMap &a, const QVariantMap &b) {
        return kindRank(a.value(QStringLiteral("kind")).toString()) < kindRank(b.value(QStringLiteral("kind")).toString());
    });
    m_parts.clear();
    for (const QVariantMap &p : parts) m_parts << p;

    // Every change, newest first
    std::sort(history.begin(), history.end(), [](const QVariantMap &a, const QVariantMap &b) {
        return a.value(QStringLiteral("Modified")).toLongLong() > b.value(QStringLiteral("Modified")).toLongLong();
    });
    m_history.clear();
    for (const QVariantMap &h : history) {
        const QList<QVariantMap> rel = fwupd::mapList(h.value(QStringLiteral("Release")));
        const uint s = h.value(QStringLiteral("UpdateState")).toUInt();
        m_history << QVariantMap{{QStringLiteral("id"), h.value(QStringLiteral("DeviceId")).toString()},
                                 {QStringLiteral("name"), h.value(QStringLiteral("Name")).toString()},
                                 {QStringLiteral("from"), h.value(QStringLiteral("Version")).toString()},
                                 {QStringLiteral("to"), rel.isEmpty() ? QString() : rel.first().value(QStringLiteral("Version")).toString()},
                                 {QStringLiteral("when"), h.value(QStringLiteral("Modified")).toLongLong()},
                                 {QStringLiteral("created"), h.value(QStringLiteral("Created")).toLongLong()},
                                 {QStringLiteral("state"), s == fwupd::StateSuccess ? QStringLiteral("ok")
                                                          : s == fwupd::StatePending || s == fwupd::StateNeedsReboot ? QStringLiteral("ready")
                                                                                                                    : QStringLiteral("fail")},
                                 {QStringLiteral("error"), h.value(QStringLiteral("UpdateError")).toString()}};
    }

    // When the list last came (the LVFS remote's file)
    m_listTime = 0;
    m_remotes.clear();
    for (const QVariantMap &r : fwupd::callList(QStringLiteral("GetRemotes"), {}, nullptr)) {
        if (!r.value(QStringLiteral("Enabled")).toBool()) continue;
        const QString rid = r.value(QStringLiteral("RemoteId")).toString();
        m_remotes.insert(rid, r);
        if (rid == QLatin1String("lvfs") || rid == QLatin1String("fwupd-tests"))
            m_listTime = std::max<qlonglong>(m_listTime, r.value(QStringLiteral("ModificationTime")).toLongLong());
    }

    // fwupd's security ladder (HSI)
    const QString hsi = fwupd::property(QStringLiteral("HostSecurityId")).toString();   // "HSI:2 (v2.0.20)", "HSI:1! (…)"
    const QRegularExpressionMatch m = QRegularExpression(QStringLiteral("HSI:(\\d)(!?)")).match(hsi);
    QVariantList checks;
    for (const QVariantMap &a : fwupd::callList(QStringLiteral("GetHostSecurityAttrs"), {}, nullptr)) {
        const uint level = a.value(QStringLiteral("HsiLevel")).toUInt();
        const QString aid = a.value(QStringLiteral("AppstreamId")).toString();
        if (aid.isEmpty()) continue;
        checks << QVariantMap{{QStringLiteral("id"), aid},
                              {QStringLiteral("level"), level},
                              {QStringLiteral("ok"), bool(fwupd::flags(a) & fwupd::kAttrSuccess)},
                              {QStringLiteral("words"), attrWords(aid)}};
    }
    m_security = {{QStringLiteral("level"), m.hasMatch() ? m.captured(1).toInt() : -1},
                  {QStringLiteral("runtime"), m.hasMatch() && !m.captured(2).isEmpty()},
                  {QStringLiteral("id"), hsi.section(QLatin1Char(' '), 0, 0)},
                  {QStringLiteral("checks"), checks}};
    emit changed();
}

int Firmware::updateCount() const
{
    int n = 0;
    for (const QVariant &v : m_parts) n += v.toMap().value(QStringLiteral("state")).toString() == QLatin1String("upd");
    return n;
}

QVariantMap Firmware::power() const
{
    if (!m_samplePower.isEmpty()) return m_samplePower;
    int battery = -1;
    bool charger = false, hasBattery = false;
    const QDir dir(QStringLiteral("/sys/class/power_supply"));
    for (const QString &n : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        const QString base = dir.filePath(n) + QLatin1Char('/');
        const QString type = QString::fromLatin1(readSmall(base + QStringLiteral("type"))).trimmed();
        if (type == QLatin1String("Mains") || type == QLatin1String("USB")) {
            if (readSmall(base + QStringLiteral("online")).trimmed() == "1") charger = true;
        } else if (type == QLatin1String("Battery") && readSmall(base + QStringLiteral("scope")).trimmed() != "Device") {
            hasBattery = true;
            bool ok = false;
            const int c = QString::fromLatin1(readSmall(base + QStringLiteral("capacity"))).trimmed().toInt(&ok);
            if (ok) battery = c;
        }
    }
    return {{QStringLiteral("battery"), battery}, {QStringLiteral("charger"), charger || !hasBattery}, {QStringLiteral("hasBattery"), hasBattery}};
}

// Windows starts from this computer too: one of the firmware's start entries is Windows'
bool Firmware::windows() const
{
    if (m_sampleWindows >= 0) return m_sampleWindows == 1;
    const QDir vars(QStringLiteral("/sys/firmware/efi/efivars"));
    for (const QString &n : vars.entryList({QStringLiteral("Boot0*-8be4df61-93ca-11d2-aa0d-00e098032b8c")}, QDir::Files)) {
        const QByteArray v = readSmall(vars.filePath(n));
        if (v.size() < 12) continue;
        // 4 bytes of attributes, then EFI_LOAD_OPTION: attributes (4), path length (2), the description in UTF-16
        const QString desc = QString::fromUtf16(reinterpret_cast<const char16_t *>(v.constData() + 10), (v.size() - 10) / 2);
        if (desc.section(QChar(0), 0, 0).contains(QLatin1String("Windows"))) return true;
    }
    return false;
}

void Firmware::setJob(const QVariantMap &job)
{
    m_job = job;
    emit jobChanged();
}

void Firmware::clearJob()
{
    if (qEnvironmentVariableIsSet("ZIRAH_FIRMWARE_SAMPLE")) return;
    m_job.clear();
    emit jobChanged();
    refresh();
}

void Firmware::restartNow()
{
    // logind lets the person at the computer restart it without a password
    QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("reboot"), QStringLiteral("--no-wall")});
}

void Firmware::lookNow()
{
    if (m_check == QLatin1String("never")) return;
    setJob({{QStringLiteral("kind"), QStringLiteral("look")}});
    auto *p = new QProcess(this);
    p->setProcessChannelMode(QProcess::MergedChannels);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus st) {
        const QString out = QString::fromUtf8(p->readAll()).trimmed();
        p->deleteLater();
        // 2: nothing new (fwupdmgr's "no updates"), fine
        const bool ok = st == QProcess::NormalExit && (code == 0 || code == 2);
        setJob({{QStringLiteral("kind"), QStringLiteral("look")}, {QStringLiteral("done"), true},
                {QStringLiteral("error"), ok ? QString() : tr("fwupd couldn’t get its list: %1").arg(out.section(QLatin1Char('\n'), -1))}});
        refresh();
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        setJob({{QStringLiteral("kind"), QStringLiteral("look")}, {QStringLiteral("done"), true}, {QStringLiteral("error"), tr("fwupd isn’t installed.")}});
    });
    p->start(QStringLiteral("fwupdmgr"), {QStringLiteral("refresh"), QStringLiteral("--force"), QStringLiteral("--no-unreported-check")});
}

void Firmware::setCheck(const QString &how)
{
    runHelper({QStringLiteral("set-check"), how}, {}, QStringLiteral("check"), QString());
}

void Firmware::download(const QString &id, const std::function<void(const QByteArray &)> &then)
{
    const QVariantMap r = m_releases.value(id);
    // Where the cabinet file is: a full address, or one relative to its remote (as fwupd builds it:
    // the remote's FirmwareBaseUri, else the folder of its list)
    QString url;
    for (QString l : fwupd::strings(r.value(QStringLiteral("Locations")))) {
        if (!l.contains(QLatin1String("://"))) {
            const QVariantMap remote = m_remotes.value(r.value(QStringLiteral("RemoteId")).toString());
            const QString base = remote.value(QStringLiteral("FirmwareBaseUri")).toString();
            // (the list's address is "Uri" on the bus; "MetadataUri" in fwupdmgr's words)
            const QString list = remote.value(remote.contains(QStringLiteral("Uri")) ? QStringLiteral("Uri") : QStringLiteral("MetadataUri")).toString();
            // A local remote (a folder of firmware on this computer) has no address, only its list's file
            const QString cache = remote.value(QStringLiteral("FilenameCache")).toString();
            const QString rel = l.startsWith(QLatin1String("./")) ? l.mid(2) : l;
            if (!base.isEmpty()) l = base + QLatin1Char('/') + QFileInfo(l).fileName();
            else if (!list.isEmpty()) l = list.left(list.lastIndexOf(QLatin1Char('/')) + 1) + rel;
            else if (cache.startsWith(QLatin1Char('/')) && !rel.contains(QLatin1String("..")))
                l = QUrl::fromLocalFile(QFileInfo(cache).path() + QLatin1Char('/') + rel).toString();
        }
        if (l.startsWith(QLatin1String("https://")) || l.startsWith(QLatin1String("file://"))) { url = l; break; }
    }
    const QStringList sums = fwupd::checksums(r);
    if (url.isEmpty() || sums.isEmpty()) {
        setJob({{QStringLiteral("id"), id}, {QStringLiteral("kind"), QStringLiteral("download")}, {QStringLiteral("done"), true},
                {QStringLiteral("error"), tr("fwupd’s list doesn’t say where this update is. Look again.")}});
        return;
    }
    setJob({{QStringLiteral("id"), id}, {QStringLiteral("kind"), QStringLiteral("download")}, {QStringLiteral("percent"), 0}});
    QNetworkRequest req{QUrl(url)};
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Zirah firmware updates"));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = m_net.get(req);
    connect(reply, &QNetworkReply::downloadProgress, this, [this, id](qint64 got, qint64 total) {
        if (total > 0) setJob({{QStringLiteral("id"), id}, {QStringLiteral("kind"), QStringLiteral("download")}, {QStringLiteral("percent"), int(got * 100 / total)}});
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, id, sums, then] {
        reply->deleteLater();
        const QByteArray cab = reply->readAll();
        if (reply->error() != QNetworkReply::NoError || cab.isEmpty()) {
            setJob({{QStringLiteral("id"), id}, {QStringLiteral("kind"), QStringLiteral("download")}, {QStringLiteral("done"), true},
                    {QStringLiteral("error"), tr("The update didn’t download: %1").arg(reply->errorString())}});
            return;
        }
        const QString sha256 = QString::fromLatin1(QCryptographicHash::hash(cab, QCryptographicHash::Sha256).toHex());
        const QString sha1 = QString::fromLatin1(QCryptographicHash::hash(cab, QCryptographicHash::Sha1).toHex());
        if (!sums.contains(sha256) && !sums.contains(sha1)) {
            setJob({{QStringLiteral("id"), id}, {QStringLiteral("kind"), QStringLiteral("download")}, {QStringLiteral("done"), true},
                    {QStringLiteral("error"), tr("The file that came isn’t the one fwupd’s list names, so it wasn’t used.")}});
            return;
        }
        then(cab);
    });
}

void Firmware::update(const QString &id)
{
    download(id, [this, id](const QByteArray &cab) { runHelper({QStringLiteral("install"), id}, cab, QStringLiteral("install"), id); });
}

void Firmware::restartUpdate(const QString &id, const QString &pin)
{
    QByteArray first = pin.toUtf8();
    download(id, [this, id, first](const QByteArray &cab) mutable {
        runHelper({QStringLiteral("restart-update"), id}, first + '\n' + cab, QStringLiteral("restart"), id);
        first.fill('\0');
    });
}

void Firmware::sendReport()
{
    runHelper({QStringLiteral("send-report")}, {}, QStringLiteral("report"), QString());
}

void Firmware::runHelper(const QStringList &args, const QByteArray &input, const QString &kind, const QString &id)
{
    setJob({{QStringLiteral("id"), id}, {QStringLiteral("kind"), kind}, {QStringLiteral("percent"), 0}, {QStringLiteral("status"), QStringLiteral("asking")}});
    auto *p = new QProcess(this);
    auto lines = std::make_shared<QByteArray>();
    connect(p, &QProcess::readyReadStandardOutput, this, [this, p, lines, kind, id] {
        lines->append(p->readAllStandardOutput());
        int nl;
        while ((nl = int(lines->indexOf('\n'))) >= 0) {
            const QJsonObject o = QJsonDocument::fromJson(lines->left(nl)).object();
            lines->remove(0, nl + 1);
            if (o.isEmpty()) continue;
            QVariantMap j = m_job;
            if (o.contains(QLatin1String("status"))) j.insert(QStringLiteral("status"), o.value(QLatin1String("status")).toString());
            if (o.contains(QLatin1String("percent"))) j.insert(QStringLiteral("percent"), o.value(QLatin1String("percent")).toInt());
            if (o.contains(QLatin1String("request"))) {
                j.insert(QStringLiteral("request"), o.value(QLatin1String("request")).toString());
                j.insert(QStringLiteral("message"), o.value(QLatin1String("message")).toString());
            }
            if (o.contains(QLatin1String("pass"))) j.insert(QStringLiteral("pass"), o.value(QLatin1String("pass")).toString());
            if (o.value(QLatin1String("restarting")).toBool()) j.insert(QStringLiteral("status"), QStringLiteral("restarting"));
            setJob(j);
        }
    });
    connect(p, &QProcess::finished, this, [this, p, kind, id](int code, QProcess::ExitStatus st) {
        const QString err = QString::fromUtf8(p->readAllStandardError()).trimmed().section(QLatin1Char('\n'), -1);
        p->deleteLater();
        QVariantMap j = m_job;
        j.insert(QStringLiteral("done"), true);
        j.insert(QStringLiteral("code"), code);
        if (st != QProcess::NormalExit || code != 0) {
            // pkexec: 126 the password card was dismissed, 127 not allowed
            j.insert(QStringLiteral("error"), code == 126 || code == 127 ? QString() : (err.isEmpty() ? tr("It didn’t work.") : err));
            j.insert(QStringLiteral("cancelled"), code == 126 || code == 127);
        }
        setJob(j);
        if (kind == QLatin1String("check")) readCheck();
        refresh();
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        QVariantMap j = m_job;
        j.insert(QStringLiteral("done"), true);
        j.insert(QStringLiteral("error"), tr("pkexec isn’t there."));
        setJob(j);
    });
    p->start(QStringLiteral("pkexec"), QStringList{kHelper} + args);
    if (!input.isEmpty()) p->write(input);
    p->closeWriteChannel();
}

QString Firmware::reportText(const QString &id) const
{
    QStringList lines;
    lines << tr("Firmware update report (Zirah)") << QString();
    const QVariantMap d = m_devices.value(id);
    for (const QVariant &v : m_history) {
        const QVariantMap h = v.toMap();
        if (!id.isEmpty() && h.value(QStringLiteral("id")).toString() != id) continue;
        lines << tr("%1: %2 → %3, %4").arg(h.value(QStringLiteral("name")).toString(), h.value(QStringLiteral("from")).toString(),
                                            h.value(QStringLiteral("to")).toString(),
                                            QDateTime::fromSecsSinceEpoch(h.value(QStringLiteral("when")).toLongLong()).toString(Qt::ISODate));
        lines << tr("  Result: %1").arg(h.value(QStringLiteral("state")).toString());
        if (!h.value(QStringLiteral("error")).toString().isEmpty()) lines << tr("  The firmware’s words: %1").arg(h.value(QStringLiteral("error")).toString());
    }
    lines << QString() << tr("Part: %1 (%2), plugin %3").arg(d.value(QStringLiteral("Name")).toString(), d.value(QStringLiteral("Vendor")).toString(),
                                                          d.value(QStringLiteral("Plugin")).toString());
    lines << tr("fwupd %1, security level %2").arg(fwupd::property(QStringLiteral("DaemonVersion")).toString(), m_security.value(QStringLiteral("id")).toString());
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

void Firmware::dismiss(const QString &id)
{
    for (const QVariant &v : m_parts) {
        const QVariantMap p = v.toMap();
        if (p.value(QStringLiteral("id")).toString() == id) m_dismissed.insert(p.value(QStringLiteral("mark")).toString());
    }
    QDir().mkpath(QFileInfo(dismissedPath()).path());
    QFile f(dismissedPath());
    if (f.open(QIODevice::WriteOnly)) f.write(QStringList(m_dismissed.values()).join(QLatin1Char('\n')).toUtf8());
    refresh();
}
