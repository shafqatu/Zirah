// SPDX-License-Identifier: GPL-3.0-or-later
// Search by meaning, without its model: a made-up one in its place that knows
// a few words and which of them mean the same. What the real one finds was
// measured by hand (docs/design.md, "Search by meaning").
//
//   scripts/dev.sh tests meaning
#include "closeness.h"
#include "fetcher.h"
#include "index.h"
#include "meaning.h"
#include "middles.h"
#include "passages.h"
#include "picturesdoor.h"
#include "settings.h"
#include "store.h"
#include "tongue.h"
#include "vectors.h"
#include "when.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

#include <sqlite3.h>

#include <cmath>
#include <random>

using namespace zirah::meaning;

namespace
{
// Words that mean the same have the same number; each number is a direction of its own
const QHash<QString, int> &same()
{
    static const QHash<QString, int> h{
        {"hotel", 1}, {"booking", 1}, {"room", 1}, {"reserved", 1}, {"gasthof", 1}, {"stay", 1}, {"trip", 1}, {"journey", 1}, {"hotels", 1},
        {"dentist", 2}, {"teeth", 2}, {"tooth", 2}, {"rent", 3}, {"landlord", 3}, {"flat", 3}, {"cake", 4}, {"flour", 4}, {"butter", 4}, {"dog", 5}, {"dogs", 5}, {"puppy", 5}, {"spaniel", 5},
        {"beach", 6}, {"sea", 6}, {"sand", 6}, {"snow", 7}, {"winter", 7}, {"car", 8}, {"garage", 8}, {"brakes", 8}};
    return h;
}

class MadeUp : public Embedder
{
  public:
    using Embedder::Embedder;
    QString version_ = "one";
    bool pictures = true;
    int asked = 0, rests = 0;
    QString why;

    QList<float> of(const QJsonValue &item) const
    {
        const float *middle;
        QString text;
        if (item.isString()) {
            text = item.toString();
            middle = text.startsWith("task:") ? kQuestionMiddle : kPaperMiddle;
            text.remove("task: search result | query: ");
        } else {
            // A picture's words are after its first bytes
            text = QString::fromUtf8(QByteArray::fromBase64(item.toObject()["jpeg"].toString().toLatin1()).mid(4));
            middle = kPictureMiddle;
        }
        QList<float> v(768, 0.0f);
        for (int i = 0; i < 256; ++i) v[i] = middle[i];
        bool any = false;
        static const QRegularExpression word("[a-z]+");
        for (auto it = word.globalMatch(text.toLower()); it.hasNext();) {
            const int k = same().value(it.next().captured(0));
            if (!k) continue;
            any = true;
            std::mt19937 r{unsigned(k)};
            std::normal_distribution<float> d(0, 1.0f / 16);
            for (int i = 0; i < 256; ++i) v[i] += d(r) * 0.4f;
        }
        if (!any) {
            std::mt19937 r{unsigned(qHash(text) % 100000 + 1000)};
            std::normal_distribution<float> d(0, 1.0f / 16);
            for (int i = 0; i < 256; ++i) v[i] += d(r) * 0.4f;
        }
        return v;
    }
    void ask(const QJsonArray &items, bool, const Then &then) override
    {
        ++asked;
        QList<QList<float>> out;
        for (const QJsonValue &v : items) out << of(v);
        QMetaObject::invokeMethod(this, [this, then, out] { then(why, why.isEmpty() ? out : QList<QList<float>>()); }, Qt::QueuedConnection);
    }
    void rest() override { ++rests; }
    QJsonObject status() const override
    {
        return {{"version", version_}, {"words", QJsonObject{{"here", true}}}, {"pictures", QJsonObject{{"here", pictures}}}};
    }
};

// A server that gives a file, or a part of it, and can stop in the middle
class Server : public QTcpServer
{
  public:
    QByteArray file;
    qint64 stopAfter = -1;      // bytes of the body, once
    bool ranges = true;
    int status = 0;
    QList<QByteArray> asked;
    Server()
    {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket *s = nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, this, [this, s] {
                const QByteArray head = s->readAll();
                asked << head;
                if (status) { s->write("HTTP/1.1 " + QByteArray::number(status) + " No\r\nContent-Length: 4\r\nConnection: close\r\n\r\nsorry"); s->disconnectFromHost(); return; }
                qint64 from = 0;
                const qsizetype r = head.toLower().indexOf("range: bytes=");
                if (r >= 0 && ranges) from = head.mid(r + 13).split('-').first().toLongLong();
                const QByteArray body = file.mid(from);
                s->write((from ? "HTTP/1.1 206 Partial\r\n" : "HTTP/1.1 200 OK\r\n") + QByteArray("Content-Length: ") + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n");
                if (stopAfter >= 0) { s->write(body.left(stopAfter)); stopAfter = -1; }
                else s->write(body);
                s->disconnectFromHost();
            });
        });
    }
    PinnedFile pinned() const
    {
        return {"words", "model.gguf", QUrl(QString("http://127.0.0.1:%1/model").arg(serverPort())), file.size(), QCryptographicHash::hash(file, QCryptographicHash::Sha256).toHex()};
    }
};
}

class TestMeaning : public QObject
{
    Q_OBJECT
    QTemporaryDir m_home;
    std::unique_ptr<Index> m_index;
    std::unique_ptr<Settings> m_settings;
    std::unique_ptr<MadeUp> m_model;
    std::unique_ptr<Meaning> m_meaning;
    QString m_db;

    static QString repeated(const QString &s, int n) { QString o; for (int i = 0; i < n; ++i) o += s; return o; }
    qint64 paper(const QString &path, const QStringList &pages, const QDate &day = QDate::currentDate(), const QString &title = {})
    {
        const qint64 id = m_index->put(path, 1000, day.startOfDay().toSecsSinceEpoch(), 0);
        m_index->store(id, {{"ok", true}, {"title", title}, {"parts", QJsonArray::fromStringList(pages)}}, {});
        return id;
    }
    qint64 photo(const QString &path, const QByteArray &words, const QDate &day = QDate::currentDate())
    {
        const qint64 id = m_index->put(path, 1000, day.startOfDay().toSecsSinceEpoch(), 0);
        const QString thumb = m_home.path() + QString("/thumb-%1.jpg").arg(id);
        QFile f(thumb);
        if (!f.open(QIODevice::WriteOnly)) return 0;
        f.write("\xff\xd8\xff\xe0" + words);
        f.close();
        m_index->store(id, {{"ok", true}, {"meta", QJsonObject{{"taken", day.toString(Qt::ISODate)}}}}, thumb);
        return id;
    }
    Query q(const QString &text) const { Query x; x.text = text; x.words = text.split(' '); return x; }
    QJsonObject wait(const std::function<void(const Meaning::Answer &)> &f)
    {
        QJsonObject out;
        bool got = false;
        f([&](const QJsonObject &o) { out = o; got = true; });
        if (!QTest::qWaitFor([&] { return got; }, 5000)) qWarning("no answer");
        return out;
    }
    QJsonObject find(const QString &text, const QJsonObject &options = {}) { return wait([&](const Meaning::Answer &a) { m_meaning->find(q(text), options, a); }); }
    static QStringList names(const QJsonObject &o, const char *k = "files")
    {
        QStringList out;
        for (const QJsonValue &v : o[k].toArray()) out << v.toObject()["name"].toString();
        return out;
    }
    bool onDisk(const QByteArray &what) const
    {
        for (const char *s : {"", "-wal"}) {
            QFile f(m_db + s);
            if (f.open(QIODevice::ReadOnly) && f.readAll().contains(what)) return true;
        }
        return false;
    }
    int count(const char *sql) const
    {
        sqlite3_stmt *s = nullptr;
        sqlite3_prepare_v2(m_index->db(), sql, -1, &s, nullptr);
        const int n = s && sqlite3_step(s) == SQLITE_ROW ? sqlite3_column_int(s, 0) : -1;
        sqlite3_finalize(s);
        return n;
    }

  private slots:
    void initTestCase()
    {
        qputenv("HOME", m_home.path().toLocal8Bit());
        qputenv("XDG_CONFIG_HOME", (m_home.path() + "/.config").toLocal8Bit());
        qputenv("XDG_DATA_HOME", (m_home.path() + "/.local/share").toLocal8Bit());
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));
    }
    void init()
    {
        QFile::remove(Settings::path());
        m_db = m_home.path() + "/index.db";
        for (const char *s : {"", "-wal", "-shm"}) QFile::remove(m_db + s);
        m_index = std::make_unique<Index>();
        QVERIFY(m_index->open(m_db));
        m_settings = std::make_unique<Settings>();
        m_settings->set("meaning.words", true);
        m_settings->set("meaning.pictures", true);
        m_model = std::make_unique<MadeUp>();
        m_meaning = std::make_unique<Meaning>(m_index.get(), m_settings.get(), m_model.get());
        m_meaning->indexOpened();
        QVERIFY(m_meaning->store().isOpen());
    }
    void cleanup()
    {
        m_meaning.reset();
        m_index.reset();
    }

    // ---- the parts
    void numbers()
    {
        Vec a{}, b{};
        for (int i = 0; i < 256; ++i) { a[size_t(i)] = float(std::sin(i)); b[size_t(i)] = float(std::cos(i * 3)); }
        QVERIFY(unit(&a));
        QVERIFY(unit(&b));
        QVERIFY(qAbs(closeness(a, a) - 1) < 1e-4f);
        const QByteArray pa = pack(a), pb = pack(b);
        QCOMPARE(pa.size(), 256);
        QVERIFY(qAbs(closeness(a, pb.constData()) - closeness(a, b)) < 0.02f);
        const QByteArray both = pa + pb;
        float out[2];
        closeness(a, both.constData(), 2, out);
        QVERIFY(out[0] > 0.97f);
        QVERIFY(qAbs(out[1] - closeness(a, b)) < 0.02f);
        Vec none{};
        QVERIFY(!unit(&none));
        const QList<float> few(100, 1.0f);
        QVERIFY(!settle(few.constData(), few.size(), Side::Paper, &a));
    }
    void passagesCoverTheText()
    {
        const QString text = repeated("This is a sentence about nothing much at all. ", 60) + "\n\n" + repeated("Another paragraph, longer. ", 50);
        const QList<Passage> all = passages(text);
        QVERIFY(all.size() > 3);
        int at = 0;
        for (const Passage &p : all) {
            QVERIFY(p.length > 0 && p.length <= 760);
            QVERIFY(text.mid(at, qMax(0, p.at - at)).trimmed().isEmpty());     // nothing left out between two
            at = p.at + p.length;
        }
        QVERIFY(text.mid(at).trimmed().isEmpty());
        QVERIFY(passages("").isEmpty());
        QVERIFY(passages("   \n ").isEmpty());
        const QList<Passage> s = sentences("We stayed at the Gasthof. It was very cold there! Was it worth the money?", 0, 73);
        QCOMPARE(s.size(), 3);
        // No full stops at all (a list, a log) is still cut into pieces
        for (const Passage &p : passages(repeated("word ", 2000))) QVERIFY(p.length <= 760);
        const QList<int> some = spread(1000);
        QCOMPARE(some.size(), kMostPassages);
        QCOMPARE(some.first(), 0);
        QCOMPARE(spread(5).size(), 5);
    }
    void times_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("rest");
        QTest::addColumn<QString>("from");
        QTest::addColumn<QString>("to");
        QTest::newRow("month") << "the hotel booking from March" << "the hotel booking" << "2026-03-01" << "2026-04-01";
        QTest::newRow("a month not come yet") << "party in December" << "party" << "2025-12-01" << "2026-01-01";
        QTest::newRow("month and year") << "invoice August 2024" << "invoice" << "2024-08-01" << "2024-09-01";
        QTest::newRow("year") << "letters from 2023" << "letters" << "2023-01-01" << "2024-01-01";
        QTest::newRow("last summer") << "dog on the beach last summer" << "dog on the beach" << "2026-06-01" << "2026-09-01";
        QTest::newRow("may is a word") << "what may happen" << "" << "" << "";
        QTest::newRow("march is a word") << "the long march home" << "" << "" << "";
        QTest::newRow("a number") << "room 2023" << "" << "" << "";
        QTest::newRow("nothing") << "cake with lemon" << "" << "" << "";
    }
    void times()
    {
        QFETCH(QString, text);
        QFETCH(QString, rest);
        QFETCH(QString, from);
        QFETCH(QString, to);
        const When w = when(text, QDate(2026, 10, 5));
        QCOMPARE(w.valid(), !from.isEmpty());
        if (!w.valid()) return;
        QCOMPARE(w.rest, rest);
        QCOMPARE(w.from.toString(Qt::ISODate), from);
        QCOMPARE(w.to.toString(Qt::ISODate), to);
    }
    void timesInUrdu()
    {
        // The little word after the month goes with it
        const When w = when(QStringLiteral("مارچ کی ہوٹل بکنگ"), QDate(2026, 10, 5), QLocale(QLocale::Urdu));
        QVERIFY(w.valid());
        QCOMPARE(w.rest, QStringLiteral("ہوٹل بکنگ"));
        QCOMPARE(w.said, QStringLiteral("مارچ"));
        QCOMPARE(w.from, QDate(2026, 3, 1));
    }
    void tongues()
    {
        QCOMPARE(tongue("The landlord writes that the rent is going to be higher from the first of June"), QString("en"));
        QCOMPARE(tongue("Die Miete wird ab dem ersten Juni höher, schreibt der Vermieter"), QString("de"));
        QCOMPARE(tongue("ہوٹل کی بکنگ کی تصدیق مارچ میں ہو گئی تھی"), QString("ur"));
        QCOMPARE(tongue("د کور د کرایې لوړېدل، کله به ډېرېږي"), QString("ps"));
        QCOMPARE(knows("ps"), 0);
        QCOMPARE(knows("ur"), 1);
        QCOMPARE(knows("de"), 2);
        QCOMPARE(tongue("42"), QString());
    }

    // ---- the index
    void readsAndFinds()
    {
        paper("/home/noor/Trips/letter-0312.pdf", {"Dear Ms Sayed, we have kept a double room for you. The Gasthof is five minutes from the station."}, QDate::currentDate());
        paper("/home/noor/Letters/teeth.txt", {"Your teeth are fine, says the dentist."});
        paper("/home/noor/Home/rent.odt", {"The landlord wants more rent for the flat."});
        photo("/home/noor/Pictures/IMG_2231.jpg", "dog beach");
        photo("/home/noor/Pictures/IMG_2232.jpg", "snow");
        m_meaning->readAllNow();
        QCOMPARE(count("SELECT count(*) FROM meant WHERE words = 1"), 3);
        QCOMPARE(count("SELECT count(*) FROM meant WHERE picture = 1"), 2);

        const QJsonObject r = find("hotel booking", {{"marks", true}});
        QCOMPARE(r["state"].toString(), QString("ready"));
        QCOMPARE(names(r), QStringList{"letter-0312.pdf"});
        const QJsonObject f = r["files"].toArray().at(0).toObject();
        QCOMPARE(f["page"].toInt(), 1);
        QVERIFY(f["closeness"].toInt() >= 1);
        QVERIFY(f["snippet"].toString().contains(QChar(1)) && f["snippet"].toString().contains(QChar(2)));
        QCOMPARE(names(find("puppy on the sand"), "photos"), QStringList{"IMG_2231.jpg"});
        QCOMPARE(find("puppy on the sand")["first"].toString(), QString("photos"));
        // A question is asked once
        const int asked = m_model->asked;
        find("hotel booking");
        QCOMPARE(m_model->asked, asked);
        // Nothing means it
        QVERIFY(names(find("quantum trombone")).isEmpty());
    }
    void exactOnesArentShownTwice()
    {
        paper("/home/noor/a.txt", {"The hotel is booked."});
        paper("/home/noor/b.txt", {"A room was reserved."});
        m_meaning->readAllNow();
        QCOMPARE(names(find("hotel")), QStringList{"b.txt"});
        QCOMPARE(names(find("hotel", {{"withExact", true}})).size(), 2);
    }
    void timesAreFilters()
    {
        const QDate today = QDate::currentDate(), lastYear(today.year() - 1, 5, 10);
        paper("/home/noor/old.txt", {"A room was reserved."}, lastYear);
        paper("/home/noor/new.txt", {"A room was reserved again."}, today);
        m_meaning->readAllNow();
        const QString words = QString("hotel from %1").arg(today.year() - 1);
        QJsonObject r = find(words);
        QCOMPARE(names(r), QStringList{"old.txt"});
        QCOMPARE(r["time"].toObject()["label"].toString(), QString::number(today.year() - 1));
        r = find(words, {{"anyTime", true}});
        QCOMPARE(names(r).size(), 2);
        QVERIFY(!r.contains("time"));
        // Nothing from then at all: found anyway, and said
        r = find("hotel from 2012");
        QCOMPARE(names(r).size(), 2);
        QVERIFY(r["time"].toObject()["nothing"].toBool());
    }
    void pashtoIsntPromised()
    {
        QCOMPARE(find("د کور د کرایې لوړېدل کله به ډېرېږي")["state"].toString(), QString("language"));
        QCOMPARE(m_model->asked, 0);
    }
    void whyItWasFound()
    {
        paper("/home/noor/letter.txt", {"Dear Ms Sayed. We have kept a double room for you. Breakfast is from seven. The weather is fine."});
        m_meaning->readAllNow();
        const QJsonObject p = wait([&](const Meaning::Answer &a) { m_meaning->preview("/home/noor/letter.txt", q("hotel booking"), {}, a); });
        QCOMPARE(p["mark"].toString(), QString("We have kept a double room for you."));
        QCOMPARE(p["missing"].toArray(), (QJsonArray{"hotel", "booking"}));
        QVERIFY(p["text"].toString().contains(QChar(1) + QString("We have kept a double room for you.") + QChar(2)));
        QVERIFY(wait([&](const Meaning::Answer &a) { m_meaning->preview("/home/noor/none.txt", q("hotel"), {}, a); }).isEmpty());
    }
    void littleWordsArentMissed()
    {
        paper("/home/noor/snow.txt", {QStringLiteral("پہاڑوں پر بہت سردی تھی اور سب سفید تھا۔")});
        m_meaning->readAllNow();
        const QJsonObject p = wait([&](const Meaning::Answer &a) { m_meaning->preview("/home/noor/snow.txt", q(QStringLiteral("برف میں کتا")), {}, a); });
        QCOMPARE(p["missing"].toArray(), (QJsonArray{QStringLiteral("برف"), QStringLiteral("کتا")}));
    }
    void aNewFileIsntAFirstReading()
    {
        paper("/home/noor/a.txt", {"A room was reserved."});
        m_meaning->filesChanged();
        QCOMPARE(m_meaning->status()["once"].toBool(), false);
        m_meaning->readNow();
        QTRY_COMPARE(m_meaning->status()["once"].toBool(), true);
        paper("/home/noor/b.txt", {"The dentist says it's fine."});
        m_meaning->filesChanged();
        const QJsonObject s = m_meaning->status();
        QCOMPARE(s["read"].toInt(), 1);
        QCOMPARE(s["files"].toInt(), 2);
        QCOMPARE(s["once"].toBool(), true);
        // Off and on again is a first reading once more
        for (const bool on : {false, true}) { m_settings->set("meaning.words", on); m_meaning->settingsChanged(); }
        QCOMPARE(m_meaning->status()["once"].toBool(), false);
    }
    void aQuestionComesBeforeReading()
    {
        paper("/home/noor/a.txt", {"A room was reserved."});
        m_settings->set("meaning.away", false);
        find("hotel");
        const int asked = m_model->asked;
        m_meaning->settingsChanged();
        QTest::qWait(900);
        QCOMPARE(m_model->asked, asked);
        QTRY_COMPARE_WITH_TIMEOUT(count("SELECT count(*) FROM meaning"), 1, 8000);
    }
    void readForTheProfessor()
    {
        paper("/home/noor/lease.pdf", {repeated("Nothing of interest here at all, only words. ", 100), "The landlord may put the rent up once a year, with three months' notice.", repeated("More words about nothing. ", 100)});
        paper("/home/noor/short.txt", {"The dentist says it's fine."});
        m_meaning->readAllNow();
        auto read = [&](const QString &path, int letters) { return wait([&](const Meaning::Answer &a) { m_meaning->read(path, "when may the rent go up", letters, a); }); };
        const QJsonObject part = read("/home/noor/lease.pdf", 1000);
        QCOMPARE(part["page"].toInt(), 2);
        QVERIFY(part["text"].toString().contains("three months' notice"));
        QVERIFY(part["text"].toString().size() <= 1100);
        QVERIFY(!part["whole"].toBool());
        QVERIFY(read("/home/noor/lease.pdf", 40000)["whole"].toBool());
        QCOMPARE(read("/home/noor/short.txt", 1000)["text"].toString(), QString("The dentist says it's fine."));
        QVERIFY(read("/home/noor/none.txt", 1000).isEmpty());
    }
    void likeThisOne()
    {
        photo("/home/noor/1.jpg", "dog beach");
        photo("/home/noor/2.jpg", "dog snow");
        photo("/home/noor/3.jpg", "car");
        paper("/home/noor/1.txt", {"The landlord wants rent."});
        paper("/home/noor/2.txt", {"The flat costs more."});
        m_meaning->readAllNow();
        auto like = [&](const QString &path, const QString &words) { return wait([&](const Meaning::Answer &a) { m_meaning->similar(path, words, {}, {}, {}, a); }); };
        QCOMPARE(names(like("/home/noor/1.jpg", {}), "photos"), QStringList{"2.jpg"});
        QCOMPARE(names(like("/home/noor/1.jpg", "but in the snow"), "photos").value(0), QString("2.jpg"));
        QCOMPARE(names(like("/home/noor/1.txt", {})), QStringList{"2.txt"});
        // From outside the index: its small copy comes along
        const QJsonObject r = wait([&](const Meaning::Answer &a) { m_meaning->similar("/media/x/9.jpg", {}, {}, "\xff\xd8\xff\xe0" "car", {}, a); });
        QCOMPARE(names(r, "photos"), QStringList{"3.jpg"});
        QCOMPARE(like("/home/noor/none.jpg", {})["state"].toString(), QString("unreadable"));
    }
    void changedRenamedDeleted()
    {
        const qint64 id = paper("/home/noor/note.txt", {"A room was reserved."});
        m_meaning->readAllNow();
        QCOMPARE(names(find("hotel")), QStringList{"note.txt"});
        // Changed: its old numbers go at once, new ones come
        m_index->put("/home/noor/note.txt", 1100, QDateTime::currentSecsSinceEpoch(), 0);
        QCOMPARE(count("SELECT count(*) FROM meaning"), 0);
        QVERIFY(names(find("hotel")).isEmpty());
        m_index->store(id, {{"ok", true}, {"parts", QJsonArray{"The dentist says it's fine."}}}, {});
        m_meaning->readAllNow();
        QVERIFY(names(find("hotel")).isEmpty());
        QCOMPARE(names(find("teeth")), QStringList{"note.txt"});
        // Renamed: the crawler sees one gone and one come
        m_index->remove(id);
        QCOMPARE(count("SELECT (SELECT count(*) FROM meaning) + (SELECT count(*) FROM meant)"), 0);
        paper("/home/noor/tooth.txt", {"The dentist says it's fine."});
        m_meaning->readAllNow();
        QCOMPARE(names(find("teeth")), QStringList{"tooth.txt"});
        // Deleted
        m_index->removeUnder("/home/noor/tooth.txt");
        QVERIFY(names(find("teeth")).isEmpty());
        QCOMPARE(count("SELECT (SELECT count(*) FROM meaning) + (SELECT count(*) FROM meant) + (SELECT count(*) FROM albums)"), 0);
    }
    void goneWhileItWasRead()
    {
        const qint64 id = paper("/home/noor/note.txt", {"A room was reserved."});
        TopicSpace none;
        Vec v{};
        v[0] = 1;
        m_index->remove(id);
        m_meaning->store().putWords(id, {{1, 0, 5, v}}, none);
        m_meaning->store().putPicture(id, v, none);
        QCOMPARE(count("SELECT (SELECT count(*) FROM meaning) + (SELECT count(*) FROM meant)"), 0);
    }
    void forgetsAFolder()
    {
        const qint64 away = paper("/home/noor/Secret/xylophone-plan.txt", {"Grimblewick reserved a room in Quendor."});
        const qint64 picture = photo("/home/noor/Secret/IMG_7.jpg", "dog");
        paper("/home/noor/Secretary.txt", {"A room was reserved, quite openly."});
        m_index->noteUsed("file", "/home/noor/Secret/xylophone-plan.txt", "xylophone-plan.txt", {}, 1000);
        m_meaning->readAllNow();
        QCOMPARE(names(find("hotel")).size(), 2);
        QVERIFY(onDisk("Grimblewick") && onDisk("xylophone"));
        QVERIFY(QFile::exists(m_home.path() + QString("/thumb-%1.jpg").arg(picture)));

        m_meaning->indexCloses();
        m_index->forget({"/home/noor/Secret"});
        m_meaning->indexOpened();

        QCOMPARE(names(find("hotel")), QStringList{"Secretary.txt"});      // (not the one whose name only begins the same)
        QCOMPARE(count(QString("SELECT count(*) FROM meaning WHERE file IN (%1, %2)").arg(away).arg(picture).toLatin1()), 0);
        for (const char *word : {"Grimblewick", "grimblewick", "Quendor", "quendor", "xylophone", "IMG_7"}) QVERIFY2(!onDisk(word), word);
        QVERIFY(!QFile::exists(m_home.path() + QString("/thumb-%1.jpg").arg(picture)));
        m_index->forget({"/home/noor/Secret", "/home/noor/Never"});     // again, and one never known
        m_index->forget({"/"});                                           // never everything
        QCOMPARE(names(find("hotel")), QStringList{"Secretary.txt"});
    }
    void damaged()
    {
        for (int i = 0; i < 60; ++i) paper(QString("/home/noor/%1.txt").arg(i), {repeated("A room was reserved. ", 40)});
        m_meaning->readAllNow();
        m_index->clean();
        m_meaning->indexCloses();
        m_index->close();
        // Pages in the middle of the file overwritten with nonsense
        QFile f(m_db);
        QVERIFY(f.open(QIODevice::ReadWrite));
        const qint64 size = f.size();
        for (qint64 at = 4096; at + 4096 < size; at += 4096) { f.seek(at); f.write(QByteArray(4000, '\x5a')); }
        f.close();
        m_index->open(m_db);
        m_meaning->indexOpened();
        find("hotel");
        m_index->search(q("room"), 5, true);
        QVERIFY(m_index->damaged() || count("SELECT count(*) FROM files") == 0);
        // What the service does then: made again, and it works
        m_meaning->indexCloses();
        m_index->close();
        for (const char *s : {"", "-wal", "-shm"}) QFile::remove(m_db + s);
        QVERIFY(m_index->open(m_db));
        QVERIFY(!m_index->damaged());
        m_meaning->indexOpened();
        paper("/home/noor/1.txt", {"A room was reserved."});
        m_meaning->readAllNow();
        QCOMPARE(names(find("hotel")), QStringList{"1.txt"});
        // Not a database at all: open() makes a new one by itself
        m_meaning->indexCloses();
        m_index->close();
        for (const char *s : {"-wal", "-shm"}) QFile::remove(m_db + s);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(QByteArray(20000, 'x'));
        f.close();
        QVERIFY(m_index->open(m_db));
        QVERIFY(!m_index->damaged());
        QCOMPARE(count("SELECT count(*) FROM files"), 0);
    }
    void offForgetsEverything()
    {
        paper("/home/noor/a.txt", {"A room was reserved."});
        photo("/home/noor/1.jpg", "dog");
        m_meaning->readAllNow();
        QVERIFY(count("SELECT count(*) FROM meaning") == 2);
        // The pictures alone first
        m_settings->set("meaning.pictures", false);
        m_meaning->settingsChanged();
        QCOMPARE(count("SELECT count(*) FROM meaning"), 1);
        m_settings->set("meaning.words", false);
        m_meaning->settingsChanged();
        QCOMPARE(count("SELECT count(*) FROM sqlite_master WHERE name LIKE 'mean%' OR name = 'albums'"), 0);
        QCOMPARE(find("hotel")["state"].toString(), QString("off"));
        // Search itself goes on without it
        m_index->put("/home/noor/a.txt", 1, 1, 0);
        QCOMPARE(m_index->search(q("a.txt"), 5, true)["filesTotal"].toInt(), 1);
    }
    void anotherModelStartsAgain()
    {
        paper("/home/noor/a.txt", {"A room was reserved."});
        m_meaning->readAllNow();
        QCOMPARE(count("SELECT count(*) FROM meaning"), 1);
        m_meaning->indexCloses();
        m_meaning->indexOpened();
        QCOMPARE(count("SELECT count(*) FROM meaning"), 1);
        m_model->version_ = "two";
        m_meaning->indexCloses();
        m_meaning->indexOpened();
        QCOMPARE(count("SELECT count(*) FROM meaning"), 0);
    }
    void troubleIsSaid()
    {
        paper("/home/noor/a.txt", {"A room was reserved."});
        m_meaning->readAllNow();
        m_model->why = "memory";
        const QJsonObject r = find("hotel");
        QCOMPARE(r["state"].toString(), QString("trouble"));
        QVERIFY(!r["trouble"].toString().isEmpty());
    }
    void waitsForThePerson()
    {
        paper("/home/noor/a.txt", {"A room was reserved."});
        bool battery = true;
        m_meaning->setHost([] { return QString(); }, [&] { return battery; });
        m_settings->set("meaning.away", false);
        m_meaning->settingsChanged();
        QTest::qWait(400);
        QCOMPARE(m_model->asked, 0);
        QVERIFY(!m_meaning->status()["waiting"].toString().isEmpty());
        m_settings->set("meaning.paused", true);
        battery = false;
        m_meaning->settingsChanged();
        QTest::qWait(400);
        QCOMPARE(m_model->asked, 0);
        m_meaning->readNow();
        QTRY_COMPARE(count("SELECT count(*) FROM meaning"), 1);
        QCOMPARE(m_meaning->status()["read"].toInt(), 1);
    }
    void topicsAndAlbums()
    {
        for (int i = 0; i < 5; ++i) photo(QString("/home/noor/%1.jpg").arg(i), i < 3 ? "dog" : "dog beach");
        paper("/home/noor/cake.txt", {"Flour, butter, and a cake in an hour."});
        m_meaning->readAllNow();
        QHash<QString, int> albums;
        const QJsonArray list = m_meaning->albums()["albums"].toArray();
        for (const QJsonValue &v : list) albums.insert(v.toObject()["id"].toString(), v.toObject()["files"].toInt());
        QCOMPARE(albums.value("dogs"), 5);
        QCOMPARE(albums.value("sea"), 2);       // a dog on the beach is in both
        QCOMPARE(m_meaning->topic("sea", true, 10)["files"].toArray().size(), 2);
        QCOMPARE(m_meaning->topic("food", false, 10)["files"].toArray().at(0).toObject()["name"].toString(), QString("cake.txt"));
        QCOMPARE(m_meaning->topic("nonsense", true, 10)["files"].toArray().size(), 0);
        const QJsonObject s = m_meaning->status();
        QCOMPARE(s["files"].toInt(), 6);
        QCOMPARE(s["read"].toInt(), 6);
        QCOMPARE(s["years"].toArray().at(0).toObject()["files"].toInt(), 6);
    }

    // ---- Zirah Pictures' narrow door
    QJsonObject knock(const QString &folder, const QByteArray &question)
    {
        QLocalSocket s;
        s.connectToServer(folder + "/socket");
        if (!s.waitForConnected(1000)) return {{"shut", true}};
        s.write(question + '\n');
        if (!QTest::qWaitFor([&] { return s.state() == QLocalSocket::UnconnectedState; }, 5000)) return {{"silent", true}};
        return QJsonDocument::fromJson(s.readAll()).object();
    }
    // How big it gets, and how fast it still is: 10,000 passages and 10,000 pictures
    void tenThousand()
    {
        sqlite3 *db = m_index->db();
        QVERIFY(sqlite3_exec(db, "BEGIN;"
                                 "WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM n WHERE i < 20000)"
                                 " INSERT INTO files(id, path, name, folder, kind, grp, size, mtime, done, thumb)"
                                 " SELECT i, '/big/' || i, i || '', '/big', '', CASE WHEN i > 10000 THEN 'photo' ELSE 'text' END, 1, 1700000000 + i, 1,"
                                 " CASE WHEN i > 10000 THEN 'x' END FROM n;"
                                 "INSERT INTO parts(id, file, n) SELECT id, id, 0 FROM files WHERE grp = 'text'", nullptr, nullptr, nullptr) == SQLITE_OK);
        auto pages = [&] {
            sqlite3_stmt *q = nullptr;
            sqlite3_prepare_v2(db, "SELECT page_count * page_size FROM pragma_page_count(), pragma_page_size()", -1, &q, nullptr);
            const double n = sqlite3_step(q) == SQLITE_ROW ? double(sqlite3_column_int64(q, 0)) : 0;
            sqlite3_finalize(q);
            return n / 1e6;
        };
        const double before = pages();
        std::mt19937 r{7};
        std::normal_distribution<float> d(0, 1);
        auto any = [&] { Vec v; for (float &x : v) x = d(r); unit(&v); return v; };
        const TopicSpace none;
        Vec wanted{};
        for (int i = 1; i <= 10000; ++i) {
            const Vec v = any();
            if (i == 5000) wanted = v;
            m_meaning->store().putWords(i, {{i, 0, 900, v}}, none);
        }
        for (int i = 10001; i <= 20000; ++i) m_meaning->store().putPicture(i, any(), none);
        QVERIFY(sqlite3_exec(db, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
        const double mb = pages() - before, said = double(m_meaning->store().bytes()) / 1e6;
        QElapsedTimer t;
        t.start();
        QList<Store::Hit> hits = m_meaning->store().closest(wanted, false, 24);
        const double first = double(t.nsecsElapsed()) / 1e6;
        QVERIFY(!hits.isEmpty());
        QCOMPARE(hits.first().file, 5000);
        t.restart();
        for (int i = 0; i < 20; ++i) {
            hits = m_meaning->store().closest(wanted, false, 24);
            m_meaning->store().closest(wanted, true, 24);
        }
        const double after = double(t.nsecsElapsed()) / 20e6;
        qInfo("10,000 passages and 10,000 pictures: %.1f MB in the index (%.1f said); the first question reads them in, %.0f ms; then %.1f ms", mb, said, first, after);
        QVERIFY(mb < 12);
        QVERIFY(qAbs(mb - said) < mb * 0.25);
        QVERIFY(after < 100);
    }
    void picturesAsk()
    {
        photo("/home/noor/Pictures/rex.jpg", "dog beach");
        photo("/home/noor/Pictures/alps.jpg", "snow");
        paper("/home/noor/dog-licence.txt", {"The dog has a licence."});
        m_meaning->readAllNow();
        const QString folder = m_home.path() + "/door";
        PicturesDoor door(m_meaning.get(), [](const QJsonObject &o) { return o; }, nullptr);
        QVERIFY(door.listen(folder));
        QCOMPARE(QFileInfo(folder).permissions() & (QFile::ReadGroup | QFile::WriteGroup | QFile::ExeGroup | QFile::ReadOther | QFile::WriteOther | QFile::ExeOther), QFile::Permissions());

        QJsonObject o = knock(folder, R"({"do":"albums"})");
        QCOMPARE(o["state"].toString(), QString("ready"));
        QCOMPARE(o["read"].toInt(), 2);
        QCOMPARE(o["albums"].toArray().size(), 3);      // the sea, dogs, snow
        QVERIFY(!o["albums"].toArray().at(0).toObject()["covers"].toArray().at(0).toObject()["thumb"].toString().isEmpty());
        o = knock(folder, R"({"do":"album","id":"dogs"})");
        QCOMPARE(o["photos"].toArray().size(), 1);
        QCOMPARE(names(o, "photos"), QStringList{"rex.jpg"});
        o = knock(folder, R"({"do":"photos","words":"puppy"})");
        QCOMPARE(names(o, "photos"), QStringList{"rex.jpg"});
        // Pictures only: nothing about the licence, and nothing but names and places
        const QByteArray all = QJsonDocument(o).toJson();
        QVERIFY(!all.contains("licence") && !all.contains("snippet") && !all.contains("passage"));
        QCOMPARE(knock(folder, R"({"do":"read","path":"/home/noor/dog-licence.txt"})")["state"].toString(), QString("nothing"));
        QCOMPARE(knock(folder, "what?")["state"].toString(), QString("nothing"));

        m_settings->set("meaning.pictures", false);
        QCOMPARE(knock(folder, R"({"do":"albums"})")["state"].toString(), QString("pictures"));
        QVERIFY(knock(folder, R"({"do":"album","id":"dogs"})")["photos"].toArray().isEmpty());
        m_settings->set("meaning.words", false);
        QCOMPARE(knock(folder, R"({"do":"albums"})")["state"].toString(), QString("off"));
    }

    // ---- the model's files
    void fetches()
    {
        QTemporaryDir d;
        Server s;
        s.file = repeated("model ", 200000).toLatin1();
        const PinnedFile f = s.pinned();
        Fetcher x(d.path());
        x.setPatience(100);
        QSignalSpy done(&x, &Fetcher::finished);
        // It breaks off in the middle: goes on from there by itself
        s.stopAfter = 500000;
        x.want({f});
        QTRY_COMPARE(x.state(), QString("waiting"));
        QCOMPARE(QFileInfo(d.path() + "/.model.gguf.part").size(), 500000);
        QVERIFY(!x.have(f));
        QTRY_COMPARE(done.size(), 1);
        QVERIFY(s.asked.last().toLower().contains("range: bytes=500000-"));
        QVERIFY(x.have(f));
        QVERIFY(!QFile::exists(d.path() + "/.model.gguf.part"));
        QCOMPARE(x.state(), QString());
        x.want({f});                // here already
        QVERIFY(!x.busy());
    }
    void fetchGoesOnAfterARestart()
    {
        QTemporaryDir d;
        Server s;
        s.file = repeated("model ", 200000).toLatin1();
        const PinnedFile f = s.pinned();
        {
            Fetcher x(d.path());
            s.stopAfter = 300000;
            x.want({f});
            QTRY_COMPARE(x.state(), QString("waiting"));
            x.stop();
        }
        Fetcher y(d.path());
        QSignalSpy done(&y, &Fetcher::finished);
        y.want({f});
        QTRY_COMPARE(done.size(), 1);
        QVERIFY(s.asked.last().toLower().contains("range: bytes=300000-"));
        QVERIFY(y.have(f));
        // A server that passes over the range sends it all again
        QFile::remove(d.path() + "/model.gguf");
        QFile part(d.path() + "/.model.gguf.part");
        QVERIFY(part.open(QIODevice::WriteOnly));
        part.write(s.file.left(1000));
        part.close();
        s.ranges = false;
        y.want({f});
        QTRY_COMPARE(done.size(), 2);
        QVERIFY(y.have(f));
    }
    void fetchRefusesTheWrongFile()
    {
        QTemporaryDir d;
        Server s;
        s.file = repeated("model ", 20000).toLatin1();
        PinnedFile f = s.pinned();
        s.file[100] = 'X';
        Fetcher x(d.path());
        x.want({f});
        QTRY_COMPARE(x.state(), QString("failed"));
        QCOMPARE(x.why(), QString("wrong"));
        QVERIFY(QDir(d.path()).entryList(QDir::Files | QDir::Hidden).isEmpty());
        // One that's too long, and one that's gone
        s.file = repeated("model ", 30000).toLatin1();
        x.want({f});
        QTRY_COMPARE(x.why(), QString("size"));
        s.status = 404;
        x.want({f});
        QTRY_COMPARE(x.why(), QString("gone"));
        QVERIFY(!x.have(f));
    }
    void fetchWaitsWhenMetered()
    {
        QTemporaryDir d;
        Server s;
        s.file = "small";
        bool metered = true;
        Fetcher x(d.path());
        x.setPatience(50);
        x.setMetered([&] { return metered; });
        x.want({s.pinned()});
        QCOMPARE(x.state(), QString("waiting"));
        QTest::qWait(200);
        QVERIFY(s.asked.isEmpty());
        metered = false;
        QTRY_VERIFY(x.have(s.pinned()));
        // Cancelled: the part goes too
        Fetcher y(d.path() + "/more");
        s.file = repeated("model ", 20000).toLatin1();
        s.stopAfter = 100;
        y.want({s.pinned()});
        QTRY_COMPARE(y.state(), QString("waiting"));
        y.cancel();
        QVERIFY(QDir(d.path() + "/more").entryList(QDir::Files | QDir::Hidden).isEmpty());
        QCOMPARE(y.state(), QString());
    }
};

QTEST_GUILESS_MAIN(TestMeaning)
#include "tst_meaning.moc"
