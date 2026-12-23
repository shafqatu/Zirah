// Tests for Mail without a mail server: MIME reading and writing, the HTML
// cleaner, S/MIME against messages made by the openssl command line, Mail's
// own signing and encryption, the secret file, the OAuth listener and the
// XOAUTH2 sign-in Mail makes on IMAP itself.
//
//   make-samples.sh /tmp/s && zirah-mail-tests /tmp/s
//
// Writes our-signed.eml and our-encrypted.eml into the samples folder so
// `openssl cms -verify` and `-decrypt` can check them too.
#include "accounts.h"
#include "certstore.h"
#include "mime.h"
#include "net.h"
#include "oauth.h"
#include "secrets.h"
#include "smime.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QUrlQuery>
#include <QEventLoop>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>

using namespace mail;

static int failures = 0, checks = 0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++failures; std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_EQ(a, b) do { ++checks; const auto _a = (a); const auto _b = (b); if (!(_a == _b)) { ++failures; \
    std::fprintf(stderr, "FAIL %s:%d: %s == %s\n   got: %s\n  want: %s\n", __FILE__, __LINE__, #a, #b, \
                 qPrintable(QVariant::fromValue(_a).toString()), qPrintable(QVariant::fromValue(_b).toString())); } } while (0)

static QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
static void writeAll(const QString &path, const QByteArray &data)
{
    QFile f(path);
    if (f.open(QIODevice::WriteOnly)) f.write(data);
}

static void testMime()
{
    // Content-Type parameters, quoted and RFC 2231
    const mime::ContentType ct = mime::parseContentType(
        R"(multipart/signed; protocol="application/pkcs7-signature"; micalg=sha-256; boundary="a;b")");
    CHECK_EQ(ct.type, QString("multipart/signed"));
    CHECK_EQ(ct.params.value("boundary"), QString("a;b"));
    CHECK_EQ(ct.params.value("micalg"), QString("sha-256"));
    const mime::ContentType ct2 = mime::parseContentType("application/pdf; name*0*=utf-8''Gr%C3%BC; name*1*=%C3%9Fe.pdf");
    CHECK_EQ(ct2.params.value("name"), QString::fromUtf8("Grüße.pdf"));

    // Quoted-printable: short lines, encoded '=', "From " and trailing space, non-ASCII
    const QByteArray qp = mime::quotedPrintable((QString::fromUtf8("From here = there \nCafé ") + QString(100, 'x') + "\n.dot\n").toUtf8());
    for (const QByteArray &line : qp.split('\n')) CHECK(line.size() <= 77);
    CHECK(qp.startsWith("=46rom here =3D there=20\r\n"));
    CHECK(qp.contains("Caf=C3=A9"));
    CHECK(qp.contains("\r\n=2Edot"));

    // Addresses
    const QList<mime::Address> list = mime::parseAddresses(R"("Lee, Dana" <dana@example.com>, sam@example.com; Priya <priya@example.com>)");
    CHECK_EQ(list.size(), 3);
    CHECK_EQ(list.value(0).name, QString("Lee, Dana"));
    CHECK_EQ(list.value(0).email, QString("dana@example.com"));
    CHECK_EQ(list.value(1).email, QString("sam@example.com"));
    CHECK(mime::plausibleEmail("dana@example.com"));
    CHECK(!mime::plausibleEmail("dana@example"));
    CHECK(!mime::plausibleEmail("da na@example.com"));
    CHECK_EQ(mime::encodeAddress({"Lee, Dana", "dana@example.com"}), QByteArray(R"("Lee, Dana" <dana@example.com>)"));

    // A message with a non-ASCII subject, name and attachment, read back by vmime
    mime::Outgoing o;
    o.from = {QString::fromUtf8("Zoë Example"), "zoe@example.com"};
    o.to = {{"Dana Lee", "dana@example.com"}};
    o.cc = {{"", "sam@example.com"}};
    o.subject = QString::fromUtf8("Grüße aus Köln — a rather long subject line that needs folding across lines to stay short");
    o.text = QString::fromUtf8("Hallo Dana,\n\nfünf Äpfel. A line with = and trailing space \n\nZoë\n");
    o.attachments = {{QString::fromUtf8("Bericht ü.pdf"), "application/pdf", {}, QByteArray("%PDF-1.4 test\x00\x01\xff", 17)}};
    const QByteArray msg = mime::buildHeaders(o, mime::newMessageId(o.from.email), QDateTime::currentDateTime()) + mime::buildContent(o);
    for (const QByteArray &line : msg.split('\n')) {
        CHECK(line.size() <= 78);
        if (line.size() > 78) std::fprintf(stderr, "  long line: %s\n", line.constData());
    }
    CHECK(!msg.contains("\n\n") || msg.contains("\r\n\r\n"));
    CHECK(!QRegularExpression("[^\\r]\\n").match(QString::fromLatin1(msg)).hasMatch());   // CRLF only
    const mime::Envelope e = mime::envelopeOf(msg);
    CHECK_EQ(e.subject, o.subject);
    CHECK_EQ(e.from.name, o.from.name);
    CHECK_EQ(e.from.email, o.from.email);
    CHECK_EQ(e.to.size(), 1);
    CHECK_EQ(e.cc.value(0).email, QString("sam@example.com"));
    const mime::Body b = mime::parseBody(msg);
    CHECK_EQ(b.plain.trimmed(), o.text.trimmed());
    CHECK_EQ(b.attachments.size(), 1);
    CHECK_EQ(b.attachments.value(0).name, o.attachments[0].name);
    CHECK_EQ(b.attachments.value(0).data, o.attachments[0].data);

    // Replies
    CHECK_EQ(mime::replySubject("Re: x"), QString("Re: x"));
    CHECK_EQ(mime::replySubject("x"), QString("Re: x"));
    CHECK_EQ(mime::forwardSubject("Fw: x"), QString("Fw: x"));
    CHECK(mime::quoted("a\nb", e).contains("> a\n> b"));

    // Plain text to rich text
    const QString html = mime::plainToHtml("See https://example.com/a. <b>\n> quoted", "#777");
    CHECK(html.contains("<a href=\"https://example.com/a\">"));
    CHECK(html.contains("&lt;b&gt;"));
    CHECK(html.contains("color:#777"));
}

static void testSanitizer(const QString &samples)
{
    const QByteArray raw = readAll(samples + "/tests/04-photos.eml");
    const mime::Body b = mime::parseBody(raw);
    CHECK(b.html.contains("<script>"));
    CHECK_EQ(b.related.size(), 1);
    CHECK_EQ(b.attachments.size(), 1);
    CHECK_EQ(b.related.value(0).contentId, QString("lake@example.com"));
    QStringList asked;
    const mime::Html clean = mime::sanitizeHtml(b.html, false, [&](const QString &src) { asked << src; return QString("image://mailpart/1/0"); });
    CHECK_EQ(clean.blocked, 1);
    CHECK(asked.contains("cid:lake@example.com"));
    CHECK(!clean.html.contains("script", Qt::CaseInsensitive));
    CHECK(!clean.html.contains("alert"));
    CHECK(!clean.html.contains("tracker.example.com"));
    CHECK(!clean.html.contains("javascript", Qt::CaseInsensitive));
    CHECK(!clean.html.contains("<form", Qt::CaseInsensitive));
    CHECK(!clean.html.contains("<input", Qt::CaseInsensitive));
    CHECK(clean.html.contains("image://mailpart/1/0"));
    CHECK(clean.html.contains("https://example.com/album"));
    CHECK(clean.html.contains("Not a link"));
    const mime::Html allowed = mime::sanitizeHtml(b.html, true, {});
    CHECK_EQ(allowed.blocked, 0);
    CHECK(allowed.html.contains("https://tracker.example.com/pixel.gif"));
    CHECK(!allowed.html.contains("s.css"));   // stylesheets never load
    const mime::Html css = mime::sanitizeHtml("<p style=\"background: url(https://x.example.com/a.png)\">x</p>"
                                              "<style>@import url(https://x.example.com/b.css); p{background-image:url(https://x.example.com/c.png)}</style>"
                                              "<table background=\"https://x.example.com/d.png\"><tr><td>y</td></tr></table>", false, {});
    CHECK(!css.html.contains("x.example.com"));
    CHECK_EQ(mime::snippetOf(b).left(30), QString("Here are the ones from the hik"));
}

static void testSmime(const QString &samples)
{
    QTemporaryDir tmp;
    const QString base = tmp.path() + "/certificates";
    CertStore store(base);
    QDir().mkpath(base + "/yours/alex");
    QDir().mkpath(base + "/authorities");
    QFile::copy(samples + "/keys/alex.pem", base + "/yours/alex/cert.pem");
    QFile::copy(samples + "/keys/alex.p8", base + "/yours/alex/key.pem");
    writeAll(base + "/yours/alex/meta.json", R"({"name": "Alex test", "purposes": ["email-sign", "email-encrypt"], "created": "2026-11-01"})");
    const QByteArray caPem = readAll(samples + "/keys/ca.pem");
    X509Ptr ca = CertStore::readPem(caPem);
    CHECK(ca != nullptr);

    // An authority nobody added: the signature is good, the signer unknown
    smime::Layers l = smime::unwrap(readAll(samples + "/tests/signed.eml"), "dana@example.com", store, true);
    CHECK(l.signedMsg);
    CHECK_EQ(l.sig.state, QString("warn"));
    CHECK_EQ(l.sig.code, QString("untrusted"));
    CHECK(!l.sig.saved);   // only good signers are kept

    writeAll(base + "/authorities/" + CertStore::fingerprint(ca.get()) + ".pem", caPem);
    l = smime::unwrap(readAll(samples + "/tests/signed.eml"), "dana@example.com", store, true);
    CHECK_EQ(l.sig.code, QString("ok"));
    CHECK_EQ(l.sig.state, QString("good"));
    CHECK_EQ(l.sig.signerName, QString("Dana Lee"));
    CHECK_EQ(l.sig.issuer, QString("Example Issuing CA"));
    CHECK(l.sig.validUntil.isValid());
    CHECK(l.sig.signedAt.isValid());
    CHECK(l.sig.saved);
    CHECK(store.hasPersonCert("dana@example.com"));
    CHECK(mime::parseBody(l.content).plain.contains("countersign by Friday"));
    CHECK_EQ(mime::parseBody(l.content).attachments.value(0).name, QString("Q1-order-contract.pdf"));

    l = smime::unwrap(readAll(samples + "/tests/tampered.eml"), "dana@example.com", store, true);
    CHECK_EQ(l.sig.code, QString("tampered"));
    CHECK_EQ(l.sig.state, QString("bad"));

    l = smime::unwrap(readAll(samples + "/tests/mismatch.eml"), "dana@example.org", store, true);
    CHECK_EQ(l.sig.code, QString("mismatch"));

    l = smime::unwrap(readAll(samples + "/tests/selfsigned.eml"), "mallory@example.net", store, true);
    CHECK_EQ(l.sig.code, QString("selfsigned"));
    CHECK(!store.hasPersonCert("mallory@example.net"));

    l = smime::unwrap(readAll(samples + "/tests/opaque.eml"), "updates@example.com", store, true);
    CHECK_EQ(l.sig.code, QString("ok"));
    CHECK(mime::parseBody(l.content).plain.contains("Security update 0.0.2"));

    // Signed inside, encrypted outside
    l = smime::unwrap(readAll(samples + "/tests/01-secure.eml"), "dana@example.com", store, true);
    CHECK(l.encrypted);
    CHECK(l.decrypted);
    CHECK_EQ(l.decryptedWith, QString("Alex test"));
    CHECK(l.signedMsg);
    CHECK_EQ(l.sig.code, QString("ok"));
    CHECK(mime::parseBody(l.content).plain.contains("countersign"));

    l = smime::unwrap(readAll(samples + "/tests/not-for-alex.eml"), "x@example.com", store, true);
    CHECK(l.encrypted);
    CHECK(!l.decrypted);
    CHECK_EQ(l.decryptProblem, QString("nokey"));

    // An authority the person turned off
    QDir().mkpath(base + "/distrusted");
    writeAll(base + "/distrusted/" + CertStore::fingerprint(ca.get()) + ".pem", caPem);
    l = smime::unwrap(readAll(samples + "/tests/signed.eml"), "dana@example.com", store, false);
    CHECK_EQ(l.sig.code, QString("distrusted"));
    QFile::remove(base + "/distrusted/" + CertStore::fingerprint(ca.get()) + ".pem");

    // Microsoft protection
    CHECK_EQ(mime::protectionOf(mime::parseBody(readAll(samples + "/tests/02-ome.eml"))).kind, QString("ome"));
    const mime::Protection ome = mime::protectionOf(mime::parseBody(readAll(samples + "/tests/02-ome.eml")));
    CHECK(ome.link.startsWith("https://outlook.office365.com/Encryption/retrieve.ashx?"));
    CHECK(ome.linkIsMicrosoft);
    CHECK_EQ(mime::protectionOf(mime::parseBody(readAll(samples + "/tests/rpmsg.eml"))).kind, QString("rpmsg"));
    CHECK(mime::protectionOf(mime::parseBody(readAll(samples + "/tests/04-photos.eml"))).kind.isEmpty());

    // Mail's own signing and encryption, read back by Mail (openssl checks them in the script)
    const std::optional<CertStore::Identity> me = store.yoursFor("alex@example.com", "email-sign");
    CHECK(me.has_value());
    if (!me) return;
    X509Ptr cert;
    PkeyPtr key;
    X509StackPtr chain;
    QString error;
    CHECK(store.load(*me, cert, key, chain, &error));
    mime::Outgoing o;
    o.from = {"Alex Example", "alex@example.com"};
    o.to = {{"Dana Lee", "dana@example.com"}};
    o.subject = "Countersigned";
    o.text = "Hi Dana,\n\nFrom now on, signed.\n\nAlex\n";
    o.attachments = {{"contract.pdf", "application/pdf", {}, readAll(samples + "/keys/contract.pdf")}};
    const QByteArray content = mime::buildContent(o);
    const QByteArray headers = mime::buildHeaders(o, mime::newMessageId(o.from.email), QDateTime::currentDateTime());
    const QByteArray signedEntity = smime::sign(content, cert.get(), key.get(), chain.get(), &error);
    CHECK(!signedEntity.isEmpty());
    writeAll(samples + "/our-signed.eml", headers + signedEntity);
    l = smime::unwrap(headers + signedEntity, "alex@example.com", store, false);
    CHECK_EQ(l.sig.code, QString("ok"));
    CHECK_EQ(mime::parseBody(l.content).plain, o.text);

    X509Ptr dana = store.personCert("dana@example.com");
    CHECK(dana != nullptr);
    const QByteArray enc = smime::encrypt(signedEntity, {dana.get(), cert.get()}, &error);
    CHECK(!enc.isEmpty());
    CHECK(enc.contains("smime-type=enveloped-data"));
    writeAll(samples + "/our-encrypted.eml", headers + enc);
    l = smime::unwrap(headers + enc, "alex@example.com", store, false);
    CHECK(l.decrypted);   // the sender can read their own Sent copy
    CHECK_EQ(l.sig.code, QString("ok"));
    CHECK_EQ(mime::parseBody(l.content).attachments.value(0).data, readAll(samples + "/keys/contract.pdf"));

    // Loading the identity again after signing (sending loads it twice)
    {
        X509Ptr c2; PkeyPtr k2; X509StackPtr ch2; QString e2;
        const bool again = store.load(*me, c2, k2, ch2, &e2);
        if (!again) std::fprintf(stderr, "  second load: %s / %s\n", qPrintable(e2), qPrintable(opensslError()));
        CHECK(again);
    }

    // Header rows for the list
    const QVariantMap row = net::rowFromMessage(readAll(samples + "/tests/01-secure.eml"));
    CHECK(row.value("encrypted").toBool());
    CHECK_EQ(row.value("from").toString(), QString("Dana Lee"));
    const QVariantMap row2 = net::rowFromMessage(readAll(samples + "/tests/signed.eml"));
    CHECK(row2.value("signed").toBool());
    CHECK(row2.value("attachment").toBool());
    const QVariantMap row3 = net::rowFromMessage(readAll(samples + "/tests/rpmsg.eml"));
    CHECK(row3.value("protected").toBool());
}

// A stand-in for the keyring's control socket (src/keyring/control.h): it
// answers each connection from a list, and keeps what it was sent
struct FakeKeyring
{
    struct Request { char op = 0; QList<QByteArray> fields; };
    QList<Request> seen;
    int fd = -1;
    std::thread thread;
    FakeKeyring(const QString &path, QList<QPair<int, QByteArray>> answers)
    {
        fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        const QByteArray p = QFile::encodeName(path);
        std::memcpy(addr.sun_path, p.constData(), size_t(p.size()));
        ::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr);
        ::listen(fd, 4);
        thread = std::thread([this, answers] {
            for (const auto &answer : answers) {
                const int c = ::accept(fd, nullptr, nullptr);
                if (c < 0) return;
                QByteArray in;
                char buf[4096];
                Request r;
                for (;;) {   // the whole frame: magic, op, count, then length-prefixed fields
                    const ssize_t n = ::recv(c, buf, sizeof buf, 0);
                    if (n <= 0) break;
                    in.append(buf, n);
                    if (in.size() < 6) continue;
                    qsizetype pos = 6;
                    QList<QByteArray> fields;
                    bool whole = true;
                    for (int i = 0; i < uchar(in.at(5)) && whole; ++i) {
                        if (pos + 4 > in.size()) { whole = false; break; }
                        const auto *b = reinterpret_cast<const unsigned char *>(in.constData() + pos);
                        const qsizetype len = (b[0] << 24) | (b[1] << 16) | (b[2] << 8) | b[3];
                        if (pos + 4 + len > in.size()) { whole = false; break; }
                        fields << in.mid(pos + 4, len);
                        pos += 4 + len;
                    }
                    if (!whole) continue;
                    if (in.startsWith("FKR1")) r = {in.at(4), fields};
                    break;
                }
                seen << r;
                QByteArray out(1, char(answer.first));
                const quint32 n = quint32(answer.second.size());
                out.append(char(n >> 24)).append(char(n >> 16)).append(char(n >> 8)).append(char(n)).append(answer.second);
                ::send(c, out.constData(), size_t(out.size()), MSG_NOSIGNAL);
                ::close(c);
            }
        });
    }
    ~FakeKeyring()
    {
        if (thread.joinable()) thread.join();
        ::close(fd);
    }
};

static void testKeyringSocket()
{
    // Mail's passwords over Zirah's keyring socket: what it sends, and what it makes of the answers
    QTemporaryDir run;
    QDir().mkpath(run.path() + "/zirah-keyring");
    const QByteArray before = qgetenv("XDG_RUNTIME_DIR");
    qputenv("XDG_RUNTIME_DIR", QFile::encodeName(run.path()));
    CHECK_EQ(keyringSocketPath(), run.path() + "/zirah-keyring/control");
    CHECK(!keyringAvailable());
    {
        // stored; read; nothing there (4); deleted (0, "1"); not allowed (5); and a reply cut short
        FakeKeyring k(keyringSocketPath(), {{0, {}}, {0, "s3cret wörd"}, {4, {}}, {0, "1"}, {5, {}}});
        CHECK(keyringAvailable());
        auto s = makeKeyringSecretStore();
        CHECK_EQ(s->kind(), QString("keyring"));
        CHECK(s->write("acc1", "password", "s3cret wörd"));
        CHECK_EQ(s->read("acc1", "password"), QByteArray("s3cret wörd"));
        CHECK(s->read("acc1", "refresh_token").isEmpty());
        s->removeAccount("acc1");
        CHECK(s->read("acc1", "password").isEmpty());
        k.thread.join();
        CHECK_EQ(k.seen.size(), qsizetype(5));
        const QByteArray mine = R"({"account":"acc1","key":"password","xdg:schema":"org.zirah.Mail"})";
        CHECK_EQ(QByteArray(1, k.seen.value(0).op), QByteArray("P"));
        CHECK_EQ(k.seen.value(0).fields.value(0), mine);
        CHECK_EQ(k.seen.value(0).fields.value(1), QByteArray("Zirah Mail: acc1 password"));
        CHECK_EQ(k.seen.value(0).fields.value(2), QByteArray("s3cret wörd"));
        CHECK_EQ(QByteArray(1, k.seen.value(1).op), QByteArray("G"));
        CHECK_EQ(k.seen.value(1).fields, QList<QByteArray>{mine});
        CHECK_EQ(k.seen.value(2).fields.value(0), QByteArray(R"({"account":"acc1","key":"refresh_token","xdg:schema":"org.zirah.Mail"})"));
        CHECK_EQ(QByteArray(1, k.seen.value(3).op), QByteArray("D"));
        CHECK_EQ(k.seen.value(3).fields, QList<QByteArray>{R"({"account":"acc1","xdg:schema":"org.zirah.Mail"})"});
    }
    // The socket left with nobody answering: nothing kept, nothing read
    auto s = makeKeyringSecretStore();
    CHECK(!s->write("acc1", "password", "x"));
    CHECK(s->read("acc1", "password").isEmpty());
    if (before.isNull()) qunsetenv("XDG_RUNTIME_DIR");
    else qputenv("XDG_RUNTIME_DIR", before);
}

static void testSecrets()
{
    QTemporaryDir tmp;
    const QString path = tmp.path() + "/mail/secrets.json";
    auto s = makeFileSecretStore(path);
    CHECK(s->write("acc1", "password", "p@ss wörd+/="));
    CHECK(s->write("acc2", "refresh_token", "1//0abc"));
    CHECK_EQ(s->read("acc1", "password"), QByteArray("p@ss wörd+/="));
    struct stat st{};
    CHECK(::stat(QFile::encodeName(path).constData(), &st) == 0 && (st.st_mode & 0777) == 0600);
    CHECK(::stat(QFile::encodeName(tmp.path() + "/mail").constData(), &st) == 0 && (st.st_mode & 0777) == 0700);
    s->removeAccount("acc1");
    CHECK(s->read("acc1", "password").isEmpty());
    CHECK_EQ(s->read("acc2", "refresh_token"), QByteArray("1//0abc"));
    // Nothing secret in mail.json
    Account a = preset("google", "alex@example.com");
    a.id = "acc1";
    for (const QString &k : a.toJson().keys()) CHECK(!k.contains("pass") && !k.contains("token") && !k.contains("secret"));
    CHECK_EQ(a.imap.host, QString("imap.gmail.com"));
    CHECK_EQ(a.smtp.port, 465);
    Account m = preset("microsoft", "alex@example.com");
    CHECK_EQ(m.smtp.host, QString("smtp.office365.com"));
    CHECK_EQ(m.smtp.security, QString("starttls"));
    Account other = preset("other", "alex@mail.example.org");
    CHECK_EQ(other.imap.host, QString("imap.mail.example.org"));
}

static void testSharedAccounts()
{
    // Mail's old list moves into the shared one (Control Panel › Accounts) with the same ids
    QTemporaryDir tmp;
    qputenv("ZIRAH_ACCOUNTS_FILE", (tmp.path() + "/accounts.json").toUtf8());
    QFile old(tmp.path() + "/mail.json");
    CHECK(old.open(QIODevice::WriteOnly));
    Account g = preset("google", "alex@example.com");
    g.id = "k3j2m0q9zt";
    g.name = "Alex Morgan";
    Account o = preset("other", "alex@example.net");
    o.id = "p8x1w2r7aa";
    old.write(QJsonDocument(QJsonObject{{"version", 1}, {"accounts", QJsonArray{g.toJson(), o.toJson()}}}).toJson());
    old.close();
    const QList<Account> list = loadAccounts();
    CHECK_EQ(list.size(), qsizetype(2));
    CHECK(QFile::exists(tmp.path() + "/accounts.json"));
    CHECK(QFile::exists(tmp.path() + "/mail.json"));   // left as it was
    CHECK(!list.isEmpty() && list.first().id == "k3j2m0q9zt" && list.first().imap.host == "imap.gmail.com");
    // A calendar part added elsewhere stays when Mail saves; removing in Mail drops only the Mail part
    QFile shared(tmp.path() + "/accounts.json");
    CHECK(shared.open(QIODevice::ReadOnly));
    QJsonObject root = QJsonDocument::fromJson(shared.readAll()).object();
    shared.close();
    QJsonArray entries = root.value("accounts").toArray();
    QJsonObject first = entries.first().toObject();
    first["calendar"] = QJsonObject{{"on", true}};
    first["files"] = QJsonObject{{"on", false}};   // a part Mail doesn't know is kept
    entries[0] = first;
    root["accounts"] = entries;
    CHECK(shared.open(QIODevice::WriteOnly | QIODevice::Truncate));
    shared.write(QJsonDocument(root).toJson());
    shared.close();
    CHECK(saveAccounts({list.at(1)}));
    CHECK(shared.open(QIODevice::ReadOnly));
    entries = QJsonDocument::fromJson(shared.readAll()).object().value("accounts").toArray();
    shared.close();
    CHECK_EQ(entries.size(), qsizetype(2));
    CHECK(!entries.first().toObject().contains("mail") && entries.first().toObject().value("calendar").toObject().value("on").toBool());
    CHECK(entries.first().toObject().contains("files"));
    CHECK_EQ(loadAccounts().size(), qsizetype(1));
    CHECK(saveAccounts({}));
    CHECK(shared.open(QIODevice::ReadOnly));
    entries = QJsonDocument::fromJson(shared.readAll()).object().value("accounts").toArray();
    shared.close();
    CHECK_EQ(entries.size(), qsizetype(1));   // the iCloud-less "other" one had nothing else: gone
    qunsetenv("ZIRAH_ACCOUNTS_FILE");
}

static void testOAuth()
{
    // S256: base64url(sha256("abc")), as `openssl dgst -sha256 -binary | base64` (url alphabet) gives it
    CHECK_EQ(pkceChallenge("abc"), QString("ungWv48Bz-pBQUDeXa4iI7ADYaOWF3qctBD_YfIAFa0"));
    CHECK(pkceVerifier().size() >= 43);

    // The loopback listener: a wrong state is ignored, a refusal ends the flow
    QTemporaryDir tmp;
    writeAll(tmp.path() + "/oauth.conf", "[google]\nclient_id=test-client\n");
    qputenv("ZIRAH_MAIL_OAUTH_CONF", QFile::encodeName(tmp.path() + "/oauth.conf"));
    qputenv("ZIRAH_MAIL_OAUTH_NO_BROWSER", "1");
    OAuthClient client = oauthClient("google");
    CHECK(client.configured());
    OAuthFlow flow(client, "alex@example.com");
    QString error;
    CHECK(flow.start(&error));
    const QUrl auth(flow.authUrl());
    const QUrlQuery q(auth);
    CHECK_EQ(q.queryItemValue("code_challenge_method"), QString("S256"));
    CHECK_EQ(q.queryItemValue("client_id"), QString("test-client"));
    CHECK_EQ(q.queryItemValue("prompt"), QString("consent"));
    {
        // Microsoft's page always asks which account (not the one the browser has), and asks for the id_token
        writeAll(tmp.path() + "/oauth.conf", "[google]\nclient_id=test-client\n[microsoft]\nclient_id=test-ms\n");
        OAuthFlow ms(oauthClient("microsoft"), "sam@msn.com");
        QString msError;
        CHECK(ms.start(&msError));
        const QUrlQuery mq{QUrl(ms.authUrl())};
        CHECK_EQ(mq.allQueryItemValues("prompt"), QStringList({"select_account"}));
        CHECK_EQ(mq.queryItemValue("login_hint", QUrl::FullyDecoded), QString("sam@msn.com"));
        CHECK(mq.queryItemValue("scope", QUrl::FullyDecoded).split(' ').contains("openid"));
        ms.cancel();
    }
    const QString redirect = q.queryItemValue("redirect_uri", QUrl::FullyDecoded);
    CHECK(redirect.startsWith("http://127.0.0.1:"));
    const QString state = q.queryItemValue("state", QUrl::FullyDecoded);
    QNetworkAccessManager nam;
    auto get = [&](const QString &url) {
        QNetworkReply *r = nam.get(QNetworkRequest(QUrl(url)));
        QEventLoop loop;
        QObject::connect(r, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        QTimer::singleShot(5000, &loop, &QEventLoop::quit);
        loop.exec();
        const QByteArray body = r->readAll();
        r->deleteLater();
        return body;
    };
    bool finished = false;
    Tokens got;
    QObject::connect(&flow, &OAuthFlow::finished, [&](const Tokens &t) { finished = true; got = t; });
    CHECK(get(redirect + "?code=abc&state=wrong").contains("didn't come from Mail"));
    CHECK(!finished);
    get(redirect + "?error=access_denied&state=" + QUrl::toPercentEncoding(state));
    CHECK(finished);
    CHECK(got.access.isEmpty());
    CHECK(got.error.contains("wasn't allowed"));
    qunsetenv("ZIRAH_MAIL_OAUTH_NO_BROWSER");
    qunsetenv("ZIRAH_MAIL_OAUTH_CONF");
}

// XOAUTH2 on IMAP as Mail's socket makes it (net.h says why), against the
// lines Outlook's and Gmail's servers really send
static void testImapSignIn()
{
    struct Script
    {
        std::vector<std::string> lines;
        size_t next = 0;
        std::string sent;
    };
    auto run = [](Script &s) {
        return net::imapXOAuth2([&s] { return s.next < s.lines.size() ? s.lines[s.next++] : std::string(); },
                                [&s](const std::string &bytes) { s.sent += bytes; }, "someone@msn.com", "tok-123");
    };
    const std::string answer = QByteArray("user=someone@msn.com\x01" "auth=Bearer tok-123\x01\x01").toBase64().toStdString();

    // Outlook says yes
    Script yes{{"* OK Microsoft Exchange IMAP4 service ready.", "+ ", "Z1 OK AUTHENTICATE completed."}};
    net::ImapSignIn r = run(yes);
    CHECK(r.tried && r.ok);
    CHECK(yes.sent == "Z1 AUTHENTICATE XOAUTH2\r\n" + answer + "\r\n");

    // Outlook says no: its own words, nothing of the token
    Script no{{"* OK Microsoft Exchange IMAP4 service ready.", "+ ", "Z1 NO AUTHENTICATE failed."}};
    r = run(no);
    CHECK(r.tried && !r.ok);
    CHECK_EQ(QString::fromStdString(r.serverWords), QString("NO AUTHENTICATE failed."));

    // Gmail first says why in base64 JSON, and wants an empty line for its last word
    const std::string why = QByteArray(R"({"status":"400","schemes":"Bearer","scope":"https://mail.google.com/"})").toBase64().toStdString();
    Script gmail{{"* OK Gimap ready for requests", "+ ", "+ " + why, "Z1 NO [AUTHENTICATIONFAILED] Invalid credentials (Failure)"}};
    r = run(gmail);
    CHECK(r.tried && !r.ok);
    CHECK(QString::fromStdString(r.serverWords).startsWith("NO [AUTHENTICATIONFAILED] Invalid credentials (Failure)"));
    CHECK(QString::fromStdString(r.serverWords).contains("\"status\":\"400\""));
    CHECK(gmail.sent == "Z1 AUTHENTICATE XOAUTH2\r\n" + answer + "\r\n\r\n");

    // A new CAPABILITY list on the way doesn't matter
    Script caps{{"* OK ready", "+ ", "* CAPABILITY IMAP4rev1 IDLE", "Z1 OK [CAPABILITY IMAP4rev1 IDLE] done"}};
    CHECK(run(caps).ok);

    // Signed in already, or going away: left for vmime, nothing sent
    Script pre{{"* PREAUTH welcome back"}};
    r = run(pre);
    CHECK(!r.tried && !r.ok && pre.sent.empty());
    CHECK(r.greeting == "* PREAUTH welcome back");
    Script bye{{"* BYE too busy"}};
    CHECK(!run(bye).tried);

    // The server goes away halfway
    Script gone{{"* OK ready", "+ "}};
    r = run(gone);
    CHECK(r.tried && !r.ok && !r.serverWords.empty());
    for (const Script *s : {&no, &gmail, &gone}) CHECK(s->sent.find("tok-123") == std::string::npos);   // only ever in base64
}

// Only with ZIRAH_MAIL_NET_TESTS=1: a made-up token to Outlook's and Gmail's
// servers, which refuse it (nothing is sent: signing in comes first). Mail
// gets as far as asking, and the servers' words reach the journal.
static QStringList g_logged;
static void keepLog(QtMsgType, const QMessageLogContext &, const QString &m)
{
    g_logged << m;
    std::fprintf(stderr, "  log: %s\n", qPrintable(m));
}

// Who Microsoft's page signed in, and who IMAP signs in as (net.h)
static void testSignInNames()
{
    auto jwt = [](const QJsonObject &claims) {
        auto b64 = [](const QByteArray &b) { return QString::fromLatin1(b.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)); };
        return b64(R"({"alg":"RS256","typ":"JWT"})") + "." + b64(QJsonDocument(claims).toJson(QJsonDocument::Compact)) + ".c2lnbmF0dXJl";
    };
    CHECK_EQ(idTokenName(jwt({{"preferred_username", "sam@outlook.com"}, {"email", "sam@msn.com"},
                              {"tid", "9188040d-6c67-4c5b-b112-36a304b66dad"}})), QString("sam@outlook.com"));
    CHECK_EQ(idTokenName(jwt({{"preferred_username", "+44 7700 900123"}, {"email", "sam@msn.com"}})), QString("sam@msn.com"));
    CHECK(idTokenName(jwt({{"name", "Sam"}})).isEmpty());
    CHECK(idTokenName("not a token").isEmpty());
    CHECK(idTokenName(QString()).isEmpty());

    Account a = preset("microsoft", "sam@msn.com");
    a.auth = "oauth2";
    a.username = "sam@outlook.com";   // the sign-in name first, then the address, then the first again twice
    CHECK_EQ(net::signInTries(a).join(' '), QString("sam@outlook.com sam@msn.com sam@outlook.com sam@outlook.com"));
    a.username = "Sam@MSN.com";
    CHECK_EQ(net::signInTries(a).join(' '), QString("Sam@MSN.com Sam@MSN.com Sam@MSN.com"));
    a.username.clear();
    CHECK_EQ(net::signInTries(a).join(' '), QString("sam@msn.com sam@msn.com sam@msn.com"));
    a.auth = "password";
    CHECK_EQ(net::signInTries(a).join(' '), QString("sam@msn.com"));

    for (const char *yes : {"a@outlook.com", "a@Outlook.de", "a@hotmail.co.uk", "a@live.com.au", "a@msn.com", "a@windowslive.com"})
        CHECK(net::personalMicrosoft(yes));
    for (const char *no : {"a@contoso.com", "a@gmail.com", "a@live.example.org", "a@outlookmail.com", "a@mail.outlook.example.com"})
        CHECK(!net::personalMicrosoft(no));
}

// Against tests/standin-imap.py (an Outlook-like IMAP that opens some
// mailboxes, as its file says), with its authority trusted: off unless
// ZIRAH_MAIL_STANDIN_IMAP=localhost:PORT
static void testStandIn()
{
    const QString at = qEnvironmentVariable("ZIRAH_MAIL_STANDIN_IMAP");
    if (at.isEmpty()) {
        std::printf("(the stand-in Outlook checks skipped; tests/standin-imap.py says how to run them)\n");
        return;
    }
    auto account = [&](const QString &username, const QString &email) {
        Account a = preset("microsoft", email);
        a.auth = "oauth2";
        a.username = username;
        a.imap = {at.section(':', 0, 0), at.section(':', 1).toInt(), "tls"};
        return a;
    };
    auto connect = [](const Account &a, qint64 *ms = nullptr) {
        QElapsedTimer t;
        t.start();
        try {
            net::Session s(a, nullptr);
            s.setSecret("good-token");
            const QList<net::Folder> folders = s.folders();
            if (ms) *ms = t.elapsed();
            return folders.isEmpty() ? QString("(no folders)") : QString();
        } catch (const net::Error &e) {
            if (ms) *ms = t.elapsed();
            return e.message();
        }
    };
    qint64 ms = 0;
    CHECK_EQ(connect(account("open@outlook.com", "alias@msn.com"), &ms), QString());          // the sign-in name opens it
    CHECK(ms < 1500);
    CHECK_EQ(connect(account("other@outlook.com", "open@outlook.com"), &ms), QString());      // then the address
    CHECK(ms < 1500);
    CHECK_EQ(connect(account("flaky@outlook.com", "flaky@outlook.com"), &ms), QString());     // a moment later, once more
    CHECK(ms >= 1900);
    const QString personal = connect(account("never@msn.com", "never@msn.com"));
    std::printf("  never@msn.com: %s\n", qPrintable(personal.left(90)));
    CHECK(personal.contains("Forwarding and IMAP"));
    CHECK(connect(account("never@contoso.com", "never@contoso.com")).contains("IT people"));
    CHECK(connect(account("bad@outlook.com", "bad@outlook.com")).contains("Sign in again"));   // a plain no is still a no
}

static void testOAuthRefusals()
{
    if (qEnvironmentVariable("ZIRAH_MAIL_NET_TESTS") != "1") {
        std::printf("(XOAUTH2 against Outlook and Gmail skipped; ZIRAH_MAIL_NET_TESTS=1 runs it)\n");
        return;
    }
    const QtMessageHandler previous = qInstallMessageHandler(keepLog);
    for (const auto &[provider, email] : {std::pair{"microsoft", "someone@msn.com"}, {"google", "someone@gmail.com"}}) {
        Account a = preset(provider, email);
        a.auth = "oauth2";
        g_logged.clear();
        bool refused = false;
        try {
            net::Session s(a, nullptr);
            s.setSecret("made-up-token");
            s.connect();
        } catch (const net::Error &e) {
            refused = e.needsSignIn();
            std::printf("  %s: %s\n", qPrintable(a.imap.host), qPrintable(e.message()));
        }
        CHECK(refused);
        CHECK(g_logged.join('\n').contains(a.imap.host + " refused the sign-in: NO"));
    }
    // Outlook's sending server, through vmime's own XOAUTH2
    Account a = preset("microsoft", "someone@msn.com");
    g_logged.clear();
    bool refused = false;
    try {
        net::send(a, "made-up-token", a.email, {"nobody@example.invalid"}, "Subject: never sent\r\n\r\nnever sent\r\n", nullptr);
    } catch (const net::Error &e) {
        refused = e.needsSignIn();
        std::printf("  %s: %s\n", qPrintable(a.smtp.host), qPrintable(e.message()));
    }
    CHECK(refused);
    CHECK(g_logged.join('\n').contains("smtp.office365.com refused the sign-in: 535"));
    qInstallMessageHandler(previous);
}

// Only with ZIRAH_MAIL_NET_TESTS=1: TLS handshakes with public servers (no
// sign-in, nothing sent): the name is sent (SNI) and certificates are checked.
static void testTls()
{
    if (qEnvironmentVariable("ZIRAH_MAIL_NET_TESTS") != "1") {
        std::printf("(TLS checks against public servers skipped; ZIRAH_MAIL_NET_TESTS=1 runs them)\n");
        return;
    }
    for (const auto &[host, port] : {std::pair{"imap.gmail.com", 993}, {"smtp.gmail.com", 465}, {"outlook.office365.com", 993}}) {
        try {
            const QString greeting = net::probe(host, port);
            std::printf("  %s:%d says: %s\n", host, port, qPrintable(greeting.left(60)));
            CHECK(greeting.startsWith("* OK") || greeting.startsWith("220"));
        } catch (const net::Error &e) {
            ++checks; ++failures;
            std::fprintf(stderr, "FAIL %s:%d: %s\n", host, port, qPrintable(e.message()));
        }
    }
    // A certificate for another name, from an unknown authority, self-made: refused
    for (const char *bad : {"wrong.host.badssl.com", "untrusted-root.badssl.com", "self-signed.badssl.com"}) {
        bool refused = false;
        QString why;
        try { net::probe(bad, 443); } catch (const net::Error &e) { refused = true; why = e.message(); }
        std::printf("  %s: %s\n", bad, qPrintable(why.left(110)));
        CHECK(refused);   // badssl.com sometimes drops the handshake instead; refused either way
    }
}

int main(int argc, char *argv[])
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    const QString samples = app.arguments().value(1);
    if (samples.isEmpty() || !QFileInfo(samples + "/keys/ca.pem").exists()) {
        std::fprintf(stderr, "usage: zirah-mail-tests SAMPLES (from make-samples.sh)\n");
        return 2;
    }
    net::init();
    testMime();
    testSanitizer(samples);
    testSmime(samples);
    testSecrets();
    testSharedAccounts();
    testKeyringSocket();
    testOAuth();
    testImapSignIn();
    testSignInNames();
    testStandIn();
    testTls();
    testOAuthRefusals();
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
