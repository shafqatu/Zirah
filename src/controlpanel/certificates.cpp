#include "certificates.h"

#include "sysfacts.h"

#include <openssl/bio.h>
#include <openssl/bn.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/pkcs12.h>
#include <openssl/provider.h>
#include <openssl/rand.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QTimeZone>

#include <sys/stat.h>

#include <algorithm>
#include <memory>
#include <vector>

namespace
{
// ---- owning wrappers, so every early return frees what it made ------------------
struct X509Free { void operator()(X509 *x) const { X509_free(x); } };
struct PkeyFree { void operator()(EVP_PKEY *k) const { EVP_PKEY_free(k); } };
struct BioFree { void operator()(BIO *b) const { BIO_free_all(b); } };
struct ReqFree { void operator()(X509_REQ *r) const { X509_REQ_free(r); } };
struct P12Free { void operator()(PKCS12 *p) const { PKCS12_free(p); } };
struct NameFree { void operator()(X509_NAME *n) const { X509_NAME_free(n); } };
struct StoreFree { void operator()(X509_STORE *s) const { X509_STORE_free(s); } };
struct StoreCtxFree { void operator()(X509_STORE_CTX *s) const { X509_STORE_CTX_free(s); } };
struct StackFree { void operator()(STACK_OF(X509) *s) const { sk_X509_pop_free(s, X509_free); } };
struct ExtStackFree { void operator()(STACK_OF(X509_EXTENSION) *s) const { sk_X509_EXTENSION_pop_free(s, X509_EXTENSION_free); } };
struct BnFree { void operator()(BIGNUM *b) const { BN_free(b); } };
using X509Ptr = std::unique_ptr<X509, X509Free>;
using PkeyPtr = std::unique_ptr<EVP_PKEY, PkeyFree>;
using BioPtr = std::unique_ptr<BIO, BioFree>;
using ReqPtr = std::unique_ptr<X509_REQ, ReqFree>;
using P12Ptr = std::unique_ptr<PKCS12, P12Free>;
using NamePtr = std::unique_ptr<X509_NAME, NameFree>;
using StorePtr = std::unique_ptr<X509_STORE, StoreFree>;
using StoreCtxPtr = std::unique_ptr<X509_STORE_CTX, StoreCtxFree>;
using StackPtr = std::unique_ptr<STACK_OF(X509), StackFree>;
using ExtStackPtr = std::unique_ptr<STACK_OF(X509_EXTENSION), ExtStackFree>;
using BnPtr = std::unique_ptr<BIGNUM, BnFree>;

BioPtr memBio(const QByteArray &bytes) { return BioPtr(BIO_new_mem_buf(bytes.constData(), int(bytes.size()))); }
QByteArray bioBytes(BIO *b)
{
    char *data = nullptr;
    const long n = BIO_get_mem_data(b, &data);
    return n > 0 ? QByteArray(data, n) : QByteArray();
}

// ---- files ----------------------------------------------------------------------
QString storeBase() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/zirah/certificates"; }
const char *kSystemBundle = "/etc/ssl/certs/ca-certificates.crt";

QByteArray readFile(const QString &path, qint64 limit = 1024 * 1024)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.read(limit);
}

bool makePrivateDir(const QString &path)
{
    if (!QDir().mkpath(path)) return false;
    return ::chmod(QFile::encodeName(path).constData(), 0700) == 0;
}

bool ensureStore()
{
    const QString b = storeBase();
    for (const char *sub : {"", "/yours", "/people", "/authorities", "/distrusted"})
        if (!makePrivateDir(b + sub)) return false;
    return true;
}

// Secret files are made 0600 before anything is written to them.
bool writeFile(const QString &path, const QByteArray &data, bool secret = false)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    if (secret) f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(data);
    if (!f.commit()) return false;
    if (secret) ::chmod(QFile::encodeName(path).constData(), 0600);
    return true;
}

QJsonObject readMeta(const QString &dir) { return QJsonDocument::fromJson(readFile(dir + "/meta.json", 64 * 1024)).object(); }
bool writeMeta(const QString &dir, const QJsonObject &meta) { return writeFile(dir + "/meta.json", QJsonDocument(meta).toJson()); }

// Ids come back from QML: only plain names, never a path
bool safeId(const QString &id)
{
    static const QRegularExpression ok("^[A-Za-z0-9][A-Za-z0-9._-]{0,80}$");
    return ok.match(id).hasMatch();
}
bool isFingerprint(const QString &s)
{
    static const QRegularExpression hex("^[0-9a-f]{64}$");
    return hex.match(s).hasMatch();
}

QString newId()
{
    return QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss") + "-"
           + QString::number(QRandomGenerator::global()->bounded(0x10000), 16).rightJustified(4, '0');
}

QString slug(const QString &name)
{
    QString s = name.toLower();
    s.replace(QRegularExpression("[^a-z0-9]+"), "-");
    s = s.mid(0, 40);
    while (s.startsWith('-')) s.remove(0, 1);
    while (s.endsWith('-')) s.chop(1);
    return s.isEmpty() ? QStringLiteral("certificate") : s;
}

// A new file in Documents that doesn't replace anything
QString uniqueOut(const QString &stem, const QString &ext)
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (dir.isEmpty()) dir = QDir::homePath();
    QDir().mkpath(dir);
    QString path = dir + "/" + stem + "." + ext;
    for (int n = 2; QFileInfo::exists(path); ++n) path = dir + "/" + stem + "-" + QString::number(n) + "." + ext;
    return path;
}

// ---- reading certificates ----------------------------------------------------------
QDateTime fromAsn1(const ASN1_TIME *t)
{
    if (!t) return {};
    struct tm tm{};
    if (!ASN1_TIME_to_tm(t, &tm)) return {};
    return QDateTime(QDate(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday), QTime(tm.tm_hour, tm.tm_min, tm.tm_sec), QTimeZone::UTC);
}

QString nameEntry(const X509_NAME *name, int nid)
{
    if (!name) return {};
    const int i = X509_NAME_get_index_by_NID(name, nid, -1);
    if (i < 0) return {};
    const ASN1_STRING *s = X509_NAME_ENTRY_get_data(X509_NAME_get_entry(name, i));
    unsigned char *utf8 = nullptr;
    const int n = ASN1_STRING_to_UTF8(&utf8, s);
    if (n < 0) return {};
    const QString out = QString::fromUtf8(reinterpret_cast<const char *>(utf8), n);
    OPENSSL_free(utf8);
    return out;
}

QStringList emailsOf(X509 *cert)
{
    QStringList out;
    if (auto *names = static_cast<GENERAL_NAMES *>(X509_get_ext_d2i(cert, NID_subject_alt_name, nullptr, nullptr))) {
        for (int i = 0; i < sk_GENERAL_NAME_num(names); ++i) {
            const GENERAL_NAME *g = sk_GENERAL_NAME_value(names, i);
            if (g->type != GEN_EMAIL) continue;
            const ASN1_IA5STRING *s = g->d.rfc822Name;
            out << QString::fromLatin1(reinterpret_cast<const char *>(ASN1_STRING_get0_data(s)), ASN1_STRING_length(s)).toLower();
        }
        GENERAL_NAMES_free(names);
    }
    const QString subjectEmail = nameEntry(X509_get_subject_name(cert), NID_pkcs9_emailAddress).toLower();
    if (!subjectEmail.isEmpty() && !out.contains(subjectEmail)) out << subjectEmail;
    return out;
}

QString commonName(X509 *cert)
{
    const X509_NAME *n = X509_get_subject_name(cert);
    for (int nid : {NID_commonName, NID_organizationName, NID_organizationalUnitName, NID_pkcs9_emailAddress}) {
        const QString v = nameEntry(n, nid);
        if (!v.isEmpty()) return v;
    }
    const QStringList e = emailsOf(cert);
    return e.isEmpty() ? QObject::tr("Unnamed certificate") : e.first();
}
QString organisation(X509 *cert) { return nameEntry(X509_get_subject_name(cert), NID_organizationName); }
QString issuerName(X509 *cert)
{
    const X509_NAME *n = X509_get_issuer_name(cert);
    const QString cn = nameEntry(n, NID_commonName);
    return cn.isEmpty() ? nameEntry(n, NID_organizationName) : cn;
}

QString fingerprint(X509 *cert)
{
    unsigned char md[EVP_MAX_MD_SIZE];
    unsigned int len = 0;
    if (!X509_digest(cert, EVP_sha256(), md, &len)) return {};
    return QByteArray(reinterpret_cast<const char *>(md), int(len)).toHex();
}
QString spacedHex(const QString &hex, QChar sep = ' ')
{
    QStringList pairs;
    for (int i = 0; i + 1 < hex.size(); i += 2) pairs << hex.mid(i, 2).toUpper();
    return pairs.join(sep);
}
QString serialOf(X509 *cert)
{
    BnPtr bn(ASN1_INTEGER_to_BN(X509_get0_serialNumber(cert), nullptr));
    if (!bn) return {};
    char *hex = BN_bn2hex(bn.get());
    QString s = QString::fromLatin1(hex);
    OPENSSL_free(hex);
    if (s.size() % 2) s.prepend('0');
    return spacedHex(s.toLower(), ':');
}

// Its own issuer (names and key ids match). X509_check_issued() would also
// want the right to sign certificates, which a person's own certificate lacks.
bool selfSigned(X509 *cert) { return X509_self_signed(cert, 0) == 1; }
bool isCa(X509 *cert) { return X509_check_ca(cert) > 0; }

QString keyText(EVP_PKEY *key)
{
    if (!key) return QObject::tr("Unknown");
    const int id = EVP_PKEY_get_base_id(key);
    if (id == EVP_PKEY_RSA || id == EVP_PKEY_RSA_PSS) return QStringLiteral("RSA %1").arg(EVP_PKEY_get_bits(key));
    if (id == EVP_PKEY_ED25519) return QStringLiteral("Ed25519");
    if (id == EVP_PKEY_ED448) return QStringLiteral("Ed448");
    if (id == EVP_PKEY_EC) {
        char group[64] = {};
        size_t len = 0;
        if (EVP_PKEY_get_group_name(key, group, sizeof group, &len)) {
            const QString g = QString::fromLatin1(group);
            if (g == "prime256v1" || g == "P-256") return QStringLiteral("ECDSA P-256");
            if (g == "secp384r1" || g == "P-384") return QStringLiteral("ECDSA P-384");
            if (g == "secp521r1" || g == "P-521") return QStringLiteral("ECDSA P-521");
            return QStringLiteral("ECDSA %1").arg(g);
        }
        return QStringLiteral("ECDSA %1").arg(EVP_PKEY_get_bits(key));
    }
    return QStringLiteral("%1 bits").arg(EVP_PKEY_get_bits(key));
}

// Every certificate in PEM text, or one in DER
std::vector<X509Ptr> readCerts(const QByteArray &bytes)
{
    std::vector<X509Ptr> out;
    if (bytes.contains("-----BEGIN")) {
        BioPtr bio = memBio(bytes);
        while (X509 *x = PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr)) out.emplace_back(x);
        ERR_clear_error();
    } else if (!bytes.isEmpty()) {
        const unsigned char *p = reinterpret_cast<const unsigned char *>(bytes.constData());
        if (X509 *x = d2i_X509(nullptr, &p, long(bytes.size()))) out.emplace_back(x);
        ERR_clear_error();
    }
    return out;
}

QByteArray toPem(X509 *cert)
{
    BioPtr b(BIO_new(BIO_s_mem()));
    PEM_write_bio_X509(b.get(), cert);
    return bioBytes(b.get());
}
QByteArray keyToPem(EVP_PKEY *key)
{
    BioPtr b(BIO_new(BIO_s_mem()));
    PEM_write_bio_PrivateKey(b.get(), key, nullptr, nullptr, 0, nullptr, nullptr);   // PKCS#8
    return bioBytes(b.get());
}
PkeyPtr readKey(const QByteArray &pem, const QByteArray &password = {})
{
    if (pem.isEmpty()) return {};
    BioPtr bio = memBio(pem);
    QByteArray pass = password;
    pass.append('\0');
    PkeyPtr k(PEM_read_bio_PrivateKey(bio.get(), nullptr, nullptr, pass.data()));
    ERR_clear_error();
    return k;
}

QString dateText(const QDateTime &d) { return QLocale().toString(d.toLocalTime().date(), "d MMMM yyyy"); }

QString tileColor(const QString &seed)
{
    static const char *palette[] = {"#2563EB", "#7C3AED", "#0F766E", "#DB2777", "#B45309", "#475569", "#0891B2", "#65A30D"};
    return QString::fromLatin1(palette[qHash(seed) % 8]);
}

struct Validity
{
    QString text, kind;   // kind: ok, warn, bad
    double used = 0;
    qint64 daysLeft = 0;
};
Validity validityOf(X509 *cert, bool longForm)
{
    Validity v;
    const QDateTime from = fromAsn1(X509_get0_notBefore(cert)), to = fromAsn1(X509_get0_notAfter(cert));
    const QDateTime now = QDateTime::currentDateTimeUtc();
    v.daysLeft = now.daysTo(to);
    const qint64 total = qMax<qint64>(1, from.secsTo(to));
    v.used = qBound(0.0, double(from.secsTo(now)) / double(total), 1.0);
    if (now < from) {
        v.text = QObject::tr("Not valid until %1").arg(dateText(from));
        v.kind = "warn";
    } else if (now > to) {
        v.text = QObject::tr("Expired on %1").arg(dateText(to));
        v.kind = "bad";
    } else if (v.daysLeft < 30) {
        v.text = v.daysLeft < 1 ? QObject::tr("Expires today: renew it")
                 : v.daysLeft == 1 ? QObject::tr("Expires tomorrow: renew it")
                                   : QObject::tr("Expires in %1 days: renew it").arg(QLocale().toString(v.daysLeft));
        v.kind = "warn";
    } else {
        v.text = longForm ? QObject::tr("Valid from %1 to %2 · %3").arg(dateText(from), dateText(to),
                                                                    zirah::plural(v.daysLeft, QObject::tr("%1 day left"), QObject::tr("%1 days left")))
                          : QObject::tr("Valid until %1").arg(dateText(to));
        v.kind = "ok";
    }
    return v;
}

// ---- purposes ------------------------------------------------------------------------
QString purposesText(const QStringList &p)
{
    QStringList parts;
    const bool sign = p.contains("email-sign"), encrypt = p.contains("email-encrypt");
    if (sign && encrypt) parts << QObject::tr("Signs and encrypts mail");
    else if (sign) parts << QObject::tr("Signs mail");
    else if (encrypt) parts << QObject::tr("Encrypts mail");
    if (p.contains("doc-sign")) parts << QObject::tr("signs documents");
    if (p.contains("client-auth")) parts << QObject::tr("logs in to sites and networks");
    if (parts.isEmpty()) return QObject::tr("For any use");
    parts[0][0] = parts[0][0].toUpper();
    return parts.join(", ");
}

// What a certificate someone else made may be used for
QStringList purposesOf(X509 *cert)
{
    const uint32_t eku = X509_get_extended_key_usage(cert);   // UINT32_MAX when there is none
    const uint32_t ku = X509_get_key_usage(cert);
    const bool anyEku = eku == UINT32_MAX;
    QStringList out;
    if ((anyEku || (eku & XKU_SMIME)) && !emailsOf(cert).isEmpty()) out << "email-sign" << "email-encrypt";
    if (ku == UINT32_MAX || (ku & (KU_DIGITAL_SIGNATURE | KU_NON_REPUDIATION))) out << "doc-sign";
    if (anyEku || (eku & XKU_SSL_CLIENT)) out << "client-auth";
    return out;
}
QString trustedFor(X509 *cert)
{
    const uint32_t eku = X509_get_extended_key_usage(cert);
    if (eku == UINT32_MAX) return QObject::tr("Websites, email and anything else it vouches for");
    QStringList parts;
    if (eku & XKU_SSL_SERVER) parts << QObject::tr("websites");
    if (eku & XKU_SMIME) parts << QObject::tr("email");
    if (eku & XKU_CODE_SIGN) parts << QObject::tr("programs");
    if (eku & XKU_SSL_CLIENT) parts << QObject::tr("logging in");
    if (parts.isEmpty()) return QObject::tr("Only what its own rules say");
    QString s = parts.join(", ");
    s[0] = s[0].toUpper();
    return s;
}

// ---- the authorities that come with Zirah (read once) ------------------------------
struct SystemCa
{
    QString fingerprint, name, org;
    X509Ptr cert;
};
const std::vector<SystemCa> &systemCas()
{
    static std::vector<SystemCa> cas = [] {
        std::vector<SystemCa> out;
        for (X509Ptr &c : readCerts(readFile(kSystemBundle, 4 * 1024 * 1024))) {
            SystemCa ca;
            ca.fingerprint = fingerprint(c.get());
            ca.name = commonName(c.get());
            ca.org = organisation(c.get());
            ca.cert = std::move(c);
            out.push_back(std::move(ca));
        }
        std::sort(out.begin(), out.end(), [](const SystemCa &a, const SystemCa &b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
        return out;
    }();
    return cas;
}
const SystemCa *systemCa(const QString &fp)
{
    for (const SystemCa &c : systemCas())
        if (c.fingerprint == fp) return &c;
    return nullptr;
}

QSet<QString> distrustedSet()
{
    QSet<QString> out;
    for (const QString &f : QDir(storeBase() + "/distrusted").entryList({"*.pem"}, QDir::Files)) out << f.chopped(4);
    return out;
}

// Does an authority this account trusts vouch for cert? ("trusted", "unknown", "distrusted")
QString trustOf(X509 *cert, const std::vector<X509Ptr> &extras)
{
    StorePtr store(X509_STORE_new());
    X509_STORE_load_file(store.get(), kSystemBundle);
    for (const QString &f : QDir(storeBase() + "/authorities").entryList({"*.pem"}, QDir::Files))
        for (X509Ptr &c : readCerts(readFile(storeBase() + "/authorities/" + f))) X509_STORE_add_cert(store.get(), c.get());
    ERR_clear_error();
    StackPtr untrusted(sk_X509_new_null());
    for (const X509Ptr &x : extras) {
        X509_up_ref(x.get());
        sk_X509_push(untrusted.get(), x.get());
    }
    StoreCtxPtr ctx(X509_STORE_CTX_new());
    if (!X509_STORE_CTX_init(ctx.get(), store.get(), cert, untrusted.get())) return "unknown";
    const bool ok = X509_verify_cert(ctx.get()) == 1;
    ERR_clear_error();
    if (!ok) return "unknown";
    const QSet<QString> off = distrustedSet();
    STACK_OF(X509) *chain = X509_STORE_CTX_get0_chain(ctx.get());
    for (int i = 0; chain && i < sk_X509_num(chain); ++i)
        if (off.contains(fingerprint(sk_X509_value(chain, i)))) return "distrusted";
    return "trusted";
}

// ---- yours ----------------------------------------------------------------------------
struct Identity
{
    QString id, dir, name;
    QStringList purposes;
    std::vector<X509Ptr> certs;       // the certificate first, then its chain
    QByteArray keyPem;
    bool pending = false;             // a request with no certificate yet
    bool renewing = false;            // a request to replace the certificate
    QDateTime created;
};
Identity loadIdentity(const QString &id)
{
    Identity i;
    i.id = id;
    i.dir = storeBase() + "/yours/" + id;
    const QJsonObject meta = readMeta(i.dir);
    i.certs = readCerts(readFile(i.dir + "/cert.pem"));
    i.keyPem = readFile(i.dir + "/key.pem", 256 * 1024);
    i.name = meta.value("name").toString();
    if (i.name.isEmpty() && !i.certs.empty()) i.name = commonName(i.certs.front().get());
    for (const QJsonValue &p : meta.value("purposes").toArray()) i.purposes << p.toString();
    if (i.purposes.isEmpty() && !i.certs.empty()) i.purposes = purposesOf(i.certs.front().get());
    const bool hasRequest = QFileInfo::exists(i.dir + "/request.csr");
    i.pending = i.certs.empty() && hasRequest;
    i.renewing = !i.certs.empty() && hasRequest;
    i.created = QDateTime::fromString(meta.value("created").toString(), Qt::ISODate);
    return i;
}
QStringList identityIds()
{
    return QDir(storeBase() + "/yours").entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
}
bool keyLocked(const QByteArray &pem) { return pem.contains("ENCRYPTED PRIVATE KEY") || pem.contains("Proc-Type: 4,ENCRYPTED"); }

// ---- making certificates and requests ------------------------------------------------
struct Profile
{
    QStringList purposes;
    QString keyUsage, extKeyUsage;
};
Profile profileFor(const QString &purpose, bool rsa)
{
    if (purpose == "docs") return {{"doc-sign"}, "critical,digitalSignature,nonRepudiation", ""};
    if (purpose == "login") return {{"client-auth"}, rsa ? "critical,digitalSignature,keyEncipherment" : "critical,digitalSignature", "clientAuth"};
    return {{"email-sign", "email-encrypt"}, rsa ? "critical,digitalSignature,keyEncipherment" : "critical,digitalSignature,keyAgreement", "emailProtection"};
}

X509_EXTENSION *makeExt(X509V3_CTX *ctx, int nid, const QString &value)
{
    const QByteArray v = value.toUtf8();
    return X509V3_EXT_nconf_nid(nullptr, ctx, nid, v.constData());
}

NamePtr subjectFor(const QString &name, const QString &email)
{
    NamePtr n(X509_NAME_new());
    const QByteArray cn = name.toUtf8();
    X509_NAME_add_entry_by_NID(n.get(), NID_commonName, MBSTRING_UTF8, reinterpret_cast<const unsigned char *>(cn.constData()), -1, -1, 0);
    if (!email.isEmpty()) {
        const QByteArray e = email.toLatin1();
        X509_NAME_add_entry_by_NID(n.get(), NID_pkcs9_emailAddress, MBSTRING_ASC, reinterpret_cast<const unsigned char *>(e.constData()), -1, -1, 0);
    }
    return n;
}

bool randomSerial(X509 *x)
{
    BnPtr bn(BN_new());
    if (!bn || !BN_rand(bn.get(), 127, BN_RAND_TOP_ANY, BN_RAND_BOTTOM_ANY)) return false;
    ASN1_INTEGER *serial = X509_get_serialNumber(x);
    return BN_to_ASN1_INTEGER(bn.get(), serial) != nullptr;
}

// A certificate signed by its own key, valid for two years. Extensions are
// copied from `like` (renewing) or made from the profile.
X509Ptr selfSign(EVP_PKEY *key, const X509_NAME *subject, const Profile *profile, const QString &email, X509 *like)
{
    X509Ptr x(X509_new());
    if (!x || !X509_set_version(x.get(), 2) || !randomSerial(x.get())) return {};
    X509_gmtime_adj(X509_getm_notBefore(x.get()), -300);
    X509_time_adj_ex(X509_getm_notAfter(x.get()), 730, 0, nullptr);
    X509_set_pubkey(x.get(), key);
    X509_set_subject_name(x.get(), subject);
    X509_set_issuer_name(x.get(), subject);
    X509V3_CTX ctx;
    X509V3_set_ctx_nodb(&ctx);
    X509V3_set_ctx(&ctx, x.get(), x.get(), nullptr, nullptr, 0);
    auto add = [&](int nid, const QString &value) {
        if (value.isEmpty()) return true;
        X509_EXTENSION *e = makeExt(&ctx, nid, value);
        if (!e) return false;
        const bool ok = X509_add_ext(x.get(), e, -1);
        X509_EXTENSION_free(e);
        return ok;
    };
    bool ok = add(NID_basic_constraints, "critical,CA:FALSE");
    if (like) {
        for (int nid : {NID_key_usage, NID_ext_key_usage, NID_subject_alt_name}) {
            const int at = X509_get_ext_by_NID(like, nid, -1);
            if (at >= 0) ok = ok && X509_add_ext(x.get(), X509_get_ext(like, at), -1);
        }
    } else {
        ok = ok && add(NID_key_usage, profile->keyUsage) && add(NID_ext_key_usage, profile->extKeyUsage);
        if (!email.isEmpty()) ok = ok && add(NID_subject_alt_name, "email:" + email);
    }
    ok = ok && add(NID_subject_key_identifier, "hash") && add(NID_authority_key_identifier, "keyid:always");
    if (!ok || !X509_sign(x.get(), key, EVP_sha256())) return {};
    return x;
}

// A request for the organization to sign
QByteArray makeRequest(EVP_PKEY *key, const X509_NAME *subject, const Profile *profile, const QString &email, X509 *like)
{
    ReqPtr req(X509_REQ_new());
    if (!req) return {};
    X509_REQ_set_version(req.get(), 0);
    X509_REQ_set_subject_name(req.get(), subject);
    X509_REQ_set_pubkey(req.get(), key);
    ExtStackPtr exts(sk_X509_EXTENSION_new_null());
    X509V3_CTX ctx;
    X509V3_set_ctx_nodb(&ctx);
    X509V3_set_ctx(&ctx, nullptr, nullptr, req.get(), nullptr, 0);
    auto add = [&](int nid, const QString &value) {
        if (value.isEmpty()) return true;
        X509_EXTENSION *e = makeExt(&ctx, nid, value);
        if (!e) return false;
        sk_X509_EXTENSION_push(exts.get(), e);
        return true;
    };
    bool ok = true;
    if (like) {
        for (int nid : {NID_key_usage, NID_ext_key_usage, NID_subject_alt_name}) {
            const int at = X509_get_ext_by_NID(like, nid, -1);
            if (at >= 0) sk_X509_EXTENSION_push(exts.get(), X509_EXTENSION_dup(X509_get_ext(like, at)));
        }
    } else {
        ok = add(NID_key_usage, profile->keyUsage) && add(NID_ext_key_usage, profile->extKeyUsage);
        if (!email.isEmpty()) ok = ok && add(NID_subject_alt_name, "email:" + email);
    }
    if (!ok || !X509_REQ_add_extensions(req.get(), exts.get()) || !X509_REQ_sign(req.get(), key, EVP_sha256())) return {};
    BioPtr b(BIO_new(BIO_s_mem()));
    PEM_write_bio_X509_REQ(b.get(), req.get());
    return bioBytes(b.get());
}

// ---- reading a file to import -----------------------------------------------------------
struct Parsed
{
    std::vector<X509Ptr> certs;
    PkeyPtr key;
    bool needPassword = false;
    QString error;
};

void loadLegacyProviders()
{
    // Older .p12 files (Windows, Outlook) use RC2 and 3DES, which OpenSSL 3 keeps
    // in its legacy provider. Loading it means loading the default one by name too.
    static const bool once = [] {
        OSSL_PROVIDER_load(nullptr, "legacy");
        OSSL_PROVIDER_load(nullptr, "default");
        ERR_clear_error();
        return true;
    }();
    Q_UNUSED(once);
}

Parsed parseFile(const QString &path, const QString &password)
{
    Parsed p;
    const QByteArray bytes = readFile(path);
    if (bytes.isEmpty()) {
        p.error = QObject::tr("Couldn't read this file.");
        return p;
    }
    if (bytes.contains("-----BEGIN")) {
        if (bytes.contains("CERTIFICATE REQUEST") && !bytes.contains("BEGIN CERTIFICATE-----")) {
            p.error = QObject::tr("This is a request file, not a certificate. Send it to your organization, then import what they send back.");
            return p;
        }
        p.certs = readCerts(bytes);
        if (bytes.contains("PRIVATE KEY-----")) {
            p.key = readKey(bytes, password.toUtf8());
            if (!p.key) {
                if (keyLocked(bytes)) p.needPassword = true;
                else p.error = QObject::tr("The private key in this file can't be read.");
                return p;
            }
        }
    } else {
        const unsigned char *d = reinterpret_cast<const unsigned char *>(bytes.constData());
        P12Ptr p12(d2i_PKCS12(nullptr, &d, long(bytes.size())));
        ERR_clear_error();
        if (p12) {
            loadLegacyProviders();
            const QByteArray pass = password.toUtf8();
            EVP_PKEY *key = nullptr;
            X509 *cert = nullptr;
            STACK_OF(X509) *ca = nullptr;
            bool ok = PKCS12_parse(p12.get(), pass.constData(), &key, &cert, &ca) == 1;
            if (!ok && password.isEmpty()) ok = PKCS12_parse(p12.get(), nullptr, &key, &cert, &ca) == 1;
            ERR_clear_error();
            if (!ok) {
                p.needPassword = true;
                return p;
            }
            p.key.reset(key);
            if (cert) p.certs.emplace_back(cert);
            for (int i = 0; ca && i < sk_X509_num(ca); ++i) p.certs.emplace_back(sk_X509_value(ca, i));
            if (ca) sk_X509_free(ca);   // the certificates now belong to p.certs
        } else {
            p.certs = readCerts(bytes);
        }
    }
    if (p.certs.empty()) p.error = QObject::tr("There's no certificate in this file.");
    return p;
}

// The certificate a key belongs to, moved to the front
bool keyFirst(Parsed &p)
{
    for (size_t i = 0; i < p.certs.size(); ++i) {
        if (X509_check_private_key(p.certs[i].get(), p.key.get()) == 1) {
            if (i) std::swap(p.certs[0], p.certs[i]);
            ERR_clear_error();
            return true;
        }
    }
    ERR_clear_error();
    return false;
}

// The certificate a file is about: the first one that isn't an authority
X509 *leafOf(const Parsed &p)
{
    for (const X509Ptr &c : p.certs)
        if (!isCa(c.get())) return c.get();
    return p.certs.front().get();
}

// A request of yours that this certificate answers
QString requestAnswered(X509 *cert)
{
    EVP_PKEY *pub = X509_get0_pubkey(cert);
    for (const QString &id : identityIds()) {
        const QString dir = storeBase() + "/yours/" + id;
        if (!QFileInfo::exists(dir + "/request.csr")) continue;
        PkeyPtr key = readKey(readFile(dir + "/key.pem", 256 * 1024));
        if (key && pub && EVP_PKEY_eq(pub, key.get()) == 1) return id;
    }
    ERR_clear_error();
    return {};
}

bool alreadyYours(const QString &fp)
{
    for (const QString &id : identityIds()) {
        const std::vector<X509Ptr> certs = readCerts(readFile(storeBase() + "/yours/" + id + "/cert.pem"));
        if (!certs.empty() && fingerprint(certs.front().get()) == fp) return true;
    }
    return false;
}

QByteArray pemOfAll(const std::vector<X509Ptr> &certs)
{
    QByteArray out;
    for (const X509Ptr &c : certs) out += toPem(c.get());
    return out;
}
}   // namespace

// =========================================================================================

CertificateManager::CertificateManager(QObject *parent) : QObject(parent) {}

void CertificateManager::touch()
{
    ++m_revision;
    emit changed();
}

QVariantList CertificateManager::list(const QString &kind) const
{
    QVariantList rows;
    auto row = [](const QString &id, const QString &name, const QString &sub, const QString &state, const QString &k,
                  const QString &group = {}) {
        return QVariantMap{{"id", id}, {"name", name}, {"sub", sub}, {"state", state}, {"kind", k}, {"color", tileColor(id)}, {"group", group}};
    };

    if (kind == "yours") {
        for (const QString &id : identityIds()) {
            const Identity i = loadIdentity(id);
            if (i.pending) {
                rows << row(id, i.name, purposesText(i.purposes) + " · " + tr("request for your organization"),
                            tr("Waiting for your organization’s certificate"), "warn");
                continue;
            }
            if (i.certs.empty()) continue;
            X509 *cert = i.certs.front().get();
            const bool self = selfSigned(cert);
            const QString from = self ? tr("made on this computer") : tr("from %1").arg(issuerName(cert));
            const Validity v = validityOf(cert, false);
            QString state = v.text, k = v.kind;
            if (v.kind == "ok") {
                if (i.keyPem.isEmpty()) { state = tr("No private key: import the .p12 file"); k = "warn"; }
                else if (i.renewing) { state = tr("Renewal asked for: import the answer when it comes"); k = "warn"; }
                else if (self) { state = tr("Trusted only by people you give it to"); k = "warn"; }
            }
            rows << row(id, i.name, purposesText(i.purposes) + " · " + from, state, k);
        }
    } else if (kind == "people") {
        const QDir dir(storeBase() + "/people");
        for (const QFileInfo &fi : dir.entryInfoList({"*.pem"}, QDir::Files, QDir::Time)) {
            const std::vector<X509Ptr> certs = readCerts(readFile(fi.filePath()));
            if (certs.empty()) continue;
            X509 *cert = certs.front().get();
            const QStringList emails = emailsOf(cert);
            const Validity v = validityOf(cert, false);
            QString state = v.text, k = v.kind;
            if (v.kind == "ok") {
                const QString trust = trustOf(cert, {});
                if (trust == "trusted") state = tr("Valid, from an authority you trust");
                else if (trust == "distrusted") { state = tr("Vouched for by an authority you turned off"); k = "bad"; }
                else { state = tr("Valid, but no authority you trust vouches for it"); k = "warn"; }
            }
            const QString sub = (emails.isEmpty() ? QString() : emails.join(", ") + " · ") + tr("saved %1").arg(dateText(fi.lastModified()));
            rows << row(fi.completeBaseName(), commonName(cert), sub, state, k);
        }
    } else if (kind == "authorities") {
        const QSet<QString> off = distrustedSet();
        const QString addedGroup = tr("Added by you");
        const QDir added(storeBase() + "/authorities");
        for (const QFileInfo &fi : added.entryInfoList({"*.pem"}, QDir::Files, QDir::Time)) {
            const std::vector<X509Ptr> certs = readCerts(readFile(fi.filePath()));
            if (certs.empty()) continue;
            const bool isOff = off.contains(fi.completeBaseName());
            rows << row("added:" + fi.completeBaseName(), commonName(certs.front().get()), tr("Added on %1").arg(dateText(fi.lastModified())),
                        isOff ? tr("Turned off") : tr("Trusted"), isOff ? "none" : "ok", addedGroup);
        }
        const auto &cas = systemCas();
        const QString systemGroup = zirah::plural(qint64(cas.size()), tr("%1 that comes with Zirah"), tr("%1 that come with Zirah"));
        for (const SystemCa &ca : cas) {
            const bool isOff = off.contains(ca.fingerprint);
            const Validity v = validityOf(ca.cert.get(), false);
            const QString sub = (ca.org.isEmpty() || ca.org == ca.name ? QString() : ca.org + " · ") + v.text;
            rows << row("system:" + ca.fingerprint, ca.name, sub, isOff ? tr("Turned off by you") : tr("Trusted"), isOff ? "none" : "ok", systemGroup);
        }
    }
    return rows;
}

QVariantMap CertificateManager::details(const QString &kind, const QString &id) const
{
    QVariantList facts, actions;
    auto fact = [&](const QString &label, const QString &value, bool code = false) {
        if (!value.isEmpty()) facts << QVariantMap{{"label", label}, {"value", value}, {"code", code}};
    };
    auto action = [&](const QString &aid, const QString &label, bool danger = false) {
        actions << QVariantMap{{"id", aid}, {"label", label}, {"danger", danger}};
    };
    auto issuedBy = [](const std::vector<X509Ptr> &certs) {
        QStringList names{issuerName(certs.front().get())};
        for (size_t i = 1; i < certs.size(); ++i)
            if (!selfSigned(certs[i].get())) names << issuerName(certs[i].get());
        return names.join(" › ");
    };

    if (kind == "yours" && safeId(id)) {
        const Identity i = loadIdentity(id);
        if (i.pending) {
            fact(tr("For"), purposesText(i.purposes));
            fact(tr("Asked on"), i.created.isValid() ? dateText(i.created) : QString());
            PkeyPtr key = readKey(i.keyPem);
            fact(tr("Key"), keyText(key.get()) + " · " + tr("the private key is on this computer"));
            fact(tr("Next"), tr("Send the request file to your IT team. When they send a certificate back, choose Import… and pick it; it joins this key."));
            action("csr", tr("Save request file again"));
            action("import", tr("Import the answer…"));
            action("remove", tr("Remove…"), true);
            return {{"name", i.name}, {"line", tr("A request, waiting for your organization")}, {"validity", tr("Not valid yet: no certificate")},
                    {"used", 0.0}, {"kind", "warn"}, {"facts", facts}, {"actions", actions}};
        }
        if (i.certs.empty()) return {};
        X509 *cert = i.certs.front().get();
        const Validity v = validityOf(cert, true);
        const QStringList emails = emailsOf(cert);
        QStringList usedBy;
        if (i.purposes.contains("email-sign") || i.purposes.contains("email-encrypt")) usedBy << tr("Mail");
        if (i.purposes.contains("doc-sign")) usedBy << tr("Zirah Reader");
        fact(tr("Used for"), purposesText(i.purposes));
        fact(tr("Used by"), usedBy.isEmpty() ? tr("Export it (.p12) into the app or network that asks for it") : usedBy.join(", "));
        QString keyLine = keyText(X509_get0_pubkey(cert));
        if (i.keyPem.isEmpty()) keyLine += " · " + tr("no private key on this computer");
        else if (keyLocked(i.keyPem)) keyLine += " · " + tr("private key locked with a passphrase");
        else keyLine += " · " + tr("private key on this computer; only your account can read it");
        fact(tr("Key"), keyLine);
        fact(tr("Issued by"), selfSigned(cert) ? tr("Itself (made on this computer)") : issuedBy(i.certs));
        fact(tr("Serial"), serialOf(cert), true);
        fact(tr("SHA-256"), spacedHex(fingerprint(cert)), true);
        action("export", tr("Export…"));
        if (!i.keyPem.isEmpty() && !keyLocked(i.keyPem)) action("renew", selfSigned(cert) ? tr("Renew") : tr("Renew…"));
        if (i.renewing) action("csr", tr("Save renewal request"));
        action("remove", tr("Remove…"), true);
        const QString line = (emails.isEmpty() ? QString() : emails.first() + " · ")
                             + (selfSigned(cert) ? tr("made on this computer") : tr("issued by %1").arg(issuerName(cert)));
        // For the page's identity card: the address, who vouches, until when, and the purposes as words
        return {{"name", i.name}, {"line", line}, {"validity", v.text}, {"used", v.used}, {"kind", v.kind}, {"facts", facts}, {"actions", actions},
                {"email", emails.value(0)}, {"self", selfSigned(cert)}, {"issuer", selfSigned(cert) ? QString() : issuerName(cert)},
                {"until", QLocale().toString(fromAsn1(X509_get0_notAfter(cert)).toLocalTime().date(), "d MMM yyyy")},
                {"daysLeft", v.daysLeft}, {"purposes", i.purposes}, {"locked", !i.keyPem.isEmpty() && keyLocked(i.keyPem)},
                {"hasKey", !i.keyPem.isEmpty()}};
    }

    if (kind == "people" && isFingerprint(id)) {
        const QFileInfo fi(storeBase() + "/people/" + id + ".pem");
        const std::vector<X509Ptr> certs = readCerts(readFile(fi.filePath()));
        if (certs.empty()) return {};
        X509 *cert = certs.front().get();
        const QString name = commonName(cert);
        const QStringList emails = emailsOf(cert);
        const Validity v = validityOf(cert, true);
        fact(tr("Used for"), tr("Encrypting mail to %1, and checking what they sign").arg(name));
        fact(tr("Email"), emails.join(", "));
        fact(tr("Saved"), dateText(fi.lastModified()));
        fact(tr("Key"), keyText(X509_get0_pubkey(cert)));
        fact(tr("Issued by"), selfSigned(cert) ? tr("Itself (self-made)") : issuerName(cert));
        fact(tr("SHA-256"), spacedHex(id), true);
        action("export", tr("Export…"));
        action("remove", tr("Remove…"), true);
        const QString line = (emails.isEmpty() ? QString() : emails.first() + " · ") + tr("issued by %1").arg(issuerName(cert));
        return {{"name", name}, {"line", line}, {"validity", v.text}, {"used", v.used}, {"kind", v.kind}, {"facts", facts}, {"actions", actions}};
    }

    if (kind == "authorities") {
        const QString fp = id.section(':', 1);
        if (!isFingerprint(fp)) return {};
        const bool system = id.startsWith("system:");
        X509Ptr owned;
        X509 *cert = nullptr;
        if (system) {
            if (const SystemCa *ca = systemCa(fp)) cert = ca->cert.get();
        } else {
            std::vector<X509Ptr> certs = readCerts(readFile(storeBase() + "/authorities/" + fp + ".pem"));
            if (!certs.empty()) { owned = std::move(certs.front()); cert = owned.get(); }
        }
        if (!cert) return {};
        const bool off = distrustedSet().contains(fp);
        const Validity v = validityOf(cert, true);
        fact(off ? tr("Would vouch for") : tr("Trusted for"), trustedFor(cert));
        if (system) fact(tr("Comes with"), tr("Zirah, in the list most browsers trust; updates keep it current"));
        else fact(tr("Added"), dateText(QFileInfo(storeBase() + "/authorities/" + fp + ".pem").lastModified()));
        fact(tr("Organization"), organisation(cert));
        fact(tr("Key"), keyText(X509_get0_pubkey(cert)));
        fact(tr("SHA-256"), spacedHex(fp), true);
        action("export", tr("Export…"));
        if (system) {
            if (off) action("trust", tr("Trust again"));
            else action("distrust", tr("Distrust…"), true);
        } else {
            action("remove", tr("Remove…"), true);
        }
        const QString line = off ? tr("Turned off: Mail and Zirah Reader refuse anything it vouches for")
                                 : (system ? tr("Comes with Zirah") : tr("Added by you"));
        return {{"name", commonName(cert)}, {"line", line}, {"validity", v.text}, {"used", v.used}, {"kind", off ? "none" : v.kind},
                {"facts", facts}, {"actions", actions}};
    }
    return {};
}

QVariantMap CertificateManager::create(const QVariantMap &options)
{
    const QString purpose = options.value("purpose").toString();
    const bool org = options.value("vouch").toString() != "self";
    const bool rsa = options.value("key").toString() == "rsa";
    const QString name = options.value("name").toString().simplified();
    const QString email = options.value("email").toString().trimmed().toLower();
    static const QRegularExpression emailRe("^[^@\\s,:;\"<>]+@[^@\\s,:;\"<>]+\\.[^@\\s,:;\"<>]+$");
    if (name.isEmpty()) return {{"error", tr("Type your name.")}};
    if (name.size() > 64) return {{"error", tr("Use a shorter name (64 letters at most).")}};
    if (purpose == "email" && email.isEmpty()) return {{"error", tr("Type the email address it's for.")}};
    if (!email.isEmpty() && !emailRe.match(email).hasMatch()) return {{"error", tr("That email address doesn't look right.")}};
    if (!ensureStore()) return {{"error", tr("Couldn't make the certificates folder.")}};

    PkeyPtr key(rsa ? EVP_RSA_gen(3072) : EVP_EC_gen("P-256"));
    if (!key) return {{"error", tr("Couldn't make a key.")}};
    const Profile profile = profileFor(purpose, rsa);
    NamePtr subject = subjectFor(name, email);

    const QString id = newId();
    const QString dir = storeBase() + "/yours/" + id;
    if (!makePrivateDir(dir)) return {{"error", tr("Couldn't make the certificate's folder.")}};
    QJsonObject meta{{"name", name}, {"purposes", QJsonArray::fromStringList(profile.purposes)},
                     {"created", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}};
    auto fail = [&](const QString &why) {
        QDir(dir).removeRecursively();
        return QVariantMap{{"error", why}};
    };
    if (!writeFile(dir + "/key.pem", keyToPem(key.get()), true)) return fail(tr("Couldn't save the private key."));

    if (org) {
        const QByteArray csr = makeRequest(key.get(), subject.get(), &profile, email, nullptr);
        if (csr.isEmpty() || !writeFile(dir + "/request.csr", csr)) return fail(tr("Couldn't make the request."));
        meta.insert("request", true);
        writeMeta(dir, meta);
        const QString out = uniqueOut(slug(name) + "-request", "csr");
        if (!writeFile(out, csr)) return {{"id", id}, {"error", tr("The request is made, but it couldn't be saved to Documents.")}};
        touch();
        return {{"id", id}, {"request", out}};
    }
    X509Ptr cert = selfSign(key.get(), subject.get(), &profile, email, nullptr);
    if (!cert) return fail(tr("Couldn't make the certificate."));
    if (!writeFile(dir + "/cert.pem", toPem(cert.get())) || !writeMeta(dir, meta)) return fail(tr("Couldn't save the certificate."));
    touch();
    return {{"id", id}};
}

QVariantMap CertificateManager::renew(const QString &id)
{
    if (!safeId(id)) return {{"error", tr("No such certificate.")}};
    const Identity i = loadIdentity(id);
    if (i.certs.empty()) return {{"error", tr("There's no certificate to renew yet.")}};
    PkeyPtr key = readKey(i.keyPem);
    if (!key) return {{"error", tr("Renewing needs the private key, and it isn't readable here.")}};
    X509 *old = i.certs.front().get();
    if (selfSigned(old)) {
        X509Ptr cert = selfSign(key.get(), X509_get_subject_name(old), nullptr, {}, old);
        if (!cert) return {{"error", tr("Couldn't make the new certificate.")}};
        // The old one stays beside it, for the record
        writeFile(i.dir + "/previous-" + QDate::currentDate().toString("yyyyMMdd") + ".pem", toPem(old));
        if (!writeFile(i.dir + "/cert.pem", toPem(cert.get()))) return {{"error", tr("Couldn't save the new certificate.")}};
        touch();
        return {{"done", true}};
    }
    const QByteArray csr = makeRequest(key.get(), X509_get_subject_name(old), nullptr, {}, old);
    if (csr.isEmpty() || !writeFile(i.dir + "/request.csr", csr)) return {{"error", tr("Couldn't make the request.")}};
    const QString out = uniqueOut(slug(i.name) + "-renewal", "csr");
    writeFile(out, csr);
    touch();
    return {{"request", out}};
}

QVariantList CertificateManager::findFiles() const
{
    QVariantList out;
    const QStringList filters{"*.p12", "*.pfx", "*.pem", "*.crt", "*.cer", "*.der", "*.p7b"};
    QStringList roots;
    for (auto loc : {QStandardPaths::DownloadLocation, QStandardPaths::DocumentsLocation, QStandardPaths::DesktopLocation}) {
        const QString r = QStandardPaths::writableLocation(loc);
        if (!r.isEmpty() && !roots.contains(r) && QFileInfo(r).isDir()) roots << r;
    }
    QList<QFileInfo> found;
    for (const QString &root : roots) {
        QDirIterator it(root, filters, QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
        while (it.hasNext() && found.size() < 200) {
            const QFileInfo fi(it.next());
            if (fi.size() > 1024 * 1024) continue;
            if (QDir(root).relativeFilePath(fi.filePath()).count('/') > 2) continue;
            found << fi;
        }
    }
    std::sort(found.begin(), found.end(), [](const QFileInfo &a, const QFileInfo &b) { return a.lastModified() > b.lastModified(); });
    for (const QFileInfo &fi : found.mid(0, 80))
        out << QVariantMap{{"path", fi.filePath()}, {"name", fi.fileName()},
                           {"folder", QDir::home().relativeFilePath(fi.path()).prepend("~/")}};
    return out;
}

QVariantMap CertificateManager::inspect(const QString &path, const QString &password) const
{
    auto out = [](const QString &what, const QString &name, const QString &text) {
        return QVariantMap{{"what", what}, {"name", name}, {"text", text}};
    };
    Parsed p = parseFile(path, password);
    if (p.needPassword)
        return out("password", QFileInfo(path).fileName(),
                   password.isEmpty() ? tr("This file is locked with a password. Type it to open the file.")
                                      : tr("That password doesn't open this file."));
    if (!p.error.isEmpty()) return out("error", QFileInfo(path).fileName(), p.error);
    if (p.key) {
        if (!keyFirst(p)) return out("error", QFileInfo(path).fileName(), tr("The private key in this file doesn't belong to its certificate."));
        X509 *cert = p.certs.front().get();
        if (alreadyYours(fingerprint(cert))) return out("error", commonName(cert), tr("You already have this certificate."));
        return out("identity", commonName(cert),
                   tr("Your certificate with its private key: %1. It's kept for your account only; Mail and Zirah Reader can use it.")
                       .arg(purposesText(purposesOf(cert)).toLower()));
    }
    X509 *leaf = leafOf(p);
    const QString answered = requestAnswered(leaf);
    if (!answered.isEmpty())
        return out("answer", loadIdentity(answered).name, tr("The certificate your organization made for your request “%1”. It joins the key on this computer.")
                                                              .arg(loadIdentity(answered).name));
    if (isCa(leaf))
        return out("authority", commonName(leaf),
                   tr("An authority. Once added, Mail and Zirah Reader trust everything it vouches for, so only add one your organization gave you."));
    const QStringList emails = emailsOf(leaf);
    return out("person", commonName(leaf),
               emails.isEmpty() ? tr("Someone else's certificate. Zirah Reader can check what they sign.")
                                : tr("%1’s certificate (%2). Mail can then encrypt to them and check what they sign.").arg(commonName(leaf), emails.join(", ")));
}

QString CertificateManager::importFile(const QString &path, const QString &password, bool asAuthority)
{
    Parsed p = parseFile(path, password);
    if (p.needPassword) return tr("This file is locked with a password.");
    if (!p.error.isEmpty()) return p.error;
    if (!ensureStore()) return tr("Couldn't make the certificates folder.");

    if (p.key) {
        if (!keyFirst(p)) return tr("The private key in this file doesn't belong to its certificate.");
        X509 *cert = p.certs.front().get();
        if (alreadyYours(fingerprint(cert))) return tr("You already have this certificate.");
        const QString id = newId();
        const QString dir = storeBase() + "/yours/" + id;
        if (!makePrivateDir(dir)) return tr("Couldn't make the certificate's folder.");
        const QJsonObject meta{{"name", commonName(cert)}, {"purposes", QJsonArray::fromStringList(purposesOf(cert))},
                               {"created", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}, {"imported", QFileInfo(path).fileName()}};
        if (!writeFile(dir + "/key.pem", keyToPem(p.key.get()), true) || !writeFile(dir + "/cert.pem", pemOfAll(p.certs)) || !writeMeta(dir, meta)) {
            QDir(dir).removeRecursively();
            return tr("Couldn't save the certificate.");
        }
        touch();
        return {};
    }

    X509 *leaf = leafOf(p);
    const QString answered = requestAnswered(leaf);
    if (!answered.isEmpty()) {
        const QString dir = storeBase() + "/yours/" + answered;
        if (QFileInfo::exists(dir + "/cert.pem"))
            QFile::rename(dir + "/cert.pem", dir + "/previous-" + QDate::currentDate().toString("yyyyMMdd") + ".pem");
        // The answer first, then whatever chain came with it
        std::vector<X509Ptr> ordered;
        for (X509Ptr &c : p.certs)
            if (c.get() == leaf) ordered.insert(ordered.begin(), std::move(c));
            else ordered.push_back(std::move(c));
        if (!writeFile(dir + "/cert.pem", pemOfAll(ordered))) return tr("Couldn't save the certificate.");
        QFile::remove(dir + "/request.csr");
        QJsonObject meta = readMeta(dir);
        meta.remove("request");
        writeMeta(dir, meta);
        touch();
        return {};
    }

    if (isCa(leaf)) {
        if (!asAuthority) return tr("This is an authority; confirm adding it.");
        for (const X509Ptr &c : p.certs) {
            if (!isCa(c.get())) continue;
            const QString fp = fingerprint(c.get());
            if (!writeFile(storeBase() + "/authorities/" + fp + ".pem", toPem(c.get()))) return tr("Couldn't save the authority.");
            QFile::remove(storeBase() + "/distrusted/" + fp + ".pem");
        }
        touch();
        return {};
    }
    const QString fp = fingerprint(leaf);
    if (!writeFile(storeBase() + "/people/" + fp + ".pem", toPem(leaf))) return tr("Couldn't save the certificate.");
    touch();
    return {};
}

QVariantMap CertificateManager::exportItem(const QString &kind, const QString &id, const QString &format, const QString &password)
{
    auto done = [](const QString &path) { return QVariantMap{{"path", path}, {"name", QFileInfo(path).fileName()}}; };
    auto error = [](const QString &why) { return QVariantMap{{"error", why}}; };

    if (kind == "yours") {
        if (!safeId(id)) return error(tr("No such certificate."));
        const Identity i = loadIdentity(id);
        if (format == "csr") {
            const QByteArray csr = readFile(i.dir + "/request.csr");
            if (csr.isEmpty()) return error(tr("There's no request to save."));
            const QString out = uniqueOut(slug(i.name) + "-request", "csr");
            return writeFile(out, csr) ? done(out) : error(tr("Couldn't save to Documents."));
        }
        if (i.certs.empty()) return error(tr("There's no certificate yet."));
        if (format == "p12") {
            if (password.size() < 8) return error(tr("Use a password of at least 8 characters."));
            PkeyPtr key = readKey(i.keyPem);
            if (!key) return error(keyLocked(i.keyPem) ? tr("The private key has its own passphrase, so it can't be exported here.")
                                                       : tr("There's no private key to export."));
            StackPtr chain(sk_X509_new_null());
            for (size_t n = 1; n < i.certs.size(); ++n) {
                X509_up_ref(i.certs[n].get());
                sk_X509_push(chain.get(), i.certs[n].get());
            }
            const QByteArray pass = password.toUtf8(), friendly = i.name.toUtf8();
            // OpenSSL 3's defaults: AES-256 with PBKDF2, and a SHA-256 MAC
            P12Ptr p12(PKCS12_create(pass.constData(), friendly.constData(), key.get(), i.certs.front().get(), chain.get(), 0, 0, 0, 0, 0));
            if (!p12) return error(tr("Couldn't make the file."));
            BioPtr b(BIO_new(BIO_s_mem()));
            i2d_PKCS12_bio(b.get(), p12.get());
            const QString out = uniqueOut(slug(i.name), "p12");
            return writeFile(out, bioBytes(b.get()), true) ? done(out) : error(tr("Couldn't save to Documents."));
        }
        const QString out = uniqueOut(slug(i.name), "crt");
        return writeFile(out, toPem(i.certs.front().get())) ? done(out) : error(tr("Couldn't save to Documents."));
    }
    if (kind == "people" && isFingerprint(id)) {
        const std::vector<X509Ptr> certs = readCerts(readFile(storeBase() + "/people/" + id + ".pem"));
        if (certs.empty()) return error(tr("No such certificate."));
        const QString out = uniqueOut(slug(commonName(certs.front().get())), "crt");
        return writeFile(out, toPem(certs.front().get())) ? done(out) : error(tr("Couldn't save to Documents."));
    }
    if (kind == "authorities") {
        const QString fp = id.section(':', 1);
        if (!isFingerprint(fp)) return error(tr("No such authority."));
        QByteArray pem;
        if (id.startsWith("system:")) {
            if (const SystemCa *ca = systemCa(fp)) pem = toPem(ca->cert.get());
        } else {
            pem = readFile(storeBase() + "/authorities/" + fp + ".pem");
        }
        const std::vector<X509Ptr> certs = readCerts(pem);
        if (certs.empty()) return error(tr("No such authority."));
        const QString out = uniqueOut(slug(commonName(certs.front().get())), "crt");
        return writeFile(out, pem) ? done(out) : error(tr("Couldn't save to Documents."));
    }
    return error(tr("Nothing to export."));
}

QString CertificateManager::remove(const QString &kind, const QString &id)
{
    if (kind == "yours") {
        if (!safeId(id)) return tr("No such certificate.");
        const QString dir = storeBase() + "/yours/" + id;
        if (!QFileInfo(dir).isDir()) return tr("No such certificate.");
        if (!QFile::moveToTrash(dir)) return tr("Couldn't move it to the Trash.");
        touch();
        return {};
    }
    if (kind == "people") {
        if (!isFingerprint(id) || !QFile::remove(storeBase() + "/people/" + id + ".pem")) return tr("Couldn't remove it.");
        touch();
        return {};
    }
    if (kind == "authorities" && id.startsWith("added:")) {
        const QString fp = id.section(':', 1);
        if (!isFingerprint(fp) || !QFile::remove(storeBase() + "/authorities/" + fp + ".pem")) return tr("Couldn't remove it.");
        touch();
        return {};
    }
    return tr("Authorities that come with Zirah can be turned off, not removed.");
}

QString CertificateManager::setTrusted(const QString &id, bool trusted)
{
    const QString fp = id.section(':', 1);
    if (!isFingerprint(fp)) return tr("No such authority.");
    const QString file = storeBase() + "/distrusted/" + fp + ".pem";
    if (trusted) {
        QFile::remove(file);
    } else {
        const SystemCa *ca = systemCa(fp);
        QByteArray pem = ca ? toPem(ca->cert.get()) : readFile(storeBase() + "/authorities/" + fp + ".pem");
        if (pem.isEmpty()) return tr("No such authority.");
        if (!ensureStore() || !writeFile(file, pem)) return tr("Couldn't save the change.");
    }
    touch();
    return {};
}
