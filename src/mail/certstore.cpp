#include "certstore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimeZone>

#include <sys/stat.h>

namespace mail
{
namespace
{
QByteArray readFile(const QString &path, qint64 limit = 4 * 1024 * 1024)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.read(limit);
}

QDateTime fromAsn1(const ASN1_TIME *t)
{
    if (!t) return {};
    struct tm tm{};
    if (!ASN1_TIME_to_tm(t, &tm)) return {};
    return QDateTime(QDate(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday), QTime(tm.tm_hour, tm.tm_min, tm.tm_sec), QTimeZone::UTC);
}

QString nameEntry(X509_NAME *name, int nid)
{
    if (!name) return {};
    const int i = X509_NAME_get_index_by_NID(name, nid, -1);
    if (i < 0) return {};
    ASN1_STRING *s = X509_NAME_ENTRY_get_data(X509_NAME_get_entry(name, i));
    unsigned char *utf8 = nullptr;
    const int n = ASN1_STRING_to_UTF8(&utf8, s);
    if (n < 0) return {};
    const QString out = QString::fromUtf8(reinterpret_cast<const char *>(utf8), n);
    OPENSSL_free(utf8);
    return out;
}

bool writeFile(const QString &path, const QByteArray &data)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(data);
    return f.commit();
}
}

bool CertStore::Identity::validNow() const
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    return (!notBefore.isValid() || notBefore <= now) && (!notAfter.isValid() || now <= notAfter);
}

CertStore::CertStore(const QString &base) : m_base(base) {}

QString CertStore::defaultBase()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/zirah/certificates";
}

QString CertStore::systemBundle() { return QStringLiteral("/etc/ssl/certs/ca-certificates.crt"); }

bool CertStore::makePrivateDir(const QString &path)
{
    if (!QDir().mkpath(path)) return false;
    return ::chmod(QFile::encodeName(path).constData(), 0700) == 0;
}

// ---- helpers ------------------------------------------------------------------

QString CertStore::fingerprint(X509 *cert)
{
    unsigned char md[EVP_MAX_MD_SIZE];
    unsigned int n = 0;
    if (!cert || !X509_digest(cert, EVP_sha256(), md, &n)) return {};
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(md), n).toHex());
}

QStringList CertStore::emailsOf(X509 *cert)
{
    QStringList out;
    if (!cert) return out;
    if (auto *names = static_cast<GENERAL_NAMES *>(X509_get_ext_d2i(cert, NID_subject_alt_name, nullptr, nullptr))) {
        for (int i = 0; i < sk_GENERAL_NAME_num(names); ++i) {
            const GENERAL_NAME *gn = sk_GENERAL_NAME_value(names, i);
            if (gn->type != GEN_EMAIL) continue;
            const ASN1_IA5STRING *s = gn->d.rfc822Name;
            const QString e = QString::fromLatin1(reinterpret_cast<const char *>(ASN1_STRING_get0_data(s)), ASN1_STRING_length(s)).trimmed().toLower();
            if (!e.isEmpty() && !out.contains(e)) out << e;
        }
        GENERAL_NAMES_free(names);
    }
    if (out.isEmpty()) {
        const QString e = nameEntry(X509_get_subject_name(cert), NID_pkcs9_emailAddress).trimmed().toLower();
        if (!e.isEmpty()) out << e;
    }
    return out;
}

QString CertStore::commonName(X509 *cert)
{
    QString cn = nameEntry(X509_get_subject_name(cert), NID_commonName);
    if (cn.isEmpty()) cn = emailsOf(cert).value(0);
    return cn;
}

QString CertStore::issuerName(X509 *cert)
{
    X509_NAME *issuer = X509_get_issuer_name(cert);
    QString n = nameEntry(issuer, NID_commonName);
    if (n.isEmpty()) n = nameEntry(issuer, NID_organizationName);
    return n;
}

QDateTime CertStore::notBefore(X509 *cert) { return fromAsn1(X509_get0_notBefore(cert)); }
QDateTime CertStore::notAfter(X509 *cert) { return fromAsn1(X509_get0_notAfter(cert)); }

bool CertStore::selfSigned(X509 *cert)
{
    return cert && (X509_get_extension_flags(cert) & EXFLAG_SS);
}

X509Ptr CertStore::readPem(const QByteArray &pem)
{
    BioPtr bio = memBio(pem);
    return X509Ptr(PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr));
}

std::vector<X509Ptr> CertStore::readAllPem(const QByteArray &pem)
{
    std::vector<X509Ptr> out;
    BioPtr bio = memBio(pem);
    while (X509 *x = PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr)) out.push_back(X509Ptr(x));
    ERR_clear_error();   // the end of the data reads as an error
    return out;
}

QByteArray CertStore::toPem(X509 *cert)
{
    BioPtr bio = newMemBio();
    if (!cert || !PEM_write_bio_X509(bio.get(), cert)) return {};
    return bioBytes(bio.get());
}

// ---- yours --------------------------------------------------------------------

QList<CertStore::Identity> CertStore::yours() const
{
    QList<Identity> out;
    const QDir dir(m_base + "/yours");
    for (const QString &id : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString d = dir.filePath(id);
        const std::vector<X509Ptr> certs = readAllPem(readFile(d + "/cert.pem"));
        if (certs.empty()) continue;
        X509 *cert = certs.front().get();
        Identity i;
        i.id = id;
        i.dir = d;
        i.emails = emailsOf(cert);
        i.notBefore = notBefore(cert);
        i.notAfter = notAfter(cert);
        i.issuer = issuerName(cert);
        i.fingerprint = fingerprint(cert);
        const QJsonObject meta = QJsonDocument::fromJson(readFile(d + "/meta.json", 64 * 1024)).object();
        i.name = meta.value("name").toString();
        if (i.name.isEmpty()) i.name = commonName(cert);
        for (const QJsonValue &p : meta.value("purposes").toArray()) i.purposes << p.toString();
        const QByteArray key = readFile(d + "/key.pem", 256 * 1024);
        i.hasKey = key.contains("PRIVATE KEY-----");
        i.keyLocked = key.contains("ENCRYPTED PRIVATE KEY") || key.contains("Proc-Type: 4,ENCRYPTED");
        out << i;
    }
    return out;
}

std::optional<CertStore::Identity> CertStore::yoursFor(const QString &email, const QString &purpose) const
{
    const QString e = email.trimmed().toLower();
    std::optional<Identity> best;
    for (const Identity &i : yours()) {
        if (!i.emails.contains(e) || !i.hasKey || i.keyLocked || !i.validNow()) continue;
        if (!i.purposes.isEmpty() && !i.purposes.contains(purpose)) continue;
        if (!best || i.notAfter > best->notAfter) best = i;
    }
    return best;
}

bool CertStore::load(const Identity &identity, X509Ptr &cert, PkeyPtr &key, X509StackPtr &chain, QString *error) const
{
    std::vector<X509Ptr> certs = readAllPem(readFile(identity.dir + "/cert.pem"));
    if (certs.empty()) {
        if (error) *error = QObject::tr("The certificate file of “%1” can't be read.").arg(identity.name);
        return false;
    }
    const QByteArray keyPem = readFile(identity.dir + "/key.pem", 256 * 1024);   // must outlive the BIO
    BioPtr kb = memBio(keyPem);
    // No passphrase prompt: a locked key fails here and the caller says so.
    PkeyPtr k(PEM_read_bio_PrivateKey(kb.get(), nullptr, [](char *, int, int, void *) { return 0; }, nullptr));
    if (!k) {
        ERR_clear_error();
        if (error) *error = identity.keyLocked ? QObject::tr("The key of “%1” has a passphrase, which Mail can't ask for yet.").arg(identity.name)
                                               : QObject::tr("The key of “%1” can't be read.").arg(identity.name);
        return false;
    }
    if (X509_check_private_key(certs.front().get(), k.get()) != 1) {
        ERR_clear_error();
        if (error) *error = QObject::tr("The key of “%1” doesn't belong to its certificate.").arg(identity.name);
        return false;
    }
    cert = std::move(certs.front());
    key = std::move(k);
    chain = newStack();
    for (size_t i = 1; i < certs.size(); ++i) sk_X509_push(chain.get(), certs[i].release());
    return true;
}

// ---- people -------------------------------------------------------------------

QList<CertStore::Person> CertStore::people() const
{
    QList<Person> out;
    const QDir dir(m_base + "/people");
    for (const QFileInfo &fi : dir.entryInfoList({"*.pem"}, QDir::Files, QDir::Name)) {
        X509Ptr cert = readPem(readFile(fi.filePath()));
        if (!cert) continue;
        Person p;
        p.path = fi.filePath();
        p.fingerprint = fingerprint(cert.get());
        p.emails = emailsOf(cert.get());
        p.name = commonName(cert.get());
        p.issuer = issuerName(cert.get());
        p.notAfter = notAfter(cert.get());
        out << p;
    }
    return out;
}

X509Ptr CertStore::personCert(const QString &email) const
{
    const QString e = email.trimmed().toLower();
    if (e.isEmpty()) return nullptr;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    X509Ptr best;
    const QDir dir(m_base + "/people");
    for (const QFileInfo &fi : dir.entryInfoList({"*.pem"}, QDir::Files, QDir::Name)) {
        X509Ptr cert = readPem(readFile(fi.filePath()));
        if (!cert || !emailsOf(cert.get()).contains(e)) continue;
        if (notBefore(cert.get()) > now || notAfter(cert.get()) < now) continue;
        // Only certificates that may encrypt (no key usage at all means any use)
        const uint32_t ku = X509_get_key_usage(cert.get());
        if (ku != UINT32_MAX && !(ku & (KU_KEY_ENCIPHERMENT | KU_KEY_AGREEMENT))) continue;
        if (!best || notAfter(cert.get()) > notAfter(best.get())) best = std::move(cert);
    }
    return best;
}

QString CertStore::savePerson(X509 *cert, QString *error) const
{
    const QString fp = fingerprint(cert);
    if (fp.isEmpty()) {
        if (error) *error = QObject::tr("That certificate can't be read.");
        return {};
    }
    if (!makePrivateDir(m_base) || !makePrivateDir(m_base + "/people")) {
        if (error) *error = QObject::tr("The certificates folder can't be made.");
        return {};
    }
    const QString path = m_base + "/people/" + fp + ".pem";
    if (QFileInfo::exists(path)) return path;
    if (!writeFile(path, toPem(cert))) {
        if (error) *error = QObject::tr("The certificate couldn't be saved.");
        return {};
    }
    return path;
}

bool CertStore::hasSaved(X509 *cert) const
{
    return cert && QFileInfo::exists(m_base + "/people/" + fingerprint(cert) + ".pem");
}

// ---- trust --------------------------------------------------------------------

QSet<QString> CertStore::distrusted() const
{
    QSet<QString> out;
    const QDir dir(m_base + "/distrusted");
    for (const QFileInfo &fi : dir.entryInfoList({"*.pem"}, QDir::Files)) {
        out.insert(fi.completeBaseName().toLower());
        // The name is the fingerprint, but go by the content when it can be read
        if (X509Ptr c = readPem(readFile(fi.filePath()))) out.insert(fingerprint(c.get()));
    }
    return out;
}

StorePtr CertStore::trustStore() const
{
    StorePtr store(X509_STORE_new());
    const QSet<QString> off = distrusted();
    auto add = [&](const QByteArray &pem) {
        for (X509Ptr &c : readAllPem(pem))
            if (!off.contains(fingerprint(c.get()))) X509_STORE_add_cert(store.get(), c.get());
    };
    add(readFile(systemBundle(), 16 * 1024 * 1024));
    const QDir dir(m_base + "/authorities");
    for (const QFileInfo &fi : dir.entryInfoList({"*.pem"}, QDir::Files)) add(readFile(fi.filePath()));
    ERR_clear_error();   // duplicates between the two are fine
    return store;
}
}
