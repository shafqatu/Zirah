// Zirah Reader's side of phone scanning (helperlink.cpp, phonelink.cpp) with the
// real helper serving on loopback: the code, a page locked the way the phone
// locks it arriving opened, a page locked with another key refused, notes,
// time, and stopping.
#include "helperlink.h"
#include "phonelink.h"

#include <QBuffer>
#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <sodium.h>
#include <sys/stat.h>

namespace {

QByteArray lock(const QByteArray &page, const QByteArray &key)
{
    QByteArray out(crypto_secretbox_NONCEBYTES + crypto_secretbox_MACBYTES + page.size(), Qt::Uninitialized);
    auto *o = reinterpret_cast<unsigned char *>(out.data());
    randombytes_buf(o, crypto_secretbox_NONCEBYTES);
    crypto_secretbox_easy(o + crypto_secretbox_NONCEBYTES, reinterpret_cast<const unsigned char *>(page.constData()), page.size(), o,
                          reinterpret_cast<const unsigned char *>(key.constData()));
    return out;
}

}   // namespace

class TestPhoneLink : public QObject
{
    Q_OBJECT
    QTemporaryDir m_runtime;
    QNetworkAccessManager m_net;

    QNetworkReply *wait(QNetworkReply *reply)
    {
        QSignalSpy done(reply, &QNetworkReply::finished);
        if (!reply->isFinished()) done.wait(30000);
        return reply;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(sodium_init() >= 0);
        qputenv("XDG_RUNTIME_DIR", m_runtime.path().toLocal8Bit());
        m_net.setProxy(QNetworkProxy::NoProxy);
        HelperLink::setProgram(QStringLiteral(HELPER_PATH), {QStringLiteral("--test-address"), QStringLiteral("127.0.0.1")});
    }

    void phoneScanning()
    {
        PhoneLink link;
        QSignalSpy arrived(&link, &PhoneLink::pageArrived), retaken(&link, &PhoneLink::pageRetaken), refused(&link, &PhoneLink::pageRefused);
        link.start();
        QCOMPARE(link.state(), QStringLiteral("starting"));
        QTRY_COMPARE_WITH_TIMEOUT(link.state(), QStringLiteral("open"), 5000);
        QCOMPARE(link.network(), QStringLiteral("Test"));
        QVERIFY(link.secondsLeft() > 590 && link.secondsLeft() <= 600);
        QVERIFY(link.address().startsWith(QStringLiteral("127.0.0.1:")));

        // The code: its picture has no key in its URL, its text has the key after the #
        QVERIFY(link.qrSource().startsWith(QStringLiteral("image://phoneqr/")));
        const QString id = link.qrSource().section(u'/', -1);
        const QString text = PhoneQrProvider::textOf(id);
        const QUrl url(text);
        QVERIFY(url.hasFragment());
        const QByteArray key = QByteArray::fromBase64(url.fragment().toLatin1(), QByteArray::Base64UrlEncoding);
        QCOMPARE(key.size(), int(crypto_secretbox_KEYBYTES));
        QVERIFY(!link.qrSource().contains(url.fragment()));
        PhoneQrProvider provider;
        QSize size;
        const QImage qr = provider.requestImage(id, &size, QSize(400, 400));
        QVERIFY(size.width() <= 400 && size.width() >= 300);   // whole modules, as many pixels each as fit
        QCOMPARE(qr.size(), size);
        QCOMPARE(QColor(qr.pixel(2, 2)), QColor(Qt::white));          // the quiet zone
        bool dark = false;
        for (int x = 0; x < qr.width() && !dark; ++x) dark = qGray(qr.pixel(x, qr.height() / 2)) < 64;
        QVERIFY(dark);

        // The phone says hello: who joined
        QNetworkRequest hello(QUrl(url.toString(QUrl::RemoveFragment) + QStringLiteral("/hello")));
        hello.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Linux; Android 14; Pixel 8 Build/AP2A) Mobile");
        QCOMPARE(wait(m_net.post(hello, QByteArray()))->error(), QNetworkReply::NoError);
        QTRY_COMPARE(link.joinedName(), QStringLiteral("Pixel 8"));

        // A photo, locked as the phone locks it: it arrives opened, private,
        // and the locked copy is gone
        QImage photo(1200, 1600, QImage::Format_RGB32);
        photo.fill(QColor(240, 236, 228));
        QByteArray jpeg;
        QBuffer buf(&jpeg);
        buf.open(QIODevice::WriteOnly);
        QVERIFY(photo.save(&buf, "JPEG", 90));
        QNetworkRequest page(QUrl(url.toString(QUrl::RemoveFragment) + QStringLiteral("/page")));
        page.setHeader(QNetworkRequest::ContentTypeHeader, "application/octet-stream");
        QNetworkReply *r = wait(m_net.post(page, lock(jpeg, key)));
        QCOMPARE(r->error(), QNetworkReply::NoError);
        QCOMPARE(QJsonDocument::fromJson(r->readAll()).object().value("n").toInt(), 1);
        QTRY_COMPARE(arrived.count(), 1);
        const QString path = arrived.first().at(0).toString();
        QCOMPARE(arrived.first().at(1).toInt(), 1);
        QVERIFY(path.startsWith(QDir::tempPath() + "/zirah-reader-phone-"));
        QVERIFY(path.endsWith(".jpg"));
        QFile out(path);
        QVERIFY(out.open(QIODevice::ReadOnly));
        QCOMPARE(out.readAll(), jpeg);
        struct stat st {};
        QCOMPARE(::stat(QFile::encodeName(path).constData(), &st), 0);
        QCOMPARE(st.st_mode & 0777, mode_t(0600));
        QVERIFY(!QFile::exists(m_runtime.path() + "/zirah-reader/phone/page-1.locked"));
        QCOMPARE(link.pagesIn(), 1);
        QFile::remove(path);

        // Locked with another key (someone who didn't read the code): dropped
        QByteArray other(32, 0);
        randombytes_buf(other.data(), 32);
        QCOMPARE(wait(m_net.post(page, lock(jpeg, other)))->error(), QNetworkReply::NoError);
        QTRY_COMPARE(refused.count(), 1);
        QCOMPARE(refused.first().at(0).toInt(), 2);
        QCOMPARE(arrived.count(), 1);
        QVERIFY(!QFile::exists(m_runtime.path() + "/zirah-reader/phone/page-2.locked"));

        // Ask the phone again; the photo taken for it says which page it replaces
        link.askAgain(1, QStringLiteral("Page 5"));
        QNetworkReply *notes = wait(m_net.get(QNetworkRequest(QUrl(url.toString(QUrl::RemoveFragment) + QStringLiteral("/notes?after=0")))));
        const QJsonObject note = QJsonDocument::fromJson(notes->readAll()).object().value("notes").toArray().first().toObject();
        QCOMPARE(note.value("page").toInt(), 1);
        QCOMPARE(note.value("label").toString(), QStringLiteral("Page 5"));
        QNetworkRequest again(QUrl(url.toString(QUrl::RemoveFragment) + QStringLiteral("/page?again=1")));
        again.setHeader(QNetworkRequest::ContentTypeHeader, "application/octet-stream");
        QCOMPARE(wait(m_net.post(again, lock(jpeg, key)))->error(), QNetworkReply::NoError);
        QTRY_COMPARE(retaken.count(), 1);
        QCOMPARE(retaken.first().at(0).toInt(), 3);
        QCOMPARE(retaken.first().at(1).toInt(), 1);
        QFile::remove(arrived.last().at(0).toString());

        // The helper's word alone can't make Zirah Reader read or delete a file
        // that isn't one of its page files
        QTemporaryDir elsewhere;
        const QString decoy = elsewhere.path() + "/page-9.locked";
        QFile d(decoy);
        QVERIFY(d.open(QIODevice::WriteOnly));
        d.write(lock(jpeg, key));
        d.close();
        emit HelperLink::shared()->phonePage(9, decoy, 0);
        emit HelperLink::shared()->phonePage(9, QStringLiteral("/etc/passwd"), 0);
        QVERIFY(QFile::exists(decoy));
        QCOMPARE(arrived.count(), 2);

        // Stop: the door closes, the code and its key are forgotten
        link.stop();
        QCOMPARE(link.state(), QString());
        QVERIFY(link.qrSource().isEmpty());
        QVERIFY(PhoneQrProvider::textOf(id).isEmpty());
        QTest::qWait(300);
        QCOMPARE(wait(m_net.get(QNetworkRequest(QUrl(url.toString(QUrl::RemoveFragment)))))->error(), QNetworkReply::ConnectionRefusedError);
        QCOMPARE(link.state(), QString());   // the helper's "closed" changes nothing

        // And a new code works again, with a new key
        link.start();
        QTRY_COMPARE_WITH_TIMEOUT(link.state(), QStringLiteral("open"), 5000);
        QVERIFY(PhoneQrProvider::textOf(link.qrSource().section(u'/', -1)) != text);
        link.stop();
    }
};

QTEST_MAIN(TestPhoneLink)
#include "tst_phonelink.moc"
