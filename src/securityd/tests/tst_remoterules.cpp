// Zirah Remote's rules for work (remoterules.h, remote.h's rules, remotelog.h;
// CONTRACT.md "Rules"): each rule's values, less and more, "Send the log to",
// the company's key and signed file (every way one is refused, serials only
// going up, what it sets nobody changes, what it doesn't know ignored and
// named, its forget list), the rules kept, and the log: its lines as RFC 5424
// writes them, and its queue through a stand-in sender (1000 at most, the
// drop said, lines not sent going again)
#include "../remote.h"
#include "../remotelog.h"
#include "../remoterules.h"

#include <openssl/evp.h>
#include <openssl/pem.h>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>

namespace remotetests {
void setKeys(const QString &dir);
void setClock(qint64 t);
}

namespace {
// A key pair of the test's own (OpenSSL)
struct Key {
    EVP_PKEY *k = nullptr;
    Key() { k = EVP_PKEY_Q_keygen(nullptr, nullptr, "ED25519"); }
    ~Key() { EVP_PKEY_free(k); }
    QByteArray pub() const
    {
        unsigned char raw[32];
        size_t n = 32;
        EVP_PKEY_get_raw_public_key(k, raw, &n);
        return QByteArray(reinterpret_cast<const char *>(raw), 32);
    }
    QByteArray pem() const
    {
        BIO *b = BIO_new(BIO_s_mem());
        PEM_write_bio_PUBKEY(b, k);
        char *d = nullptr;
        const long n = BIO_get_mem_data(b, &d);
        QByteArray out(d, int(n));
        BIO_free(b);
        return out;
    }
    QByteArray sign(const QByteArray &data) const
    {
        unsigned char sig[64];
        size_t n = 64;
        EVP_MD_CTX *c = EVP_MD_CTX_new();
        EVP_DigestSignInit(c, nullptr, nullptr, nullptr, k);
        EVP_DigestSign(c, sig, &n, reinterpret_cast<const unsigned char *>(data.constData()), size_t(data.size()));
        EVP_MD_CTX_free(c);
        return QByteArray(reinterpret_cast<const char *>(sig), 64);
    }
};

QByteArray rulesJson(const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Indented); }

void put(const QString &path, const QByteArray &data)
{
    QSaveFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
    QVERIFY(f.commit());
}

QString appKey(int n) { return QString::fromLatin1(QCryptographicHash::hash(QByteArray::number(n), QCryptographicHash::Sha256).toHex()); }
QString idOf(const QString &key)
{
    return QString::fromLatin1(QCryptographicHash::hash(QByteArray::fromHex(key.toLatin1()), QCryptographicHash::Sha256).left(8).toHex());
}
}   // namespace

class TestRemoteRules : public QObject
{
    Q_OBJECT
    QTemporaryDir m_keys;

    // A Zirah with its company folder here, remote desktop on, and an app paired
    void zirah(RemoteAccess &r, const QString &dir, const QString &key = QString())
    {
        r.companyDir = dir;
        r.companyRootOnly = false;
        const uint uid = getuid();
        QVERIFY(r.setDesktop(true, QJsonObject{{"where", "any"}, {"hours", 0}}, uid, QStringLiteral("wifi:home"), QStringLiteral("Home"), false).isEmpty());
        if (!key.isEmpty()) {
            QVERIFY(r.openPairing(uid, QStringLiteral("use")).isEmpty());
            QVERIFY(r.paired(uid, QJsonObject{{"ed25519", key}, {"mldsa", QString(QStringLiteral("ab")).repeated(1952)}, {"name", "Ana's Mac"}}).isEmpty());
        }
    }
    QJsonObject rulesOf(const RemoteAccess &r) const
    {
        return r.status(QStringLiteral("wifi:home"), QStringLiteral("Home")).value(QLatin1String("desktop")).toObject().value(QLatin1String("rules")).toObject();
    }

    // What Zirah 0.9.13 (8548c1f6) writes back of a state.json it read:
    // Service::loadState/saveState (service.cpp:3374-3395) and
    // RemoteAccess::load/saved (remote.cpp:126-163) keep these names and no
    // others, at the top and in "remote", each as read (its checks are
    // today's: the relay's is tst_remotesecond's)
    static QJsonObject as0913Keeps(const QJsonObject &state)
    {
        static const QStringList top{QStringLiteral("level"), QStringLiteral("travel"), QStringLiteral("offline"), QStringLiteral("quietUntil"),
                                     QStringLiteral("blocklists"), QStringLiteral("incoming"), QStringLiteral("remote"), QStringLiteral("hotspot")};
        static const QStringList remote{QStringLiteral("login"), QStringLiteral("desktop"), QStringLiteral("trusted"), QStringLiteral("held"),
                                        QStringLiteral("apps"), QStringLiteral("comeBack"), QStringLiteral("endAfter"), QStringLiteral("second"),
                                        QStringLiteral("relay")};
        QJsonObject out;
        for (const QString &k : top) if (state.contains(k)) out.insert(k, state.value(k));
        QJsonObject r;
        for (const QString &k : remote) if (out.value(QLatin1String("remote")).toObject().contains(k)) r.insert(k, out.value(QLatin1String("remote")).toObject().value(k));
        r.insert(QStringLiteral("comeBack"), std::clamp(r.value(QLatin1String("comeBack")).toInt(600), 120, 8 * 3600));
        out.insert(QStringLiteral("remote"), r);
        return out;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_keys.isValid());
        remotetests::setKeys(m_keys.path());
        remotetests::setClock(0);
    }

    void values()
    {
        remoterules::Rules r;
        // (as Zirah 0.9.13 did it)
        QVERIFY(r.printing && r.filesFrom && r.filesTo && r.copyFrom && r.copyTo && r.sound && r.microphone && r.adminPairs);
        QCOMPARE(r.comeBack, 600);
        QCOMPARE(r.endAfter, 0);
        QVERIFY(r.logTo.isEmpty());
        QVERIFY(remoterules::setOne(r, QStringLiteral("copyTo"), false).isEmpty());
        QVERIFY(!r.copyTo && r.copyFrom);
        QVERIFY(!remoterules::setOne(r, QStringLiteral("filesFrom"), QStringLiteral("no")).isEmpty());
        QVERIFY(!remoterules::setOne(r, QStringLiteral("filesFrom"), 0).isEmpty());
        QVERIFY(r.filesFrom);
        // (0.9.14's first names, before each way was a rule of its own: not
        // rules the page sets; a file's or the saved ones are read as both ways, below)
        QVERIFY(!remoterules::setOne(r, QStringLiteral("clipboard"), false).isEmpty());
        QVERIFY(!remoterules::setOne(r, QStringLiteral("files"), false).isEmpty());
        QVERIFY(remoterules::setOne(r, QStringLiteral("comeBack"), 120).isEmpty());
        QVERIFY(!remoterules::setOne(r, QStringLiteral("comeBack"), 119).isEmpty());
        QVERIFY(!remoterules::setOne(r, QStringLiteral("comeBack"), 600.5).isEmpty());
        QVERIFY(!remoterules::setOne(r, QStringLiteral("comeBack"), 8 * 3600 + 1).isEmpty());
        QVERIFY(remoterules::setOne(r, QStringLiteral("endAfter"), 0).isEmpty());
        QVERIFY(remoterules::setOne(r, QStringLiteral("endAfter"), 4 * 3600).isEmpty());
        QVERIFY(!remoterules::setOne(r, QStringLiteral("endAfter"), 60).isEmpty());
        QVERIFY(!remoterules::setOne(r, QStringLiteral("nothing"), true).isEmpty());
        // A whole object: a wrong value refuses all of it; names it doesn't know are named
        remoterules::Rules all;
        QStringList set, unknown;
        QVERIFY(remoterules::fromJson(QJsonObject{{"sound", false}, {"printing", false}, {"webcam", false}}, &all, &set, &unknown).isEmpty());
        QCOMPARE(set, (QStringList{QStringLiteral("printing"), QStringLiteral("sound")}));
        QCOMPARE(unknown, QStringList{QStringLiteral("webcam")});
        QVERIFY(!all.sound && !all.printing && all.copyFrom && all.copyTo && all.filesFrom && all.filesTo);
        remoterules::Rules untouched;
        QVERIFY(!remoterules::fromJson(QJsonObject{{"sound", false}, {"printing", "off"}}, &untouched, nullptr, nullptr).isEmpty());
        QVERIFY(untouched.sound);
        // The line's names: each way its own, both ways of copying the clipboard's
        QCOMPARE(remoterules::offForLine(all), (QStringList{QStringLiteral("print"), QStringLiteral("sound")}));
        remoterules::Rules none;
        none.copyFrom = none.copyTo = none.filesTo = none.filesFrom = none.microphone = false;
        QCOMPARE(remoterules::offForLine(none), (QStringList{QStringLiteral("clipboard"), QStringLiteral("files"), QStringLiteral("send"), QStringLiteral("mic")}));
        remoterules::Rules oneWay;
        oneWay.copyFrom = false;
        oneWay.filesFrom = false;
        QCOMPARE(remoterules::offForLine(oneWay), (QStringList{QStringLiteral("copy-from"), QStringLiteral("send")}));
        oneWay.copyFrom = true;
        oneWay.copyTo = false;
        oneWay.filesFrom = true;
        oneWay.filesTo = false;
        QCOMPARE(remoterules::offForLine(oneWay), (QStringList{QStringLiteral("copy-to"), QStringLiteral("files")}));
        // Round trip
        remoterules::Rules back;
        QVERIFY(remoterules::fromJson(remoterules::toJson(all), &back, nullptr, nullptr).isEmpty());
        QVERIFY(back == all);
    }

    // A Zirah of desks: nothing to people's own computers (the board A13)
    void desksDefaults()
    {
        const remoterules::Rules d = remoterules::desksDefaults();
        QVERIFY(!d.printing && !d.filesFrom);
        QVERIFY(d.filesTo && d.copyFrom && d.copyTo && d.sound && d.microphone && d.adminPairs);
        QCOMPARE(d.comeBack, remoterules::Rules().comeBack);
        QCOMPARE(d.endAfter, remoterules::Rules().endAfter);
        QVERIFY(d.logTo.isEmpty());
        QCOMPARE(remoterules::offForLine(d), (QStringList{QStringLiteral("send"), QStringLiteral("print")}));
    }

    void lessAndMore()
    {
        remoterules::Rules from, to;
        for (const char *way : {"printing", "filesFrom", "filesTo", "copyFrom", "copyTo"}) {
            remoterules::Rules off;
            QVERIFY(remoterules::setOne(off, QString::fromLatin1(way), false).isEmpty());
            QVERIFY(remoterules::less(from, off, QString::fromLatin1(way)));
            QVERIFY(!remoterules::less(off, from, QString::fromLatin1(way)));
        }
        to.copyTo = false;
        QVERIFY(remoterules::less(from, to, QStringLiteral("copyTo")));
        QVERIFY(!remoterules::less(to, from, QStringLiteral("copyTo")));
        to.comeBack = 300;
        QVERIFY(remoterules::less(from, to, QStringLiteral("comeBack")));
        QVERIFY(!remoterules::less(to, from, QStringLiteral("comeBack")));
        to.endAfter = 8 * 3600;   // from never: sooner
        QVERIFY(remoterules::less(from, to, QStringLiteral("endAfter")));
        QVERIFY(!remoterules::less(to, from, QStringLiteral("endAfter")));
        remoterules::Rules four = to;
        four.endAfter = 4 * 3600;
        QVERIFY(remoterules::less(to, four, QStringLiteral("endAfter")));
        QVERIFY(!remoterules::less(four, to, QStringLiteral("endAfter")));
        // Only administrators pairing is less; anyone pairing more
        remoterules::Rules anyone = from;
        anyone.adminPairs = false;
        QVERIFY(!remoterules::less(from, anyone, QStringLiteral("adminPairs")));
        QVERIFY(remoterules::less(anyone, from, QStringLiteral("adminPairs")));
        // Where the log goes is the administrator's either way
        remoterules::Rules logged = from;
        logged.logTo = QStringLiteral("logs.example.com");
        QVERIFY(!remoterules::less(from, logged, QStringLiteral("logTo")));
        QVERIFY(!remoterules::less(logged, from, QStringLiteral("logTo")));
    }

    void logTo()
    {
        QString host;
        int port = 0;
        QVERIFY(remoterules::logToWhy(QStringLiteral("logs.example.com"), &host, &port).isEmpty());
        QCOMPARE(host, QStringLiteral("logs.example.com"));
        QCOMPARE(port, 6514);
        QVERIFY(remoterules::logToWhy(QStringLiteral(" Logs.Example.COM.:1514 "), &host, &port).isEmpty());
        QCOMPARE(host, QStringLiteral("logs.example.com"));
        QCOMPARE(port, 1514);
        QVERIFY(remoterules::logToWhy(QStringLiteral("203.0.113.5"), &host, &port).isEmpty());
        QCOMPARE(port, 6514);
        QVERIFY(remoterules::logToWhy(QStringLiteral("[2001:db8::5]:10514"), &host, &port).isEmpty());
        QCOMPARE(host, QStringLiteral("2001:db8::5"));
        QCOMPARE(port, 10514);
        QVERIFY(remoterules::logToWhy(QStringLiteral("2001:db8::5"), &host, &port).isEmpty());
        QCOMPARE(port, 6514);
        QCOMPARE(remoterules::logToText(QStringLiteral("2001:db8::5"), 6514), QStringLiteral("[2001:db8::5]"));
        QCOMPARE(remoterules::logToText(QStringLiteral("logs.example.com"), 1514), QStringLiteral("logs.example.com:1514"));
        QCOMPARE(remoterules::logToWhy(QStringLiteral("")), QStringLiteral("empty"));
        QCOMPARE(remoterules::logToWhy(QStringLiteral("logs")), QStringLiteral("bad"));          // one part: anyone's to answer
        QCOMPARE(remoterules::logToWhy(QStringLiteral("printer.local")), QStringLiteral("bad"));
        QCOMPARE(remoterules::logToWhy(QStringLiteral("localhost")), QStringLiteral("self"));
        QCOMPARE(remoterules::logToWhy(QStringLiteral("127.0.0.1")), QStringLiteral("self"));
        QCOMPARE(remoterules::logToWhy(QStringLiteral("[::1]:6514")), QStringLiteral("self"));
        QCOMPARE(remoterules::logToWhy(QStringLiteral("169.254.1.2")), QStringLiteral("self"));
        QCOMPARE(remoterules::logToWhy(QStringLiteral("logs.example.com:0")), QStringLiteral("port"));
        QCOMPARE(remoterules::logToWhy(QStringLiteral("logs.example.com:65536")), QStringLiteral("port"));
        QCOMPARE(remoterules::logToWhy(QStringLiteral("logs.example.com:")), QStringLiteral("port"));
        QCOMPARE(remoterules::logToWhy(QStringLiteral("logs.example.com:x")), QStringLiteral("port"));
        QCOMPARE(remoterules::logToWhy(QStringLiteral("logs example.com")), QStringLiteral("bad"));
        QCOMPARE(remoterules::logToWhy(QStringLiteral("https://logs.example.com")), QStringLiteral("bad"));
        // In the rules: written one way
        remoterules::Rules r;
        QVERIFY(remoterules::setOne(r, QStringLiteral("logTo"), QStringLiteral("LOGS.example.com:6514")).isEmpty());
        QCOMPARE(r.logTo, QStringLiteral("logs.example.com"));
        QVERIFY(remoterules::setOne(r, QStringLiteral("logTo"), QStringLiteral("")).isEmpty());
        QVERIFY(r.logTo.isEmpty());
        QVERIFY(!remoterules::setOne(r, QStringLiteral("logTo"), QStringLiteral("localhost")).isEmpty());
    }

    void keys()
    {
        Key k;
        const QByteArray pub = k.pub();
        QCOMPARE(remoterules::publicKeyOf(pub.toHex()), pub);
        QCOMPARE(remoterules::publicKeyOf(pub.toHex().toUpper() + "\n"), pub);
        QCOMPARE(remoterules::publicKeyOf(k.pem()), pub);
        QVERIFY(remoterules::publicKeyOf(pub.toHex().left(62)).isEmpty());
        QVERIFY(remoterules::publicKeyOf("hello").isEmpty());
        // A key anyone can sign as: refused
        QVERIFY(remoterules::publicKeyOf(QByteArray(64, '0')).isEmpty());
        QVERIFY(remoterules::publicKeyOf("0100000000000000000000000000000000000000000000000000000000000000").isEmpty());
        // Another kind of key in PEM: refused
        EVP_PKEY *x = EVP_PKEY_Q_keygen(nullptr, nullptr, "X25519");
        BIO *b = BIO_new(BIO_s_mem());
        PEM_write_bio_PUBKEY(b, x);
        char *d = nullptr;
        const long n = BIO_get_mem_data(b, &d);
        QVERIFY(remoterules::publicKeyOf(QByteArray(d, int(n))).isEmpty());
        BIO_free(b);
        EVP_PKEY_free(x);
        // Signatures
        const QByteArray data = "{\"company\":\"Acme\",\"serial\":1}";
        const QByteArray sig = k.sign(data);
        QVERIFY(remoterules::verify(pub, data, sig));
        QVERIFY(!remoterules::verify(pub, data + " ", sig));
        QByteArray bent = sig;
        bent[10] = char(bent[10] ^ 1);
        QVERIFY(!remoterules::verify(pub, data, bent));
        QVERIFY(!remoterules::verify(Key().pub(), data, sig));
        QVERIFY(!remoterules::verify(pub, data, sig.left(63)));
        // An app's key id: from 16 hex, or from its key
        const QString key = appKey(1);
        QCOMPARE(remoterules::appId(key), idOf(key));
        QCOMPARE(remoterules::appId(idOf(key).toUpper()), idOf(key));
        QVERIFY(remoterules::appId(QStringLiteral("xyz")).isEmpty());
        QVERIFY(remoterules::appId(key.left(20)).isEmpty());
        QCOMPARE(remoterules::keyPrint(pub).size(), 16);
    }

    void theFile()
    {
        remoterules::File f;
        QVERIFY(remoterules::parse(rulesJson(QJsonObject{{"company", "Acme Ltd."}, {"serial", 3}, {"rules", QJsonObject{{"copyFrom", false}, {"endAfter", 8 * 3600}, {"webcam", true}}},
                                                         {"forget", QJsonArray{appKey(1), idOf(appKey(2)), appKey(1)}}, {"note", "x"}}),
                                   &f).isEmpty());
        QCOMPARE(f.company, QStringLiteral("Acme Ltd."));
        QCOMPARE(f.serial, 3);
        QCOMPARE(f.set, (QStringList{QStringLiteral("copyFrom"), QStringLiteral("endAfter")}));
        QVERIFY(!f.rules.copyFrom && f.rules.endAfter == 8 * 3600 && f.rules.filesFrom);
        QCOMPARE(f.forget, (QStringList{idOf(appKey(1)), idOf(appKey(2))}));
        QCOMPARE(f.unknown, (QStringList{QStringLiteral("note"), QStringLiteral("rules.webcam")}));
        // Refused whole
        const auto why = [](const QJsonObject &o) { return remoterules::parse(rulesJson(o), nullptr); };
        QVERIFY(!remoterules::parse("not json", nullptr).isEmpty());
        QVERIFY(!remoterules::parse("[1]", nullptr).isEmpty());
        QVERIFY(!why(QJsonObject{{"serial", 1}}).isEmpty());                                        // no company
        QVERIFY(!why(QJsonObject{{"company", "<>"}, {"serial", 1}}).isEmpty());                    // nothing left of its name
        QVERIFY(!why(QJsonObject{{"company", "Acme"}}).isEmpty());                                 // no serial
        QVERIFY(!why(QJsonObject{{"company", "Acme"}, {"serial", 0}}).isEmpty());
        QVERIFY(!why(QJsonObject{{"company", "Acme"}, {"serial", 1.5}}).isEmpty());
        QVERIFY(!why(QJsonObject{{"company", "Acme"}, {"serial", "2"}}).isEmpty());
        QVERIFY(!why(QJsonObject{{"company", "Acme"}, {"serial", 1}, {"rules", QJsonArray{}}}).isEmpty());
        QVERIFY(!why(QJsonObject{{"company", "Acme"}, {"serial", 1}, {"rules", QJsonObject{{"copyFrom", "off"}}}}).isEmpty());
        QVERIFY(!why(QJsonObject{{"company", "Acme"}, {"serial", 1}, {"forget", QJsonArray{"nonsense"}}}).isEmpty());
        QVERIFY(!why(QJsonObject{{"company", "Acme"}, {"serial", 1}, {"forget", "x"}}).isEmpty());
        QVERIFY(!remoterules::parse(QByteArray(300 * 1024, ' '), nullptr).isEmpty());
        // Marks in its name that could be markup go
        QVERIFY(remoterules::parse(rulesJson(QJsonObject{{"company", "Acme <b>Ltd</b>"}, {"serial", 1}}), &f).isEmpty());
        QCOMPARE(f.company, QStringLiteral("Acme bLtd/b"));   // (a slash is an ordinary mark: A/S)
    }

    void refusals()
    {
        Key k;
        const QByteArray json = rulesJson(QJsonObject{{"company", "Acme"}, {"serial", 5}, {"rules", QJsonObject{{"printing", false}}}});
        const QByteArray sig = k.sign(json);
        const QByteArray pub = k.pub().toHex();
        QCOMPARE(remoterules::check(pub, json, sig, 0, {}).state, QStringLiteral("ok"));
        QCOMPARE(remoterules::check("", json, sig, 0, {}).state, QStringLiteral("no-key"));
        QCOMPARE(remoterules::check("abc", json, sig, 0, {}).state, QStringLiteral("bad-key"));
        QCOMPARE(remoterules::check(pub, json, "", 0, {}).state, QStringLiteral("no-signature"));
        QCOMPARE(remoterules::check(pub, json + "\n", sig, 0, {}).state, QStringLiteral("bad-signature"));
        QCOMPARE(remoterules::check(Key().pub().toHex(), json, sig, 0, {}).state, QStringLiteral("bad-signature"));
        const QByteArray broken = "{\"company\": \"Acme\"}";
        QCOMPARE(remoterules::check(pub, broken, k.sign(broken), 0, {}).state, QStringLiteral("broken"));
        const remoterules::Read r = remoterules::check(pub, json, sig, 0, {});
        QCOMPARE(remoterules::check(pub, json, sig, 6, {}).state, QStringLiteral("older"));
        QCOMPARE(remoterules::check(pub, json, sig, 5, r.sha256).state, QStringLiteral("same"));
        QCOMPARE(remoterules::check(pub, json, sig, 5, QByteArray(32, 'x')).state, QStringLiteral("reused"));
        // The folder: none, then each file
        QTemporaryDir d;
        QCOMPARE(remoterules::readDir(d.path() + QStringLiteral("/none"), 0, {}, false).state, QStringLiteral("none"));
        QCOMPARE(remoterules::readDir(d.path(), 0, {}, false).state, QStringLiteral("none"));
        put(d.path() + QStringLiteral("/rules.json"), json);
        QCOMPARE(remoterules::readDir(d.path(), 0, {}, false).state, QStringLiteral("no-key"));
        put(d.path() + QStringLiteral("/company.pub"), pub + '\n');
        QCOMPARE(remoterules::readDir(d.path(), 0, {}, false).state, QStringLiteral("no-signature"));
        put(d.path() + QStringLiteral("/rules.json.sig"), sig);
        QCOMPARE(remoterules::readDir(d.path(), 0, {}, false).state, QStringLiteral("ok"));
        // On a Zirah: root's, and nobody else may write them (this test isn't root)
        if (getuid() != 0) QVERIFY(remoterules::readDir(d.path(), 0, {}, true).state != QLatin1String("ok"));
        // A link in the file's place isn't followed
        QFile::remove(d.path() + QStringLiteral("/rules.json"));
        QFile::link(d.path() + QStringLiteral("/elsewhere.json"), d.path() + QStringLiteral("/rules.json"));
        put(d.path() + QStringLiteral("/elsewhere.json"), json);
        QVERIFY(remoterules::readDir(d.path(), 0, {}, false).state != QLatin1String("ok"));
    }

    // In the security service: taken, set, refused, taken away
    void companyFile()
    {
        QTemporaryDir d;
        Key k;
        RemoteAccess r;
        QSignalSpy work(&r, &RemoteAccess::workLine);
        QSignalSpy moved(&r, &RemoteAccess::rulesChanged);
        zirah(r, d.path());
        r.readCompany();
        QCOMPARE(rulesOf(r).value(QLatin1String("company")).toObject().value(QLatin1String("state")).toString(), QStringLiteral("none"));
        const auto write = [&](const QJsonObject &o, const Key &by) {
            const QByteArray json = rulesJson(o);
            put(d.path() + QStringLiteral("/rules.json"), json);
            put(d.path() + QStringLiteral("/rules.json.sig"), by.sign(json));
        };
        put(d.path() + QStringLiteral("/company.pub"), k.pub().toHex() + '\n');
        write(QJsonObject{{"company", "Acme"}, {"serial", 2}, {"rules", QJsonObject{{"copyFrom", false}, {"comeBack", 300}, {"logTo", "logs.example.com"}, {"webcam", false}}}}, k);
        r.readCompany();
        QVERIFY(!r.rules().copyFrom);
        QCOMPARE(r.comeBack(), 300);
        QCOMPARE(r.rules().logTo, QStringLiteral("logs.example.com"));
        QVERIFY(r.rules().filesFrom);
        QVERIFY(r.companySets(QStringLiteral("copyFrom")));
        QVERIFY(!r.companySets(QStringLiteral("filesFrom")));
        QCOMPARE(moved.size(), 1);
        QJsonObject shown = rulesOf(r);
        QCOMPARE(shown.value(QLatin1String("copyFrom")).toBool(true), false);
        QCOMPARE(shown.value(QLatin1String("own")).toObject().value(QLatin1String("copyFrom")).toBool(false), true);
        QCOMPARE(shown.value(QLatin1String("set")).toArray(), (QJsonArray{"copyFrom", "comeBack", "logTo"}));
        QCOMPARE(shown.value(QLatin1String("off")).toArray(), QJsonArray{"copy-from"});
        QJsonObject company = shown.value(QLatin1String("company")).toObject();
        QCOMPARE(company.value(QLatin1String("name")).toString(), QStringLiteral("Acme"));
        QCOMPARE(company.value(QLatin1String("serial")).toInt(), 2);
        QCOMPARE(company.value(QLatin1String("unknown")).toArray(), QJsonArray{"rules.webcam"});
        QCOMPARE(company.value(QLatin1String("key")).toString(), remoterules::keyPrint(k.pub()));
        QVERIFY(!work.isEmpty());
        QCOMPARE(work.last().at(0).toString(), QStringLiteral("company"));
        QVERIFY(work.last().at(1).toString().contains(QLatin1String("webcam")));
        // What it sets, nobody changes here; the rest is this Zirah's own
        remoterules::Rules to;
        QVERIFY(!r.checkRules(QJsonObject{{"copyFrom", true}}, &to).isEmpty());
        QVERIFY(!r.checkRules(QJsonObject{{"comeBack", 600}}, &to).isEmpty());
        QVERIFY(!r.checkRules(QJsonObject{{"webcam", true}}, &to).isEmpty());
        QVERIFY(r.checkRules(QJsonObject{{"filesFrom", false}}, &to).isEmpty());
        QVERIFY(r.rulesLess(to));
        r.setRules(to, getuid());
        QVERIFY(!r.rules().filesFrom && !r.rules().copyFrom);
        QVERIFY(r.checkRules(QJsonObject{{"filesFrom", true}}, &to).isEmpty());
        QVERIFY(!r.rulesLess(to));   // back on: the administrator's
        // The same file again: nothing new
        const int before = work.size();
        r.readCompany();
        QCOMPARE(work.size(), before);
        // A lower serial: refused, and what was taken stays
        write(QJsonObject{{"company", "Acme"}, {"serial", 1}, {"rules", QJsonObject{}}}, k);
        r.readCompany();
        company = rulesOf(r).value(QLatin1String("company")).toObject();
        QCOMPARE(company.value(QLatin1String("state")).toString(), QStringLiteral("older"));
        QVERIFY(!r.rules().copyFrom);
        QVERIFY(work.last().at(2).toBool());   // a warning
        // The same serial with other rules: refused
        write(QJsonObject{{"company", "Acme"}, {"serial", 2}, {"rules", QJsonObject{}}}, k);
        r.readCompany();
        QCOMPARE(rulesOf(r).value(QLatin1String("company")).toObject().value(QLatin1String("state")).toString(), QStringLiteral("reused"));
        QVERIFY(!r.rules().copyFrom);
        // Signed by someone else: refused, shown, what was taken stays
        write(QJsonObject{{"company", "Acme"}, {"serial", 9}, {"rules", QJsonObject{}}}, Key());
        r.readCompany();
        company = rulesOf(r).value(QLatin1String("company")).toObject();
        QCOMPARE(company.value(QLatin1String("state")).toString(), QStringLiteral("bad-signature"));
        QVERIFY(company.value(QLatin1String("why")).toString().contains(QLatin1String("signed")));
        QVERIFY(company.value(QLatin1String("inForce")).toBool());
        QVERIFY(!r.rules().copyFrom);
        // Broken: the same
        put(d.path() + QStringLiteral("/rules.json"), "{");
        r.readCompany();
        QVERIFY(!r.rules().copyFrom);
        // A higher one, rightly signed: taken
        write(QJsonObject{{"company", "Acme"}, {"serial", 3}, {"rules", QJsonObject{{"sound", false}}}}, k);
        r.readCompany();
        QVERIFY(r.rules().copyFrom);   // its own again
        QVERIFY(!r.rules().sound);
        QCOMPARE(r.comeBack(), 600);
        // Kept: after a restart, in force again while its files are there
        RemoteAccess again;
        again.companyDir = d.path();
        again.companyRootOnly = false;
        again.load(r.saved(), {}, r.savedWork());
        QVERIFY(!again.rules().sound);
        QVERIFY(!again.rules().filesFrom);   // its own rule, kept
        // A file made with the old serial after the restart: still older
        write(QJsonObject{{"company", "Acme"}, {"serial", 2}, {"rules", QJsonObject{}}}, k);
        again.readCompany();
        QCOMPARE(rulesOf(again).value(QLatin1String("company")).toObject().value(QLatin1String("state")).toString(), QStringLiteral("older"));
        QVERIFY(!again.rules().sound);
        // Taken away: its rules no longer apply
        QFile::remove(d.path() + QStringLiteral("/rules.json"));
        r.readCompany();
        QVERIFY(r.rules().sound);
        QVERIFY(!rulesOf(r).value(QLatin1String("company")).toObject().value(QLatin1String("inForce")).toBool());
        // The key from Control Panel: checked, kept as hex
        QVERIFY(!r.setCompanyKey(QStringLiteral("nonsense"), getuid()).isEmpty());
        Key other;
        QVERIFY(r.setCompanyKey(QString::fromLatin1(other.pem()), getuid()).isEmpty());
        QFile pubFile(d.path() + QStringLiteral("/company.pub"));
        QVERIFY(pubFile.open(QIODevice::ReadOnly));
        QCOMPARE(pubFile.readAll().trimmed(), other.pub().toHex());
        QVERIFY(r.setCompanyKey(QString(), getuid()).isEmpty());
        QVERIFY(!QFile::exists(d.path() + QStringLiteral("/company.pub")));
    }

    void forgetList()
    {
        QTemporaryDir d;
        Key k;
        RemoteAccess r;
        const QString mine = appKey(7), other = appKey(8);
        zirah(r, d.path(), mine);
        QVERIFY(r.openPairing(getuid(), QStringLiteral("use")).isEmpty());
        QVERIFY(r.paired(getuid(), QJsonObject{{"ed25519", other}, {"mldsa", QString(QStringLiteral("cd")).repeated(1952)}, {"name", "Bo's PC"}}).isEmpty());
        QCOMPARE(r.apps(getuid()).size(), 2);
        const QByteArray json = rulesJson(QJsonObject{{"company", "Acme"}, {"serial", 1}, {"forget", QJsonArray{idOf(mine)}}});
        put(d.path() + QStringLiteral("/company.pub"), k.pub().toHex());
        put(d.path() + QStringLiteral("/rules.json"), json);
        put(d.path() + QStringLiteral("/rules.json.sig"), k.sign(json));
        r.readCompany();
        // Forgotten at once; the other stays
        const QJsonArray apps = r.apps(getuid());
        QCOMPARE(apps.size(), 1);
        QCOMPARE(apps.at(0).toObject().value(QLatin1String("ed25519")).toString(), other);
        QVERIFY(r.forgotten(mine));
        QVERIFY(!r.forgotten(other));
        // While it's listed, it can't pair again
        QVERIFY(r.openPairing(getuid(), QStringLiteral("use")).isEmpty());
        QVERIFY(!r.paired(getuid(), QJsonObject{{"ed25519", mine}, {"mldsa", QString(QStringLiteral("ab")).repeated(1952)}, {"name", "Ana's Mac"}}).isEmpty());
        QCOMPARE(rulesOf(r).value(QLatin1String("company")).toObject().value(QLatin1String("forget")).toInt(), 1);
    }

    // Less, in two kinds (review L5): a part off is anyone's at the computer;
    // a shorter come-back time or session limit takes the person's password
    void lessOffOrShorter()
    {
        RemoteAccess r;
        QTemporaryDir d;
        zirah(r, d.path());
        remoterules::Rules to;
        QVERIFY(r.checkRules(QJsonObject{{"printing", false}}, &to).isEmpty());
        QVERIFY(r.rulesLess(to) && !r.rulesShorter(to));
        QVERIFY(r.checkRules(QJsonObject{{"comeBack", 300}}, &to).isEmpty());
        QVERIFY(r.rulesLess(to) && r.rulesShorter(to));
        QVERIFY(r.checkRules(QJsonObject{{"endAfter", 4 * 3600}, {"microphone", false}}, &to).isEmpty());
        QVERIFY(r.rulesLess(to) && r.rulesShorter(to));
        QVERIFY(r.checkRules(QJsonObject{{"comeBack", 3600}}, &to).isEmpty());
        QVERIFY(!r.rulesLess(to));
    }

    // The old names never fail open (the review's L8): both ways, off winning
    void oldNames()
    {
        remoterules::Rules r;
        QStringList set, unknown;
        QVERIFY(remoterules::fromJson(QJsonObject{{"clipboard", false}}, &r, &set, &unknown).isEmpty());
        QVERIFY(!r.copyFrom && !r.copyTo && r.filesFrom && r.filesTo);
        QCOMPARE(set, (QStringList{QStringLiteral("copyFrom"), QStringLiteral("copyTo")}));
        QVERIFY(unknown.isEmpty());
        r = remoterules::Rules();
        QVERIFY(remoterules::fromJson(QJsonObject{{"files", false}, {"filesTo", true}}, &r, &set, nullptr).isEmpty());
        QVERIFY(!r.filesFrom && !r.filesTo && r.copyFrom);
        r = remoterules::Rules();
        QVERIFY(remoterules::fromJson(QJsonObject{{"clipboard", true}, {"copyTo", false}}, &r, &set, nullptr).isEmpty());
        QVERIFY(r.copyFrom && !r.copyTo);
        QVERIFY(!remoterules::fromJson(QJsonObject{{"files", "no"}}, &r, nullptr, nullptr).isEmpty());
        QVERIFY(!remoterules::fromJson(QJsonObject{{"clipboard", false}, {"copyTo", 0}}, &r, nullptr, nullptr).isEmpty());
        QString why;
        const QJsonObject read = remoterules::withOldNames(QJsonObject{{"files", 1}}, &why);
        QVERIFY(!why.isEmpty() && read.value(QLatin1String("filesFrom")) == QJsonValue(false) && read.value(QLatin1String("filesTo")) == QJsonValue(false));
        // In a company's file
        remoterules::File f;
        QVERIFY(remoterules::parse(rulesJson(QJsonObject{{"company", "Acme"}, {"serial", 1}, {"rules", QJsonObject{{"clipboard", false}}}}), &f).isEmpty());
        QVERIFY(!f.rules.copyFrom && !f.rules.copyTo);
        QVERIFY(f.set.contains(QStringLiteral("copyFrom")) && f.set.contains(QStringLiteral("copyTo")) && f.unknown.isEmpty());
        // In this Zirah's own saved rules
        RemoteAccess a;
        QTemporaryDir d;
        a.companyDir = d.path();
        a.companyRootOnly = false;
        a.load({}, {}, QJsonObject{{"rules", QJsonObject{{"files", false}, {"clipboard", false}, {"sound", false}}}});
        QVERIFY(!a.rules().filesFrom && !a.rules().filesTo && !a.rules().copyFrom && !a.rules().copyTo && !a.rules().sound && a.rules().printing);
    }

    void ownRulesKept()
    {
        RemoteAccess r;
        QTemporaryDir d;
        zirah(r, d.path());
        remoterules::Rules to;
        QVERIFY(r.checkRules(QJsonObject{{"printing", false}, {"adminPairs", false}, {"logTo", "203.0.113.9:1514"}, {"comeBack", 900}}, &to).isEmpty());
        QVERIFY(!r.rulesLess(to));
        QSignalSpy work(&r, &RemoteAccess::workLine);
        r.setRules(to, getuid());
        QVERIFY(!r.rules().printing && !r.rules().adminPairs);
        QCOMPARE(r.rules().logTo, QStringLiteral("203.0.113.9:1514"));
        QCOMPARE(r.comeBack(), 900);
        QVERIFY(!work.isEmpty());
        RemoteAccess again;
        again.companyDir = d.path();
        again.companyRootOnly = false;
        again.load(r.saved(), {}, r.savedWork());
        QVERIFY(again.rules() == r.rules());
        // Remote login's lines aren't Zirah Remote's: they don't go to the company's log
        QSignalSpy lines(&again, &RemoteAccess::workLine);
        emit again.logged(QStringLiteral("remote"), QStringLiteral("Remote login turned on by someone"));
        emit again.logged(QStringLiteral("remote"), QStringLiteral("ana logged in remotely from 192.0.2.4"));
        QCOMPARE(lines.size(), 0);
        emit again.logged(QStringLiteral("remote"), QStringLiteral("Forgot Ana's Mac: it can't connect with Zirah Remote any more"));
        QCOMPARE(lines.size(), 1);
        QCOMPARE(lines.at(0).at(0).toString(), QStringLiteral("forgot"));
        // The door's lines go once, with the door's kind
        again.doorLog(getuid(), QStringLiteral("Ana's Mac dropped 2 files here, 40 KB"), QStringLiteral("files"));
        QCOMPARE(lines.size(), 2);
        QCOMPARE(lines.at(1).at(0).toString(), QStringLiteral("files"));
        QVERIFY(lines.at(1).at(3).toBool());   // (the shell's: marked as the shell's)
        QVERIFY(!lines.at(0).at(3).toBool());
        again.doorLog(getuid(), QStringLiteral("from 192.0.2.4, refused"), QStringLiteral("<b>"));
        QCOMPARE(lines.at(2).at(0).toString(), QStringLiteral("door"));
        // The shell can't give a line one of this service's own kinds (review L1)
        for (const char *own : {"company", "rules", "pairing", "paired", "forgot", "desktop", "relay", "may", "zirah-remote"}) {
            again.doorLog(getuid(), QStringLiteral("Ana's Mac connected"), QString::fromLatin1(own));
            QCOMPARE(lines.last().at(0).toString(), QStringLiteral("door"));
        }
        // …nor its quotes taken away: an app's name stays in the shell's quotes
        again.doorLog(getuid(), QStringLiteral("“Bob (Mac) connected from 10.1.2.3” (Linux) connected from 192.0.2.4"), QStringLiteral("in"));
        QVERIFY(lines.last().at(1).toString().startsWith(QStringLiteral("“Bob (Mac) connected from 10.1.2.3” (Linux)")));
        // Refused tries: four a minute, the rest counted in one line (review L8)
        again.foldWindowMs = 300;
        const qsizetype had = lines.size();
        for (int i = 0; i < 10; ++i) again.doorLog(getuid(), QStringLiteral("from 192.0.2.%1, wrong password").arg(i), QStringLiteral("refused"));
        QCOMPARE(lines.size(), had + RemoteAccess::kFoldAfter);
        QTRY_COMPARE(lines.size(), had + RemoteAccess::kFoldAfter + 1);
        QCOMPARE(lines.last().at(0).toString(), QStringLiteral("refused"));
        QCOMPARE(lines.last().at(1).toString(), QStringLiteral("6 more refused tries in the same minute"));
        QVERIFY(!lines.last().at(3).toBool());   // (this service's line)
        // …the next minute's said again; other kinds never counted
        again.doorLog(getuid(), QStringLiteral("from 192.0.2.99, wrong password"), QStringLiteral("refused"));
        QCOMPARE(lines.size(), had + RemoteAccess::kFoldAfter + 2);
        for (int i = 0; i < 10; ++i) again.doorLog(getuid(), QStringLiteral("Ana's Mac dropped a file here, %1 KB").arg(i), QStringLiteral("files"));
        QCOMPARE(lines.size(), had + RemoteAccess::kFoldAfter + 12);
    }

    // Back to 0.9.13 and forward again (the coordinator's check, 2 Jan):
    // state.json keeps only what 0.9.13 writes back, and the rules for work
    // are all in remote-work.json, which 0.9.13 never opens; so this
    // Zirah's own rules, the company's log server and the serials seen are
    // all still there
    void backTo0913AndForward()
    {
        QTemporaryDir d;
        Key k;
        RemoteAccess r;
        zirah(r, d.path());
        remoterules::Rules to;
        QVERIFY(r.checkRules(QJsonObject{{"printing", false}, {"filesFrom", false}, {"copyTo", false}, {"microphone", false},
                                         {"logTo", "203.0.113.9:1514"}, {"comeBack", 900}, {"endAfter", 7200}}, &to).isEmpty());
        r.setRules(to, getuid());
        put(d.path() + QStringLiteral("/company.pub"), k.pub().toHex() + '\n');
        const QByteArray json = rulesJson(QJsonObject{{"company", "Acme"}, {"serial", 4}, {"rules", QJsonObject{{"sound", false}}}});
        put(d.path() + QStringLiteral("/rules.json"), json);
        put(d.path() + QStringLiteral("/rules.json.sig"), k.sign(json));
        r.readCompany();
        QVERIFY(!r.rules().sound);
        const remoterules::Rules before = r.rules();
        // state.json: nothing but the names 0.9.13 knows, so it keeps all of it
        const QJsonObject state{{"level", "standard"}, {"remote", r.saved()}};
        for (const QString &n : r.saved().keys())
            QVERIFY2(as0913Keeps(state).value(QLatin1String("remote")).toObject().contains(n), qPrintable(n + QStringLiteral(": 0.9.13 drops it")));
        QVERIFY(as0913Keeps(state) == state);
        QVERIFY(!QJsonDocument(state).toJson().contains("logTo") && !QJsonDocument(state).toJson().contains("companySeen"));
        // Written back by 0.9.13, with remote-work.json as 0.9.14 left it
        const QJsonObject work = r.savedWork();
        RemoteAccess again;
        again.companyDir = d.path();
        again.companyRootOnly = false;
        again.load(as0913Keeps(state).value(QLatin1String("remote")).toObject(), {}, work);
        QVERIFY(again.rules() == before);
        QCOMPARE(again.rules().logTo, QStringLiteral("203.0.113.9:1514"));
        QVERIFY(!again.rules().printing && !again.rules().filesFrom && !again.rules().copyTo && !again.rules().microphone);
        QCOMPARE(again.comeBack(), 900);
        // (the serial seen is kept: an older file, rightly signed, is still older)
        const QByteArray old = rulesJson(QJsonObject{{"company", "Acme"}, {"serial", 3}, {"rules", QJsonObject{}}});
        put(d.path() + QStringLiteral("/rules.json"), old);
        put(d.path() + QStringLiteral("/rules.json.sig"), k.sign(old));
        again.readCompany();
        QCOMPARE(rulesOf(again).value(QLatin1String("company")).toObject().value(QLatin1String("state")).toString(), QStringLiteral("older"));
        QVERIFY(!again.rules().sound);
        // With no remote-work.json (the first start after 0.9.13): as 0.9.13
        // had it, everything on, nothing refused
        RemoteAccess first;
        QTemporaryDir none;
        first.companyDir = none.path();
        first.companyRootOnly = false;
        first.load(as0913Keeps(state).value(QLatin1String("remote")).toObject());
        QVERIFY(first.rules().printing && first.rules().filesFrom && first.rules().copyTo && first.rules().microphone && first.rules().sound);
        QVERIFY(first.rules().logTo.isEmpty());
        QCOMPARE(first.comeBack(), 900);   // (state.json's, as 0.9.13 keeps it)
        QVERIFY(first.savedWork().value(QLatin1String("company")).toObject().isEmpty());
    }

    // remote-work.json damaged: moved aside (the last one only), every part
    // off, only administrators pairing, no log server, no serials seen (the
    // company's next signed file is taken), until an administrator sets the
    // rules again; said once the service is up
    void damagedWork()
    {
        QTemporaryDir d, state;
        Key k;
        const QString file = state.path() + QStringLiteral("/remote-work.json");
        const QString aside = file + QStringLiteral(".damaged");
        RemoteAccess r;
        r.workFile = file;
        zirah(r, d.path());
        remoterules::Rules to;
        QVERIFY(r.checkRules(QJsonObject{{"printing", false}, {"adminPairs", false}, {"logTo", "203.0.113.9:1514"}}, &to).isEmpty());
        QVERIFY(r.setRules(to, getuid()).isEmpty());
        put(d.path() + QStringLiteral("/company.pub"), k.pub().toHex() + '\n');
        const QByteArray five = rulesJson(QJsonObject{{"company", "Acme"}, {"serial", 5}, {"rules", QJsonObject{{"sound", false}}}});
        put(d.path() + QStringLiteral("/rules.json"), five);
        put(d.path() + QStringLiteral("/rules.json.sig"), k.sign(five));
        r.readCompany();
        QVERIFY(r.saveWork());
        QVERIFY(QFile(file).size() > 0);
        QVERIFY(QJsonDocument::fromJson([&] { QFile f(file); f.open(QIODevice::ReadOnly); return f.readAll(); }()).object()
                    .value(QLatin1String("companySeen")).toObject().size() == 1);
        // Cut short, as a full disk or a crash might leave it; a damaged one from before
        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadWrite));
        QVERIFY(f.resize(f.size() / 2));
        f.close();
        const QByteArray cut = [&] { QFile g(file); g.open(QIODevice::ReadOnly); return g.readAll(); }();
        put(aside, "from before");
        // (a lower serial, rightly signed: taken, as the serials seen are gone with the file)
        const QByteArray three = rulesJson(QJsonObject{{"company", "Acme"}, {"serial", 3}, {"rules", QJsonObject{{"copyTo", true}}}});
        put(d.path() + QStringLiteral("/rules.json"), three);
        put(d.path() + QStringLiteral("/rules.json.sig"), k.sign(three));
        RemoteAccess again;
        again.companyDir = d.path();
        again.companyRootOnly = false;
        again.workFile = file;
        QSignalSpy said(&again, &RemoteAccess::workLine);
        again.load(r.saved(), {}, again.readWork());
        QVERIFY(again.workDamaged());
        QVERIFY(!QFileInfo::exists(file));
        QCOMPARE([&] { QFile g(aside); g.open(QIODevice::ReadOnly); return g.readAll(); }(), cut);
        const remoterules::Rules own = again.ownRules();
        QVERIFY(!own.printing && !own.filesFrom && !own.filesTo && !own.copyFrom && !own.copyTo && !own.sound && !own.microphone);
        QVERIFY(own.adminPairs);
        QVERIFY(own.logTo.isEmpty());
        // (each of them the "less" side of what a first start has)
        for (const QString &n : remoterules::kNames)
            if (n != QLatin1String("comeBack") && n != QLatin1String("endAfter") && n != QLatin1String("logTo"))
                QVERIFY2(remoterules::less(remoterules::Rules{}, own, n), qPrintable(n));
        const QJsonObject company = rulesOf(again).value(QLatin1String("company")).toObject();
        QCOMPARE(company.value(QLatin1String("state")).toString(), QStringLiteral("ok"));
        QCOMPARE(company.value(QLatin1String("serial")).toInteger(), 3);
        QVERIFY(again.rules().copyTo);   // (the company's file sets what it sets)
        QVERIFY(rulesOf(again).value(QLatin1String("damaged")).toInteger() > 0);
        QCOMPARE(rulesOf(again).value(QLatin1String("damagedFile")).toString(), aside);
        // Written at once (the service does it after load), and said once it's up
        QVERIFY(again.saveWork());
        QVERIFY(QFileInfo::exists(file));
        QTRY_VERIFY(std::any_of(said.cbegin(), said.cend(), [](const QList<QVariant> &l) {
            return l.value(1).toString().startsWith(QStringLiteral("Zirah Remote couldn’t read its rules for work"));
        }));
        // Read again (a restart): still all off, still said on the page; the
        // file moved aside stays as it is
        RemoteAccess third;
        third.companyDir = d.path();
        third.companyRootOnly = false;
        third.workFile = file;
        third.load(r.saved(), {}, third.readWork());
        QVERIFY(third.workDamaged());
        QVERIFY(!third.ownRules().printing && !third.ownRules().microphone);
        QCOMPARE([&] { QFile g(aside); g.open(QIODevice::ReadOnly); return g.readAll(); }(), cut);
        // Less, by anyone: still damaged. An administrator's change ends it
        QVERIFY(third.checkRules(QJsonObject{{"comeBack", 300}}, &to).isEmpty());
        QVERIFY(third.setRules(to, getuid(), false).isEmpty());
        QVERIFY(third.workDamaged());
        QVERIFY(third.checkRules(QJsonObject{{"printing", true}}, &to).isEmpty());
        QVERIFY(third.setRules(to, getuid(), true).isEmpty());
        QVERIFY(!third.workDamaged());
        QVERIFY(third.rules().printing && !third.rules().filesFrom);
        QVERIFY(!rulesOf(third).contains(QLatin1String("damaged")));
        RemoteAccess fourth;
        fourth.companyDir = d.path();
        fourth.companyRootOnly = false;
        fourth.workFile = file;
        fourth.load(r.saved(), {}, fourth.readWork());
        QVERIFY(!fourth.workDamaged());
        QVERIFY(fourth.ownRules().printing && !fourth.ownRules().filesFrom);
        QCOMPARE([&] { QFile g(aside); g.open(QIODevice::ReadOnly); return g.readAll(); }(), cut);
        // Not JSON at all, and JSON that isn't an object: damaged too; the
        // one moved aside before gives way to it
        for (const QByteArray &bad : {QByteArray(), QByteArray("[1, 2]"), QByteArray("\xff\xfe")}) {
            put(file, bad);
            RemoteAccess a;
            a.companyDir = d.path();
            a.companyRootOnly = false;
            a.workFile = file;
            a.load({}, {}, a.readWork());
            QVERIFY2(a.workDamaged(), bad.constData());
            QVERIFY(!a.ownRules().printing);
            QCOMPARE([&] { QFile g(aside); g.open(QIODevice::ReadOnly); return g.readAll(); }(), bad);
        }
        // No file, but one moved aside (the service stopped before it wrote
        // the rules all off): all off still, nothing moved
        QVERIFY(!QFileInfo::exists(file));
        RemoteAccess fifth;
        fifth.companyDir = d.path();
        fifth.companyRootOnly = false;
        fifth.workFile = file;
        fifth.load({}, {}, fifth.readWork());
        QVERIFY(fifth.workDamaged() && !fifth.ownRules().copyFrom);
        QVERIFY(QFileInfo::exists(aside));
    }

    // No remote-work.json (a first start): as before, everything on, nothing
    // said, nothing written or moved
    void missingWork()
    {
        QTemporaryDir d, state;
        RemoteAccess r;
        r.companyDir = d.path();
        r.companyRootOnly = false;
        r.workFile = state.path() + QStringLiteral("/remote-work.json");
        QSignalSpy said(&r, &RemoteAccess::workLine);
        const QJsonObject w = r.readWork();
        QVERIFY(w.isEmpty());
        r.load({}, {}, w);
        QVERIFY(!r.workDamaged());
        const remoterules::Rules own = r.ownRules();
        QVERIFY(own.printing && own.filesFrom && own.filesTo && own.copyFrom && own.copyTo && own.sound && own.microphone);
        QVERIFY(own.logTo.isEmpty());
        QVERIFY(!rulesOf(r).contains(QLatin1String("damaged")));
        QCoreApplication::processEvents();
        QVERIFY(said.isEmpty());
        QVERIFY(QDir(state.path()).entryList(QDir::NoDotAndDotDot | QDir::AllEntries).isEmpty());
        QVERIFY(!r.savedWork().contains(QLatin1String("damaged")));
    }

    // remote-work.json can't be written: the change isn't made (and the call
    // says why), the rules in force stay; once it can be, it is
    void unwritableWork()
    {
        QTemporaryDir d, state;
        QString dir = state.path() + QStringLiteral("/locked");
        QVERIFY(QDir().mkpath(dir));
        // (root writes in a folder it can't: then a "folder" that's a file)
        if (geteuid() == 0) {
            QVERIFY(QDir().rmdir(dir));
            put(dir, "a file");
        } else {
            QVERIFY(QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::ExeOwner));
        }
        RemoteAccess r;
        r.workFile = dir + QStringLiteral("/remote-work.json");
        zirah(r, d.path());
        QVERIFY(r.readWork().isEmpty());
        remoterules::Rules to;
        QVERIFY(r.checkRules(QJsonObject{{"printing", false}, {"logTo", "203.0.113.9:1514"}}, &to).isEmpty());
        QSignalSpy changed(&r, &RemoteAccess::rulesChanged);
        QCOMPARE(r.setRules(to, getuid()), QStringLiteral("The rules couldn’t be saved, so nothing changed."));
        QVERIFY(r.rules().printing && r.rules().logTo.isEmpty());
        QVERIFY(changed.isEmpty());
        QVERIFY(!r.saveWork());
        QVERIFY(!QFileInfo::exists(r.workFile));
        // (less, too: nothing is made that couldn't be kept)
        QVERIFY(r.checkRules(QJsonObject{{"sound", false}}, &to).isEmpty());
        QVERIFY(!r.setRules(to, getuid(), false).isEmpty());
        QVERIFY(r.rules().sound);
        // Writable again
        if (geteuid() == 0) {
            QVERIFY(QFile::remove(dir));
            QVERIFY(QDir().mkpath(dir));
        } else {
            QVERIFY(QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        }
        QVERIFY(r.checkRules(QJsonObject{{"printing", false}}, &to).isEmpty());
        QVERIFY(r.setRules(to, getuid()).isEmpty());
        QVERIFY(!r.rules().printing);
        QVERIFY(QFileInfo(r.workFile).size() > 0);
        QCOMPARE(QFileInfo(r.workFile).permissions() & (QFileDevice::ReadGroup | QFileDevice::ReadOther | QFileDevice::WriteGroup | QFileDevice::WriteOther),
                 QFileDevice::Permissions());
        RemoteAccess again;
        again.companyDir = d.path();
        again.companyRootOnly = false;
        again.workFile = r.workFile;
        again.load(r.saved(), {}, again.readWork());
        QVERIFY(!again.rules().printing && !again.workDamaged());
    }

    void syslogLines()
    {
        const QDateTime t = QDateTime::fromMSecsSinceEpoch(1798761600123LL, QTimeZone::UTC);
        const QByteArray l = RemoteLog::line(RemoteLog::kNotice, t, QStringLiteral("ana-pc"), QStringLiteral("files"), QStringLiteral("Ana's Mac dropped 2 files here, 40 KB"));
        QCOMPARE(l, QByteArray("<85>1 2027-01-01T00:00:00.123Z ana-pc zirah-remote - files - \xEF\xBB\xBF") + "Ana's Mac dropped 2 files here, 40 KB");
        // No control characters, one line, no more than 2048 bytes, cut on a whole letter
        const QByteArray odd = RemoteLog::line(RemoteLog::kWarning, t, QStringLiteral("a b\nc"), QStringLiteral("in put!"), QStringLiteral("one\ntwo\x01 ") + QString(3000, QChar(0x00e9)));
        QVERIFY(odd.startsWith("<84>1 2027-01-01T00:00:00.123Z abc zirah-remote - input - "));
        QVERIFY(!odd.contains('\n') && !odd.contains('\x01'));
        QVERIFY(odd.size() <= 2048);
        QVERIFY(QString::fromUtf8(odd).toUtf8() == odd);
        QVERIFY(RemoteLog::line(RemoteLog::kNotice, t, QString(), QString(), QStringLiteral("x")).contains(" - zirah-remote - - - "));
        // Which program it's from: RFC 5424's registered SD-ID "origin" (review L1)
        QCOMPARE(RemoteLog::line(RemoteLog::kNotice, t, QStringLiteral("ana-pc"), QStringLiteral("in"), QStringLiteral("x"), QStringLiteral("zirah-shell")),
                 QByteArray("<85>1 2027-01-01T00:00:00.123Z ana-pc zirah-remote - in [origin software=\"zirah-shell\"] \xEF\xBB\xBFx"));
        QVERIFY(RemoteLog::line(RemoteLog::kNotice, t, QStringLiteral("ana-pc"), QStringLiteral("in"), QStringLiteral("x"), QStringLiteral("a\"] [b")).contains(" in [origin software=\"ab\"] "));
    }

    // The queue, through a stand-in for zirah-remote-logsend on a socket of the test's own
    void logQueue()
    {
        QTemporaryDir d;
        const QString path = d.path() + QStringLiteral("/feed");
        const int listener = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
        sockaddr_un sa{};
        sa.sun_family = AF_UNIX;
        std::strncpy(sa.sun_path, QFile::encodeName(path).constData(), sizeof sa.sun_path - 1);
        QVERIFY(::bind(listener, reinterpret_cast<sockaddr *>(&sa), sizeof sa) == 0);
        QVERIFY(::listen(listener, 4) == 0);
        RemoteLog log;
        log.feedPath = path;
        QSignalSpy addresses(&log, &RemoteLog::addressesChanged);
        // (an address as typed: no lookup)
        log.setTo(QStringLiteral("192.0.2.10"), 6514);
        QCOMPARE(log.ips(), QStringList{QStringLiteral("192.0.2.10")});
        QVERIFY(addresses.size() >= 1);
        const int feed = ::accept4(listener, nullptr, nullptr, SOCK_CLOEXEC);
        QVERIFY(feed >= 0);
        const auto next = [&](int ms = 3000) -> QByteArray {
            char buf[4096];
            for (int waited = 0; waited < ms; waited += 10) {
                const ssize_t n = ::recv(feed, buf, sizeof buf, MSG_DONTWAIT);
                if (n > 0) return QByteArray(buf, n);
                QTest::qWait(10);
            }
            return {};
        };
        const auto tell = [&](const QByteArray &p) { QCOMPARE(::send(feed, p.constData(), size_t(p.size()), MSG_NOSIGNAL), ssize_t(p.size())); };
        const QByteArray to = next();
        QVERIFY(to.startsWith("to "));
        const QJsonObject where = QJsonDocument::fromJson(to.mid(3)).object();
        QCOMPARE(where.value(QLatin1String("host")).toString(), QStringLiteral("192.0.2.10"));
        QCOMPARE(where.value(QLatin1String("port")).toInt(), 6514);
        QCOMPARE(where.value(QLatin1String("addresses")).toArray(), QJsonArray{"192.0.2.10"});
        // Lines wait until it's up
        log.add(QStringLiteral("in"), QStringLiteral("Ana's Mac connected"));
        QVERIFY(next(200).isEmpty());
        tell("up {\"address\":\"192.0.2.10\"}");
        QTRY_COMPARE(log.status().value(QLatin1String("state")).toString(), QStringLiteral("up"));
        QByteArray l = next();
        QVERIFY(l.startsWith("line "));
        QJsonObject one = QJsonDocument::fromJson(l.mid(5)).object();
        QVERIFY(one.value(QLatin1String("msg")).toString().contains(QLatin1String(" zirah-remote - in - ")));
        const qint64 first = one.value(QLatin1String("n")).toInteger();
        log.add(QStringLiteral("out"), QStringLiteral("Ana's Mac disconnected after 5 minutes"));
        l = next();
        const qint64 second = QJsonDocument::fromJson(l.mid(5)).object().value(QLatin1String("n")).toInteger();
        QVERIFY(second > first);
        QCOMPARE(log.status().value(QLatin1String("held")).toInt(), 2);
        tell("sent {\"n\":" + QByteArray::number(first) + "}");
        QTRY_COMPARE(log.status().value(QLatin1String("held")).toInt(), 1);
        // Cut off: the one not sent goes again once it's asked again and up
        tell("down {\"why\":\"certificate\"}");
        QTRY_COMPARE(log.status().value(QLatin1String("state")).toString(), QStringLiteral("down"));
        QCOMPARE(log.status().value(QLatin1String("why")).toString(), QStringLiteral("certificate"));
        // (asked again later: the feed opens again at the next tick after its wait)
        ::close(feed);
        // 1000 at most: the oldest go, and it's said
        for (int i = 0; i < RemoteLog::kMost + 5; ++i) log.add(QStringLiteral("clipboard"), QStringLiteral("line %1").arg(i));
        QCOMPARE(log.status().value(QLatin1String("held")).toInt(), RemoteLog::kMost);
        QCOMPARE(log.status().value(QLatin1String("dropped")).toInt(), 6);
        // Off: nothing waits, nothing to reach
        log.setTo(QString(), 0);
        QCOMPARE(log.status().value(QLatin1String("state")).toString(), QStringLiteral("off"));
        QCOMPARE(log.status().value(QLatin1String("held")).toInt(), 0);
        QVERIFY(log.ips().isEmpty());
        log.add(QStringLiteral("in"), QStringLiteral("nobody"));
        QCOMPARE(log.status().value(QLatin1String("held")).toInt(), 0);
        ::close(listener);
    }

    // A sender that says anything but its three words: its feed is closed (review L3)
    // A packet on the stand-in's end within 3 s (QTRY_VERIFY would read a second one)
    static bool waitPacket(int feed)
    {
        char buf[4096];
        for (int waited = 0; waited < 3000; waited += 10) {
            if (::recv(feed, buf, sizeof buf, MSG_DONTWAIT) > 0) return true;
            QTest::qWait(10);
        }
        return false;
    }

    void feedNonsenseClosed()
    {
        for (const QByteArray said : {QByteArray("hello {}"), QByteArray("up not-json"), QByteArray("sent"), QByteArray("up [1]")}) {
            QTemporaryDir d;
            const QString path = d.path() + QStringLiteral("/feed");
            const int listener = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
            sockaddr_un sa{};
            sa.sun_family = AF_UNIX;
            std::strncpy(sa.sun_path, QFile::encodeName(path).constData(), sizeof sa.sun_path - 1);
            QVERIFY(::bind(listener, reinterpret_cast<sockaddr *>(&sa), sizeof sa) == 0);
            QVERIFY(::listen(listener, 4) == 0);
            RemoteLog log;
            log.feedPath = path;
            log.setTo(QStringLiteral("192.0.2.10"), 6514);
            const int feed = ::accept4(listener, nullptr, nullptr, SOCK_CLOEXEC);
            QVERIFY(feed >= 0);
            char buf[4096];
            QVERIFY(waitPacket(feed));   // "to"
            QCOMPARE(::send(feed, said.constData(), size_t(said.size()), MSG_NOSIGNAL), ssize_t(said.size()));
            // (closed at its end: this end reads its end of the stream)
            ssize_t got = -1;
            for (int waited = 0; waited < 3000 && got != 0; waited += 10) {
                QTest::qWait(10);
                got = ::recv(feed, buf, sizeof buf, MSG_DONTWAIT);
            }
            QCOMPARE(got, ssize_t(0));
            QVERIFY(log.status().value(QLatin1String("state")).toString() != QLatin1String("up"));
            ::close(feed);
            ::close(listener);
        }
    }

    void droppedSaidFirst()
    {
        QTemporaryDir d;
        const QString path = d.path() + QStringLiteral("/feed");
        const int listener = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
        sockaddr_un sa{};
        sa.sun_family = AF_UNIX;
        std::strncpy(sa.sun_path, QFile::encodeName(path).constData(), sizeof sa.sun_path - 1);
        QVERIFY(::bind(listener, reinterpret_cast<sockaddr *>(&sa), sizeof sa) == 0);
        QVERIFY(::listen(listener, 4) == 0);
        RemoteLog log;
        log.feedPath = path;
        log.setTo(QStringLiteral("2001:db8::10"), 1514);
        const int feed = ::accept4(listener, nullptr, nullptr, SOCK_CLOEXEC);
        QVERIFY(feed >= 0);
        char buf[4096];
        QVERIFY(waitPacket(feed));   // "to"
        for (int i = 0; i < RemoteLog::kMost + 3; ++i) log.add(QStringLiteral("files"), QStringLiteral("line %1").arg(i));
        const QByteArray up = "up {\"address\":\"2001:db8::10\"}";
        ::send(feed, up.constData(), size_t(up.size()), MSG_NOSIGNAL);
        QByteArray first;
        for (int waited = 0; waited < 3000 && first.isEmpty(); waited += 10) {
            const ssize_t n = ::recv(feed, buf, sizeof buf, MSG_DONTWAIT);
            if (n > 0) first = QByteArray(buf, n);
            else QTest::qWait(10);
        }
        const QString msg = QJsonDocument::fromJson(first.mid(5)).object().value(QLatin1String("msg")).toString();
        // (MSGID "dropped", then the origin element saying whose line it is: the review's L1)
        QVERIFY2(msg.contains(QLatin1String(" zirah-remote - dropped [origin ")) && msg.contains(QLatin1String("3 older lines were dropped")), qPrintable(msg));
        QVERIFY(msg.startsWith(QLatin1String("<84>1 ")));
        ::close(feed);
        ::close(listener);
    }
};

QTEST_GUILESS_MAIN(TestRemoteRules)
#include "tst_remoterules.moc"
