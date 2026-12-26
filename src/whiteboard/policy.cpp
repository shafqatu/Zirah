#include "policy.h"
#include "oldnames.h"

#include <QCoreApplication>
#include <QFile>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <utility>
#ifdef Q_OS_MACOS
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace Wb
{
namespace
{
#ifdef Q_OS_MACOS
QVariant fromCF(CFTypeRef v)
{
    if (!v) return {};
    const CFTypeID type = CFGetTypeID(v);
    if (type == CFBooleanGetTypeID()) return bool(CFBooleanGetValue(static_cast<CFBooleanRef>(v)));
    if (type == CFNumberGetTypeID()) {
        double d = 0;
        CFNumberGetValue(static_cast<CFNumberRef>(v), kCFNumberDoubleType, &d);
        return d;
    }
    if (type == CFStringGetTypeID()) return QString::fromCFString(static_cast<CFStringRef>(v));
    if (type == CFArrayGetTypeID()) {
        QVariantList out;
        const auto array = static_cast<CFArrayRef>(v);
        for (CFIndex i = 0; i < CFArrayGetCount(array); ++i) out << fromCF(CFArrayGetValueAtIndex(array, i));
        return out;
    }
    return QStringLiteral("(a kind of value Whiteboard doesn't read)");
}

// What a configuration profile forces for `name` (org.zirah.Whiteboard)
QVariantMap readProfile(const char *name)
{
    QVariantMap out;
    const CFStringRef domain = QString::fromLatin1(name).toCFString();
    CFPreferencesAppSynchronize(domain);
    for (const QString &key : Policy::keys()) {
        const CFStringRef k = key.toCFString();
        if (CFPreferencesAppValueIsForced(k, domain)) {
            const CFPropertyListRef v = CFPreferencesCopyAppValue(k, domain);
            out.insert(key, fromCF(v));
            if (v) CFRelease(v);
        }
        CFRelease(k);
    }
    CFRelease(domain);
    return out;
}
#endif

// A yes or no; anything else is `strict`, and noted
bool boolOf(const QVariant &v, bool strict, const QString &key, QStringList &problems)
{
    if (v.typeId() == QMetaType::Bool) return v.toBool();
    if (v.typeId() == QMetaType::Double || v.typeId() == QMetaType::Int || v.typeId() == QMetaType::LongLong) return v.toDouble() != 0;
    const QString s = v.toString().trimmed().toLower();
    if (s == QLatin1String("true") || s == QLatin1String("yes") || s == QLatin1String("on") || s == QLatin1String("1")) return true;
    if (s == QLatin1String("false") || s == QLatin1String("no") || s == QLatin1String("off") || s == QLatin1String("0")) return false;
    problems << QStringLiteral("%1: \"%2\" isn't true or false, so it counts as %3").arg(key, v.toString(), strict ? "true" : "false");
    return strict;
}

int intOf(const QVariant &v, int strict, int low, int high, const QString &key, QStringList &problems)
{
    bool ok = false;
    const double d = v.typeId() == QMetaType::QString ? v.toString().trimmed().toDouble(&ok) : v.toDouble(&ok);
    if (!ok || !std::isfinite(d)) {
        problems << QStringLiteral("%1: \"%2\" isn't a number, so it counts as %3").arg(key, v.toString()).arg(strict);
        return strict;
    }
    return std::clamp(int(std::round(d)), low, high);
}

QStringList listOf(const QVariant &v)
{
    QStringList out;
    if (v.typeId() == QMetaType::QVariantList || v.typeId() == QMetaType::QStringList) {
        for (const QVariant &x : v.toList()) out << x.toString().split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts);
    } else {
        out = v.toString().split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts);
    }
    return out;
}

// Certificate authorities: PEM text whole, or files (whose paths may have spaces) between commas
QStringList certItemsOf(const QVariant &v)
{
    QStringList in;
    if (v.typeId() == QMetaType::QVariantList || v.typeId() == QMetaType::QStringList)
        for (const QVariant &x : v.toList()) in << x.toString();
    else in << v.toString();
    QStringList out;
    for (const QString &s : in) {
        if (s.contains(QLatin1String("-----BEGIN"))) out << s;
        else
            for (const QString &p : s.split(QRegularExpression(QStringLiteral("[,;]")), Qt::SkipEmptyParts))
                if (!p.trimmed().isEmpty()) out << p.trimmed();
    }
    return out;
}

// An IPv6 address that is really IPv4 (::ffff:10.1.2.3, as a socket listening
// on both may say) as IPv4
QHostAddress plain(const QHostAddress &a)
{
    bool ok = false;
    const quint32 v4 = a.toIPv4Address(&ok);
    return ok ? QHostAddress(v4) : a;
}
}

std::pair<QVariantMap, QString> Policy::withOld(QVariantMap now, const QString &nowFrom, const QVariantMap &old, const QString &oldFrom)
{
    const bool anyNew = !now.isEmpty();
    bool usedOld = false;
    for (auto it = old.cbegin(); it != old.cend(); ++it)
        if (!now.contains(it.key())) {
            now.insert(it.key(), it.value());
            usedOld = true;
        }
    if (!usedOld) return {now, nowFrom};
    return {now, anyNew ? nowFrom + QStringLiteral(" and ") + oldFrom : oldFrom};
}

Policy::Policy(QObject *parent) : QObject(parent)
{
    reload();
}

Policy *Policy::instance()
{
    static Policy *p = new Policy(QCoreApplication::instance());
    return p;
}

const QStringList &Policy::keys()
{
    static const QStringList k{QStringLiteral("AllowSharing"),    QStringLiteral("AllowJoining"),     QStringLiteral("GuestsCanEdit"),
                               QStringLiteral("GuestsCanKeepCopy"), QStringLiteral("MaxGuests"),      QStringLiteral("SharingTimeLimit"),
                               QStringLiteral("AllowedNetworks"),  QStringLiteral("UseAccountName"),   QStringLiteral("AllowAI"),
                               QStringLiteral("GuestWatermark"),   QStringLiteral("RequireVerifiedGuests"),
                               QStringLiteral("TrustedCertificateAuthority")};
    return k;
}

QVariantMap Policy::readConf(const QByteArray &text)
{
    QVariantMap out;
    for (const QByteArray &raw : text.split('\n')) {
        const QString line = QString::fromUtf8(raw).trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char(';')) || line.startsWith(QLatin1Char('[')))
            continue;
        const qsizetype eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        QString value = line.mid(eq + 1).trimmed();
        const qsizetype note = value.indexOf(QRegularExpression(QStringLiteral("\\s#")));
        if (note >= 0) value = value.left(note).trimmed();
        out.insert(line.left(eq).trimmed(), value);   // a later line wins
    }
    return out;
}

void Policy::reload()
{
    if (m_testing) return;
    // Settings an organization gave before Ferrix became Zirah stay in force: under
    // the old name, each one the new name doesn't also give
#ifdef Q_OS_MACOS
    const auto [values, from] = withOld(readProfile(kDomain), QStringLiteral("a configuration profile (%1)").arg(QLatin1String(kDomain)),
                                        readProfile(OldNames::kPolicyDomain), QStringLiteral("a configuration profile (%1)").arg(QLatin1String(OldNames::kPolicyDomain)));
#else
    auto read = [](const char *path) {
        QFile f(QString::fromLatin1(path));
        return f.open(QIODevice::ReadOnly) ? readConf(f.read(64 * 1024)) : QVariantMap();
    };
    const auto [values, from] = withOld(read(kFile), QString::fromLatin1(kFile), read(OldNames::kPolicyFile), QString::fromLatin1(OldNames::kPolicyFile));
#endif
    apply(values, from);
}

void Policy::setForTest(const QVariantMap &values)
{
    m_testing = !values.isEmpty();
    m_minuteMs = values.value(QStringLiteral("_minuteMs"), 60000).toLongLong();
    if (m_testing) apply(values, QStringLiteral("the self-test"));
    else reload();
}

void Policy::apply(const QVariantMap &given, const QString &source)
{
    // Each key by its own name, whatever its case; anything else noted
    QVariantMap values;
    QStringList problems;
    for (auto it = given.cbegin(); it != given.cend(); ++it) {
        if (it.key().startsWith(QLatin1Char('_'))) continue;
        const auto known = std::find_if(keys().cbegin(), keys().cend(), [&](const QString &k) { return k.compare(it.key(), Qt::CaseInsensitive) == 0; });
        if (known == keys().cend()) problems << QStringLiteral("%1: not a setting Whiteboard knows, so it does nothing").arg(it.key());
        else values.insert(*known, it.value());
    }
    auto has = [&](const char *k) { return values.contains(QLatin1String(k)); };
    auto get = [&](const char *k) { return values.value(QLatin1String(k)); };
    const QString k0 = QStringLiteral("AllowSharing"), k1 = QStringLiteral("AllowJoining"), k2 = QStringLiteral("GuestsCanEdit"),
                  k3 = QStringLiteral("GuestsCanKeepCopy"), k4 = QStringLiteral("MaxGuests"), k5 = QStringLiteral("SharingTimeLimit"),
                  k6 = QStringLiteral("AllowedNetworks"), k7 = QStringLiteral("UseAccountName");

    m_allowSharing = !has("AllowSharing") || boolOf(get("AllowSharing"), false, k0, problems);
    m_allowJoining = !has("AllowJoining") || boolOf(get("AllowJoining"), false, k1, problems);
    m_editFixed = has("GuestsCanEdit");
    m_canEdit = m_editFixed ? boolOf(get("GuestsCanEdit"), false, k2, problems) : true;
    m_keepFixed = has("GuestsCanKeepCopy");
    m_canKeep = m_keepFixed && boolOf(get("GuestsCanKeepCopy"), false, k3, problems);
    m_maxGuests = has("MaxGuests") ? intOf(get("MaxGuests"), 1, 1, 64, k4, problems) : 0;
    m_timeLimit = has("SharingTimeLimit") ? intOf(get("SharingTimeLimit"), 5, 0, 7 * 24 * 60, k5, problems) : 0;
    m_networksLimited = has("AllowedNetworks");
    m_networks.clear();
    if (m_networksLimited) {
        for (const QString &n : listOf(get("AllowedNetworks"))) {
            // A plain address is a network of one
            auto subnet = QHostAddress::parseSubnet(n);
            if (subnet.first.isNull() && !QHostAddress(n).isNull()) {
                const QHostAddress a(n);
                subnet = {a, a.protocol() == QAbstractSocket::IPv4Protocol ? 32 : 128};
            }
            if (subnet.first.isNull()) problems << QStringLiteral("%1: \"%2\" isn't a network (like 10.0.0.0/8), so it's left out").arg(k6, n);
            else m_networks << std::pair{plain(subnet.first), subnet.first.protocol() == QAbstractSocket::IPv6Protocol && plain(subnet.first) != subnet.first ? subnet.second - 96 : subnet.second};
        }
    }
    m_accountName = has("UseAccountName") && boolOf(get("UseAccountName"), true, k7, problems);
    // AI apps (aibridge.h): off when set so, or set to something unreadable
    m_allowAI = !has("AllowAI") || boolOf(get("AllowAI"), false, QStringLiteral("AllowAI"), problems);
    // Guests' names on what they see (share.h): forced on when set so
    m_watermark = has("GuestWatermark") && boolOf(get("GuestWatermark"), true, QStringLiteral("GuestWatermark"), problems);
    m_requireVerified = has("RequireVerifiedGuests") && boolOf(get("RequireVerifiedGuests"), true, QStringLiteral("RequireVerifiedGuests"), problems);
    // The organization's certificate authorities: PEM files, or the PEM itself
    m_trustedCAs.clear();
    if (has("TrustedCertificateAuthority")) {
        for (const QString &item : certItemsOf(get("TrustedCertificateAuthority"))) {
            QByteArray pem = item.toUtf8();
            if (!item.contains(QLatin1String("-----BEGIN"))) {
                QFile f(item);
                if (!f.open(QIODevice::ReadOnly)) {
                    problems << QStringLiteral("TrustedCertificateAuthority: \"%1\" can't be read").arg(item);
                    continue;
                }
                pem = f.readAll();
            }
            const QList<QSslCertificate> certs = QSslCertificate::fromData(pem, QSsl::Pem);
            if (certs.isEmpty()) problems << QStringLiteral("TrustedCertificateAuthority: \"%1\" has no certificate in it").arg(item.left(60));
            m_trustedCAs << certs;
        }
    }
    if (m_requireVerified && m_trustedCAs.isEmpty())
        problems << QStringLiteral("RequireVerifiedGuests: no TrustedCertificateAuthority to check guests' certificates against, so no one can join");
    m_values = values;
    m_source = source;
    m_problems = problems;
    emit changed();
}

bool Policy::allows(const QHostAddress &address) const
{
    if (!m_networksLimited) return true;
    const QHostAddress a = plain(address);
    return std::any_of(m_networks.cbegin(), m_networks.cend(), [&](const auto &n) { return a.isInSubnet(n.first, n.second); });
}

QStringList Policy::allowedOf(const QStringList &addresses) const
{
    QStringList out;
    for (const QString &a : addresses)
        if (allows(QHostAddress(a))) out << a;
    return out;
}

QString Policy::describe() const
{
    QString out;
    if (m_values.isEmpty()) {
        out = QStringLiteral("No organization settings: each person decides.\n(Looked for %1.)\n").arg(m_source);
    } else {
        out = QStringLiteral("Organization settings, from %1:\n").arg(m_source);
        for (const QString &k : keys()) {
            if (!m_values.contains(k)) continue;
            const QVariant v = m_values.value(k);
            out += QStringLiteral("  %1 = %2\n").arg(k, -18).arg(v.typeId() == QMetaType::QVariantList ? listOf(v).join(QStringLiteral(", ")) : v.toString());
        }
        out += QStringLiteral("In force:\n");
        out += QStringLiteral("  sharing boards from here: %1\n").arg(m_allowSharing ? "allowed" : "off");
        out += QStringLiteral("  joining others' boards:   %1\n").arg(m_allowJoining ? "allowed" : "off");
        out += QStringLiteral("  guests may change boards: %1\n").arg(m_editFixed ? (m_canEdit ? "yes, always" : "never") : "the person sharing decides");
        out += QStringLiteral("  guests may keep a copy:   %1\n").arg(m_keepFixed ? (m_canKeep ? "yes, always" : "never") : "the person sharing decides");
        out += QStringLiteral("  people on a board:        %1\n").arg(m_maxGuests ? QStringLiteral("at most %1").arg(m_maxGuests) : QStringLiteral("up to 64"));
        out += QStringLiteral("  sharing stops after:      %1\n").arg(m_timeLimit ? QStringLiteral("%1 minutes").arg(m_timeLimit) : QStringLiteral("no limit"));
        QStringList nets;
        for (const auto &[a, bits] : m_networks) nets << QStringLiteral("%1/%2").arg(a.toString()).arg(bits);
        out += QStringLiteral("  networks:                 %1\n").arg(!m_networksLimited ? QStringLiteral("any") : nets.isEmpty() ? QStringLiteral("none") : nets.join(QStringLiteral(", ")));
        out += QStringLiteral("  names on shared boards:   %1\n").arg(m_accountName ? "the computer account's" : "as typed");
        out += QStringLiteral("  AI apps on the board:     %1\n").arg(m_allowAI ? "allowed" : "off");
        out += QStringLiteral("  guests' names on screen:  %1\n").arg(m_watermark ? "always" : "the person sharing decides");
        out += QStringLiteral("  guests must be verified:  %1\n").arg(m_requireVerified ? QStringLiteral("yes (%1 authorities)").arg(m_trustedCAs.size()) : QStringLiteral("no"));
    }
    for (const QString &p : m_problems) out += QStringLiteral("Problem: %1\n").arg(p);
    return out;
}
}
