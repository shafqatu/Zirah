// SPDX-License-Identifier: GPL-3.0-or-later
// Older versions on a trip, against a stand-in service on a bus of its own that can be told to fail:
// nothing may be forgotten that wasn't packed, and what isn't forgotten or isn't back must be said.
#include "files.h"
#include "olderversions.h"

#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTest>
#include <QThread>

#include <atomic>

struct Kept { qlonglong id; QString path; QByteArray bytes; };

class Stand : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Versions1")
  public:
    QList<Kept> kept;
    QStringList forgotten;
    QList<QPair<QString, QByteArray>> returned;
    QString failing;                       // this method says no…
    int times = 0;                         // …so many times (-1: always)
    QList<qlonglong> thin;                 // listed, but let go since
    int asked = 0;

  public slots:
    Q_SCRIPTABLE QString ListFolder(const QString &folder)
    {
        if (no(QStringLiteral("ListFolder"))) return {};
        QJsonArray a;
        for (const Kept &k : kept) if (k.path.startsWith(folder + u'/')) a += QJsonObject{{"id", k.id}, {"path", k.path}, {"time", k.id * 1000}, {"kept", k.id * 1000 + 1}, {"size", qint64(k.bytes.size())}};
        return QString::fromUtf8(QJsonDocument(QJsonObject{{"versions", a}}).toJson());
    }
    Q_SCRIPTABLE QDBusUnixFileDescriptor Open(qlonglong id)
    {
        if (no(QStringLiteral("Open"))) return {};
        for (const Kept &k : kept) {
            if (k.id != id || thin.contains(id)) continue;
            QTemporaryFile f;
            if (!f.open() || f.write(k.bytes) != k.bytes.size() || !f.flush()) return {};
            return QDBusUnixFileDescriptor(f.handle());
        }
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("This version isn’t kept any more."));
        return {};
    }
    Q_SCRIPTABLE qlonglong PutBack(const QString &path, qlonglong, qlonglong, const QDBusUnixFileDescriptor &bytes)
    {
        if (no(QStringLiteral("PutBack"))) return 0;
        QFile f;
        if (!f.open(::dup(bytes.fileDescriptor()), QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) return 0;
        f.seek(0);
        returned << qMakePair(path, f.readAll());
        return returned.size();
    }
    Q_SCRIPTABLE void ForgetFolder(const QString &folder)
    {
        if (no(QStringLiteral("ForgetFolder"))) return;
        forgotten << folder;
    }

  private:
    bool no(const QString &method)
    {
        ++asked;
        if (method != failing || times == 0) return false;
        if (times > 0) --times;
        sendErrorReply(QDBusError::Failed, QStringLiteral("Not now."));
        return true;
    }
};

class VersionsTest : public QObject
{
    Q_OBJECT
    QProcess m_daemon;
    QString m_address;
    QThread m_thread;
    Stand *m_stand = nullptr;
    const QStringList m_folders{QStringLiteral("/home/anna/Work"), QStringLiteral("/home/anna/Taxes")};

    void here(bool yes)
    {
        QMetaObject::invokeMethod(m_stand, [&] {
            QDBusConnection c(QStringLiteral("stand"));
            if (yes) c.registerService(QStringLiteral("org.zirah.Versions")); else c.unregisterService(QStringLiteral("org.zirah.Versions"));
        }, Qt::BlockingQueuedConnection);
    }
    // (the program stands for "installed": this test itself, or one that isn't there)
    travel::OlderVersions versions(bool installed = true)
    {
        return travel::OlderVersions(QDBusConnection(QStringLiteral("trip")), 5, installed ? QCoreApplication::applicationFilePath() : QStringLiteral("/usr/libexec/zirah/not-there"));
    }
    static int packed(const QTemporaryDir &d) { return int(QDir(d.path() + QStringLiteral("/versions")).entryList(QDir::Files).size()); }
    static QByteArray at(const QTemporaryDir &d) { return d.path().toLocal8Bit(); }

  private slots:
    void initTestCase()
    {
        m_daemon.start(QStringLiteral("dbus-daemon"), {QStringLiteral("--session"), QStringLiteral("--nofork"), QStringLiteral("--print-address")});
        if (!m_daemon.waitForStarted(5000)) QSKIP("dbus-daemon isn't installed here: the older versions were NOT tested");
        QVERIFY(m_daemon.waitForReadyRead(10000));
        m_address = QString::fromUtf8(m_daemon.readLine()).trimmed();
        m_stand = new Stand;
        m_stand->moveToThread(&m_thread);
        m_thread.start();
        bool ok = false;
        QMetaObject::invokeMethod(m_stand, [&] {
            QDBusConnection c = QDBusConnection::connectToBus(m_address, QStringLiteral("stand"));
            ok = c.registerObject(QStringLiteral("/org/zirah/Versions"), m_stand, QDBusConnection::ExportScriptableSlots);
        }, Qt::BlockingQueuedConnection);
        QVERIFY(ok);
        QVERIFY(QDBusConnection::connectToBus(m_address, QStringLiteral("trip")).isConnected());
    }
    void cleanupTestCase()
    {
        QDBusConnection::disconnectFromBus(QStringLiteral("trip"));
        if (m_stand) QMetaObject::invokeMethod(m_stand, [] { QDBusConnection::disconnectFromBus(QStringLiteral("stand")); }, Qt::BlockingQueuedConnection);
        m_thread.quit();
        m_thread.wait();
        delete m_stand;
        m_daemon.kill();
        m_daemon.waitForFinished(5000);
    }
    void init()
    {
        m_stand->kept = {{1, QStringLiteral("/home/anna/Work/plan.txt"), "the first plan"}, {2, QStringLiteral("/home/anna/Work/plan.txt"), QByteArray(200000, 'p')}, {3, QStringLiteral("/home/anna/Taxes/2026.ods"), ""}, {4, QStringLiteral("/home/anna/Music/song.txt"), "stays"}};
        m_stand->forgotten.clear(); m_stand->returned.clear(); m_stand->thin.clear(); m_stand->failing.clear(); m_stand->times = 0; m_stand->asked = 0;
        here(true);
    }

    void thereAndBack()
    {
        QTemporaryDir d;
        QVERIFY(versions().pack(m_folders, at(d)).ok);
        QCOMPARE(packed(d), 3);
        QVERIFY(versions().forget(m_folders));
        QCOMPARE(m_stand->forgotten, m_folders);
        QJsonObject report;
        versions().back(at(d), &report);
        QCOMPARE(report.value("versions").toInt(), 3);
        QVERIFY(!report.contains("versionsMissing"));
        QCOMPARE(m_stand->returned.size(), 3);
        for (int i = 0; i < 3; ++i) {
            QCOMPARE(m_stand->returned.at(i).first, m_stand->kept.at(i).path);
            QCOMPARE(m_stand->returned.at(i).second, m_stand->kept.at(i).bytes);
        }
    }
    void withoutThatPart()
    {
        here(false);
        QTemporaryDir d;
        QVERIFY(versions(false).pack(m_folders, at(d)).ok);
        QCOMPARE(packed(d), 0);
        QVERIFY(versions(false).forget(m_folders));
    }
    // Installed, but stopped: its files are there all the same
    void stoppedStopsPacking()
    {
        here(false);
        QTemporaryDir d;
        QVERIFY(!versions().pack(m_folders, at(d)).ok);
        QVERIFY(!QFile::exists(d.path() + QStringLiteral("/versions.json")));
        QVERIFY(!versions().forget(m_folders));
    }
    void noAnswerStopsPacking_data()
    {
        QTest::addColumn<QString>("method");
        QTest::newRow("the list") << QStringLiteral("ListFolder");
        QTest::newRow("a version") << QStringLiteral("Open");
    }
    void noAnswerStopsPacking()
    {
        QFETCH(QString, method);
        m_stand->failing = method;
        m_stand->times = -1;
        QTemporaryDir d;
        const travel::Outcome o = versions().pack(m_folders, at(d));
        QVERIFY(!o.ok);
        QVERIFY(o.words.contains(QStringLiteral("couldn’t be read")));
        QVERIFY(m_stand->forgotten.isEmpty());
        QVERIFY(!QFile::exists(d.path() + QStringLiteral("/versions.json")));
    }
    void askedAgain()
    {
        m_stand->failing = QStringLiteral("ListFolder");
        m_stand->times = 2;
        QTemporaryDir d;
        QVERIFY(versions().pack(m_folders, at(d)).ok);
        QCOMPARE(packed(d), 3);
    }
    void letGoMeanwhile()
    {
        m_stand->thin = {1};
        QTemporaryDir d;
        QVERIFY(versions().pack(m_folders, at(d)).ok);
        QCOMPARE(packed(d), 2);
    }
    void notForgottenIsSaid()
    {
        m_stand->failing = QStringLiteral("ForgetFolder");
        m_stand->times = 3;                                  // the first folder: never; the second one: at once
        QVERIFY(!versions().forget(m_folders));
        QCOMPARE(m_stand->forgotten, QStringList{m_folders.at(1)});
    }
    void notBackIsSaid()
    {
        QTemporaryDir d;
        QVERIFY(versions().pack(m_folders, at(d)).ok);
        m_stand->failing = QStringLiteral("PutBack");
        m_stand->times = 3;
        QJsonObject report;
        versions().back(at(d), &report);
        QCOMPARE(report.value("versions").toInt(), 2);
        QCOMPARE(report.value("versionsMissing").toInt(), 1);
        // One of them, then their list, from a damaged part of the drive
        m_stand->failing.clear();
        QVERIFY(QFile::remove(d.path() + QStringLiteral("/versions/2")));
        report = {};
        versions().back(at(d), &report);
        QCOMPARE(report.value("versions").toInt(), 2);
        QCOMPARE(report.value("versionsMissing").toInt(), 1);
        QVERIFY(QFile::remove(d.path() + QStringLiteral("/versions.json")));
        report = {};
        versions().back(at(d), &report);
        QVERIFY(!report.contains("versions"));
        QCOMPARE(report.value("versionsMissing").toInt(), 2);
        // And a Zirah without that part
        QTemporaryDir e;
        QVERIFY(versions().pack(m_folders, at(e)).ok);
        here(false);
        report = {};
        versions().back(at(e), &report);
        QCOMPARE(report.value("versionsMissing").toInt(), 3);
    }
};

QTEST_GUILESS_MAIN(VersionsTest)
#include "tst_versions.moc"
