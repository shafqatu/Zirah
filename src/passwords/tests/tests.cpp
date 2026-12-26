// Tests for Zirah Passwords' side of the keyring (PasswordsApp), against the
// real keyring daemon on a private session bus, without a screen or a login:
//
//   ninja zirah-passwords-tests zirah-keyring
//   dbus-run-session -- ./passwords/zirah-passwords-tests
//
// It starts zirah-keyring --daemon with a test HOME, opens the login keyring
// as the PAM helper would, seeds made-up items through the client library,
// and plays the keyring's prompt itself (started by the daemon with "--fd 3",
// answering from ZIRAH_TEST_ANSWERS and logging every card to
// ZIRAH_TEST_PROMPT_LOG), as src/keyring/tests does. Then: groups, search,
// the re-ask when opening, showing and copying, codes counting down and
// rolling over, editing, Recently deleted, the security check, export, import
// into a fresh keyring, CSV import and the Trash, and the clipboard clearing;
// and a program that goes away while its card is up (killed, or gone before
// the keyring read its call): the card closes, nothing is allowed for it, and
// whoever else waits on the same card gets a card of their own.
//
// Also, for snapshots against a daemon someone else started:
//   zirah-passwords-tests --seed      adds the design's made-up items (all
//                                      saved without a prompt; "Old forum"
//                                      goes to Recently deleted, which asks)
// (and, for the test itself: --ask-then-wait, --ask-then-leave, a program
// that asks to see the passwords, then waits to be killed or goes at once)
// Passwords here are made up; nothing is printed except check results.
#include "passwordsapp.h"
#include "strength.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeData>
#include <QProcess>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>

#include <cstdio>
#include <cstring>
#include <iterator>
#include <functional>
#include <sys/socket.h>
#include <sys/stat.h>

using namespace zirah::keyring;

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

// ==== the fake prompt (as src/keyring/tests/tests.cpp) =========================================
static QString popAnswer()
{
    const QString path = qEnvironmentVariable("ZIRAH_TEST_ANSWERS");
    QStringList lines = QString::fromUtf8(readAll(path)).split('\n', Qt::SkipEmptyParts);
    if (lines.isEmpty()) return QStringLiteral("cancel");
    const QString first = lines.takeFirst();
    writeAll(path, lines.join('\n').toUtf8() + (lines.isEmpty() ? "" : "\n"));
    return first;
}

static int fakePrompt(int fd)
{
    auto log = [](const QJsonObject &o) {
        QFile f(qEnvironmentVariable("ZIRAH_TEST_PROMPT_LOG"));
        if (f.open(QIODevice::Append)) f.write(QJsonDocument(o).toJson(QJsonDocument::Compact) + "\n");
    };
    auto answer = [&](const QString &line) {
        const QStringList w = line.split(' ');
        QJsonObject a{{"type", "answer"}};
        const QString cmd = w.value(0);
        if (cmd == "password") a.insert("action", "submit"), a.insert("password", w.value(1));
        else if (cmd == "create") a.insert("action", "submit"), a.insert("password", w.value(1)), a.insert("repeat", w.value(1));
        else a.insert("action", cmd);   // cancel
        const QByteArray data = QJsonDocument(a).toJson(QJsonDocument::Compact);
        ::send(fd, data.constData(), size_t(data.size()), MSG_NOSIGNAL);
    };
    // "hold": no answer, as a person who hasn't typed yet; the card is then
    // logged as {"closed": true} when the keyring takes it away
    bool holding = false;
    char buf[65536];
    for (;;) {
        const ssize_t n = ::recv(fd, buf, sizeof buf, 0);
        if (n <= 0) {
            if (holding) log({{"closed", true}});
            return 0;
        }
        const QJsonObject m = QJsonDocument::fromJson(QByteArray(buf, int(n))).object();
        if (m.value("type") == "show") {
            log(m);
            const QString a = popAnswer();
            if (a == "hold") holding = true;
            else answer(a);
        } else if (m.value("type") == "result") {
            if (m.value("done").toBool()) {
                if (holding) log({{"closed", true}});
                return 0;
            }
            log({{"error", m.value("error")}});
            answer(popAnswer());
        }
    }
}

// ==== helpers ===================================================================================
static bool waitUntil(const std::function<bool()> &cond, int ms = 15000)
{
    QElapsedTimer t;
    t.start();
    while (!cond()) {
        if (t.elapsed() > ms) return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    return true;
}

template <typename F> static void waitFor(F start)
{
    bool done = false;
    start([&done] { done = true; });
    waitUntil([&] { return done; }, 60000);
}

class Daemon
{
  public:
    Daemon(const QString &root, const QString &bin, int grace) : m_bin(bin), m_grace(grace)
    {
        home = root + "/home";
        run = root + "/run";
        QDir().mkpath(home);
        QDir().mkpath(run);
        ::chmod(QFile::encodeName(run).constData(), 0700);
        answers = root + "/answers";
        log = root + "/prompts.log";
        writeAll(answers, {});
        writeAll(log, {});
    }
    ~Daemon() { stop(); }
    QProcessEnvironment environment() const
    {
        QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
        e.insert("HOME", home);
        e.insert("XDG_RUNTIME_DIR", run);
        e.insert("ZIRAH_KEYRING_TEST", "1");
        e.insert("ZIRAH_KEYRING_KDF", "fast");
        e.insert("ZIRAH_KEYRING_GRACE_SECONDS", QString::number(m_grace));
        e.insert("ZIRAH_KEYRING_PROMPTER", QCoreApplication::applicationFilePath());
        e.insert("ZIRAH_TEST_ANSWERS", answers);
        e.insert("ZIRAH_TEST_PROMPT_LOG", log);
        e.remove("QT_QPA_PLATFORM");
        return e;
    }
    bool start(const QByteArray &loginPassword)
    {
        m_process.setProcessEnvironment(environment());
        m_process.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        m_process.start(m_bin + "/zirah-keyring", {"--daemon"});
        if (!m_process.waitForStarted(5000)) return false;
        bool up = false;
        for (int i = 0; i < 100 && !up; ++i) {
            up = QDBusConnection::sessionBus().interface()->isServiceRegistered("org.zirah.Keyring");
            if (!up) QThread::msleep(50);
        }
        if (!up) return false;
        // The login: the PAM helper hands the password over the control socket.
        QProcess helper;
        QProcessEnvironment he;
        he.insert("HOME", home);
        he.insert("XDG_RUNTIME_DIR", run);
        // A test build hands over through its stand-in for root's connection
        // (only root's hand-off may set the keyring up: src/keyring/control.h)
        he.insert("ZIRAH_KEYRING_TEST", "1");
        he.insert("ZIRAH_KEYRING_TEST_AS_ROOT", "1");
        helper.setProcessEnvironment(he);
        helper.start(m_bin + "/zirah-keyring", {"--pam-helper", "unlock"});
        helper.waitForStarted();
        helper.write(loginPassword);
        helper.closeWriteChannel();
        helper.waitForFinished(30000);
        return helper.exitCode() == 0;
    }
    void stop()
    {
        if (m_process.state() == QProcess::NotRunning) return;
        m_process.terminate();
        m_process.waitForFinished(5000);
        for (int i = 0; i < 100 && QDBusConnection::sessionBus().interface()->isServiceRegistered("org.zirah.Keyring"); ++i)
            QThread::msleep(50);
    }
    void answer(const QStringList &lines) { writeAll(answers, lines.join('\n').toUtf8() + "\n"); }
    QList<QJsonObject> prompts() const
    {
        QList<QJsonObject> out;
        for (const QByteArray &line : readAll(log).split('\n'))
            if (!line.isEmpty()) out.append(QJsonDocument::fromJson(line).object());
        return out;
    }
    QString home, run, answers, log;

  private:
    QString m_bin;
    int m_grace;
    QProcess m_process;
};

// ==== the design's made-up items ===============================================================
struct Seed
{
    const char *title, *site, *user, *password, *otp, *notes, *kind;
};
static const Seed kSeed[] = {
    {"Gitforge", "gitforge.example", "alex@example.com", "kXu4vb-qafpe7-nymcoS", "otpauth://totp/Gitforge:alex@example.com?secret=JBSWY3DPEHPK3PXP&issuer=Gitforge",
     "Recovery codes are printed and in the drawer.", "login"},
    {"Brightline Labs", "portal.brightline.example", "alex.morgan", "vemqoz-Gyrtad-4pexbu", "", "", "login"},
    {"Example Mail", "mail.example.com", "alex@example.com", "huwfa7-xobmeq-Sycnij", "KRUGS4ZANFZSAYJAORSXG5BAMNXWIZJA", "", "login"},
    {"Fieldnote Roastery", "fieldnote.example", "alex@example.com", "Riverfront-1987", "", "Order number is on the receipt", "login"},
    {"Home router", "router.local", "admin", "admin123", "", "", "login"},
    {"Library", "library.example", "0042117", "Riverfront-1987", "", "", "login"},
    {"Riverfront Council", "riverfront.example", "alexm", "Riverfront-1987", "GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ", "", "login"},
    {"Brightline VPN", "vpn.brightline.example", "alex.morgan", "dobvuh-2Kemqa-tirwex", "MFRGGZDFMZTWQ2LKNNWG23TPOBYXE43U", "", "login"},
    {"Bank of Example", "bank.example", "alex.morgan", "jyqfe3-Pomxuc-wahbiv", "ONSWG4TFORXXK3LBORSXGZLUMVZQ2LKN", "", "login"},
    {"Cloud console", "console.cloud.example", "alex@example.com", "zuqkiv-cebXo5-mylfaw", "NBSWY3DPO5XXE3DEMFZWK2LTMFWGKZLU", "", "login"},
    {"Bike lock combination", "", "", "", "", "Blue lock: 4-1-7-2. The old red one is retired.", "note"},
    {"Software licence keys", "", "", "", "", "Photo editor: ABCD-1234-EFGH (made-up example).", "note"},
    {"Spare key", "", "", "", "", "With the neighbour at number 12.", "note"},
    {"Old forum", "forum.example", "alex_m", "letmein2019", "", "", "login"},
};

static QString seed(Client &c)
{
    QString oldForum;
    for (const Seed &s : kSeed) {
        SecretChanges sc;
        if (*s.password) sc.password = QString::fromUtf8(s.password);
        if (*s.otp) sc.otpauth = QString::fromUtf8(s.otp);
        if (*s.notes) sc.notes = QString::fromUtf8(s.notes);
        QVariantMap fields{{"kind", s.kind}, {"title", s.title}, {"username", s.user}};
        if (*s.site) fields.insert("sites", QStringList{QString::fromUtf8(s.site)});
        QString id;
        waitFor([&](auto done) { c.create(fields, sc, [&, done](QString newId, Error) { id = newId; done(); }); });
        if (QString::fromUtf8(s.title) == "Old forum") oldForum = id;
    }
    return oldForum;
}

// The board's made-up passkeys, saved through the keyring's own Save sheet
// (the stand-in prompt answers it with the login password) and used once.
static int seedPasskeys(Client &c)
{
    struct Key { const char *title, *site, *user; };
    static const Key keys[] = {{"Fieldnote Roastery", "fieldnote.example", "alex@example.com"},
                               {"Harbour Bank", "harbourbank.example", "alex.morgan"},
                               {"Gitforge", "gitforge.example", "alex-dev"}};
    const QString challenge = QStringLiteral("c2VlZGVkLWZvci10aGUtcGljdHVyZXM");
    int made = 0;
    for (const Key &k : keys) {
        const QString origin = QStringLiteral("https://") + QString::fromUtf8(k.site);
        QJsonObject created;
        Error err;
        waitFor([&](auto done) {
            c.passkeyCreate({{"origin", origin}, {"rpName", k.title}, {"userName", k.user},
                             {"userId", QString::fromLatin1(QByteArray(k.user).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals))},
                             {"challenge", challenge}},
                            [&, done](QJsonObject r, Error e) { created = r; err = e; done(); });
        });
        if (!err.ok()) continue;
        ++made;
        waitFor([&](auto done) {
            c.passkeyGet({{"origin", origin}, {"challenge", challenge}, {"mediation", "conditional"}, {"picked", created.value("credentialId")}},
                         [done](QJsonObject, Error) { done(); });
        });
    }
    return made;
}

static int seedOnly()
{
    Client c;
    if (!c.isAvailable()) { std::fprintf(stderr, "no keyring on this bus\n"); return 1; }
    const QString old = seed(c);
    if (qEnvironmentVariableIsSet("ZIRAH_SEED_PASSKEYS")) std::printf("seeded %d passkeys\n", seedPasskeys(c));
    Error err;
    waitFor([&](auto done) { c.remove(old, [&, done](Error e) { err = e; done(); }); });
    std::printf("seeded %zu items%s\n", std::size(kSeed), err.ok() ? "" : " (Old forum not deleted: no grace)");
    return 0;
}

// ==== the tests ===================================================================================
static QString idOf(PasswordsApp &app, const QString &title)
{
    for (const QVariant &v : app.rows())
        if (v.toMap().value("title").toString() == title) return v.toMap().value("id").toString();
    return {};
}

static void testPure(PasswordsApp &app)
{
    CHECK_EQ(app.hostFrom("https://www.Example.com/login?x=1"), QString("www.example.com"));
    CHECK_EQ(app.hostFrom("fieldnote.example"), QString("fieldnote.example"));
    CHECK_EQ(app.hostFrom("router.local"), QString("router.local"));
    CHECK_EQ(app.hostFrom("192.168.1.1"), QString("192.168.1.1"));
    CHECK_EQ(app.hostFrom("Bank of Example"), QString());
    CHECK_EQ(app.hostFrom("v1.2"), QString());
    CHECK(app.checkSetupKey("JBSW Y3DP EHPK 3PXP").isEmpty());
    CHECK(app.checkSetupKey("otpauth://totp/X:a?secret=JBSWY3DPEHPK3PXP").isEmpty());
    CHECK(!app.checkSetupKey("otpauth://hotp/X:a?secret=JBSWY3DPEHPK3PXP").isEmpty());
    CHECK(!app.checkSetupKey("hello world 1").isEmpty());
    CHECK(!app.checkSetupKey("JBSWY3").isEmpty());
    CHECK(app.rate("kXu4vb-qafpe7-nymcoS").value("label").toString() == "Strong");
    CHECK(app.rate("admin123").value("weak").toBool() && app.rate("admin123").value("common").toBool());
    CHECK(app.rate("Password2024!").value("weak").toBool());
    CHECK(!app.rate("correct-meadow-lantern-42").value("weak").toBool());
    CHECK(app.rate("correct-meadow-lantern-42").value("words").toInt() >= 4);
    CHECK(passwords::strength("Riverfront-1987").score >= 3);
    // Export passphrases count words, not letters
    CHECK_EQ(app.ratePassphrase("correct-meadow-lantern-orbit").value("words").toInt(), 4);
    CHECK(!app.ratePassphrase("correct-meadow-lantern-orbit").value("weak").toBool());
    CHECK(app.ratePassphrase("correct-meadow-lantern").value("weak").toBool());
    CHECK(app.ratePassphrase("password123").value("weak").toBool());
    CHECK(!app.ratePassphrase("Zq8#mVt2!rLp9xKw").value("weak").toBool());
}

int main(int argc, char *argv[])
{
    for (int i = 1; i + 1 < argc; ++i)
        if (std::strcmp(argv[i], "--fd") == 0) return fakePrompt(std::atoi(argv[i + 1]));

    if (argc > 1 && std::strcmp(argv[1], "--seed") == 0) {
        QCoreApplication app(argc, argv);
        return seedOnly();
    }
    if (argc > 1 && (std::strcmp(argv[1], "--ask-then-wait") == 0 || std::strcmp(argv[1], "--ask-then-leave") == 0)) {
        QCoreApplication app(argc, argv);
        QDBusConnection bus = QDBusConnection::sessionBus();
        QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.Keyring", "/org/zirah/Keyring", "org.zirah.Keyring", "Unlock");
        m.setArguments({QStringLiteral("open"), QString()});
        bus.asyncCall(m, 600000);
        // Answered only after the bus has passed the call on (one connection's messages stay in order)
        bus.interface()->isServiceRegistered(QStringLiteral("org.zirah.Keyring"));
        if (std::strcmp(argv[1], "--ask-then-leave") == 0) return 0;
        return app.exec();
    }

    // Everything the app writes (settings, the Trash) goes to a temporary home.
    QTemporaryDir tmp;
    const QString root = tmp.path();
    // (HOME too: the Trash is the home one only for files on the home's file system)
    QDir().mkpath(root + "/apphome");
    qputenv("HOME", QFile::encodeName(root + "/apphome"));
    qputenv("XDG_CONFIG_HOME", QFile::encodeName(root + "/config"));
    qputenv("XDG_DATA_HOME", QFile::encodeName(root + "/data"));
    qputenv("QT_QPA_PLATFORM", "offscreen");
    // The app's clipboard wait, shortened for the test (only honoured with ZIRAH_KEYRING_TEST=1).
    qputenv("ZIRAH_KEYRING_TEST", "1");
    qputenv("ZIRAH_PASSWORDS_CLIPBOARD_MS", "1500");
    QGuiApplication qapp(argc, argv);
    const QString bin = QFileInfo(QCoreApplication::applicationDirPath() + "/../keyring").absoluteFilePath();
    if (qEnvironmentVariableIsEmpty("DBUS_SESSION_BUS_ADDRESS") || !QFileInfo::exists(bin + "/zirah-keyring")) {
        std::printf("run under dbus-run-session with zirah-keyring built (%s)\n", qPrintable(bin));
        return 2;
    }
    if (QDBusConnection::sessionBus().interface()->isServiceRegistered("org.zirah.Keyring")) {
        std::printf("a keyring already runs on this bus (use dbus-run-session)\n");
        return 2;
    }

    // ---- a keyring with the design's items ----------------------------------------------------
    // 45 s of grace instead of 5 min: long enough for the steps, short enough to see it end.
    auto a = std::make_unique<Daemon>(root + "/a", bin, 45);
    CHECK(a->start("login-pw"));
    Client seeder;
    const QString oldForum = seed(seeder);
    CHECK(!oldForum.isEmpty());
    CHECK(a->prompts().isEmpty());   // saving never asks

    // A code with a 5-second period, to see it roll over
    {
        SecretChanges sc;
        sc.otpauth = QStringLiteral("otpauth://totp/Ticker:alex?secret=GEZDGNBVGY3TQOJQ&period=5");
        waitFor([&](auto done) { seeder.create({{"kind", "code"}, {"title", "Ticker"}}, sc, [done](QString, Error) { done(); }); });
    }

    // ---- opening: the re-ask, from the keyring's own prompt ----------------------------------------
    a->answer({"password wrong-pw", "password login-pw"});
    PasswordsApp::setStart({});
    PasswordsApp &app = *PasswordsApp::instance();
    testPure(app);
    CHECK(waitUntil([&] { return app.unlocked() && app.listed(); }));
    CHECK(app.available() && app.keyringOpen());
    CHECK(app.graceSeconds() > 35 && app.graceSeconds() <= 45);
    {
        const QList<QJsonObject> p = a->prompts();
        CHECK(p.size() == 2);
        CHECK(p.value(0).value("kind").toString() == "reask");
        CHECK(p.value(0).value("title").toString().contains("wants to show your passwords"));
        CHECK(p.value(1).value("error").toString().contains("isn’t the password"));
    }
    const qsizetype afterOpen = a->prompts().size();

    // ---- groups and counts ------------------------------------------------------------------------------
    CHECK(waitUntil([&] { return app.counts().value("all").toInt() == 15; }));
    CHECK_EQ(app.counts().value("codes").toInt(), 7);
    CHECK_EQ(app.counts().value("notes").toInt(), 3);
    CHECK_EQ(app.counts().value("deleted").toInt(), 0);
    CHECK_EQ(app.counts().value("wifi").toInt(), 0);
    CHECK_EQ(app.rows().size(), qsizetype(15));   // the design's 14 and Ticker
    CHECK_EQ(app.rows().value(0).toMap().value("title").toString(), QString("Bank of Example"));   // by title
    CHECK(!app.selectedId().isEmpty());   // the first one is picked
    CHECK(app.detail().value("id").toString() == app.selectedId());

    // ---- search -------------------------------------------------------------------------------------------
    app.setSearch("brightline");
    CHECK(waitUntil([&] { return app.rows().size() == 2; }));
    app.setSearch("alex.morgan");   // user names too
    CHECK(waitUntil([&] { return app.rows().size() == 3; }));
    app.setSearch({});
    CHECK(waitUntil([&] { return app.rows().size() == 15; }));

    // ---- the selected one: notes are shown while open; the password only on Show ------------------------
    const QString gitforge = idOf(app, "Gitforge");
    app.select(gitforge);
    CHECK(waitUntil([&] { return app.notesLoaded(); }));
    CHECK_EQ(app.notes(), QString("Recovery codes are printed and in the drawer."));
    CHECK(app.revealed().isEmpty());
    CHECK(app.detail().value("line").toString().startsWith("Last changed "));
    CHECK_EQ(app.detail().value("note").toMap().value("title").toString(), QString("Strong, and used only here"));
    CHECK(app.detail().value("buttons").toList().size() == 2);   // Edit, Fill in Firefox…
    // The code for the selected item
    CHECK(waitUntil([&] { return app.codes().contains(gitforge); }));
    const QString code = app.codes().value(gitforge).toMap().value("code").toString();
    CHECK(QRegularExpression("^\\d{3} \\d{3}$").match(code).hasMatch());
    app.reveal(true);
    CHECK(waitUntil([&] { return !app.revealed().isEmpty(); }));
    CHECK_EQ(app.revealed(), QString("kXu4vb-qafpe7-nymcoS"));
    CHECK_EQ(a->prompts().size(), afterOpen);   // within the 5 minutes: no prompt
    app.select(idOf(app, "Library"));
    CHECK(app.revealed().isEmpty() && app.notes().isEmpty());   // belongs to the one that was selected

    // ---- copying: on the clipboard, marked secret, gone after the wait unless replaced --------------------
    QClipboard *clip = QGuiApplication::clipboard();
    app.copyPassword(gitforge);
    CHECK(waitUntil([&] { return clip->text() == "kXu4vb-qafpe7-nymcoS"; }));
    CHECK(clip->mimeData() && clip->mimeData()->data("x-kde-passwordManagerHint") == "secret");
    CHECK(waitUntil([&] { return clip->text().isEmpty(); }, 4000));
    app.copyPassword(gitforge);
    CHECK(waitUntil([&] { return clip->text() == "kXu4vb-qafpe7-nymcoS"; }));
    clip->setText("something the person copied since");
    QThread::msleep(1700);
    QCoreApplication::processEvents();
    CHECK_EQ(clip->text(), QString("something the person copied since"));   // not ours anymore: left alone
    app.copyCode(gitforge);
    CHECK(waitUntil([&] { return QRegularExpression("^\\d{6}$").match(clip->text()).hasMatch(); }));
    app.copyText("alex@example.com", "User name");
    CHECK(waitUntil([&] { return clip->text() == "alex@example.com"; }));
    CHECK(!clip->mimeData()->hasFormat("x-kde-passwordManagerHint"));

    // ---- Codes: every code in the list, counting down and rolling over ------------------------------------
    app.setGroup("codes");
    CHECK(waitUntil([&] { return app.listed() && app.rows().size() == 7; }));
    CHECK(waitUntil([&] { return app.codes().size() == 7; }));
    const QString ticker = idOf(app, "Ticker");
    {
        const QVariantMap t0 = app.codes().value(ticker).toMap();
        CHECK_EQ(t0.value("period").toInt(), 5);
        const int left = t0.value("secondsLeft").toInt();
        CHECK(left >= 0 && left <= 5);
        const QString first = t0.value("code").toString();
        // Counting down, then a new code (a repeat is a one-in-a-million chance)
        CHECK(waitUntil([&] { return app.codes().value(ticker).toMap().value("secondsLeft").toInt() < left; }, 3000) || left == 0);
        CHECK(waitUntil([&] { return app.codes().value(ticker).toMap().value("code").toString() != first; }, 8000));
    }
    CHECK_EQ(app.detail().value("kind").toString(), QString("login"));   // Bank of Example comes first

    // ---- Security: from the on-device check ------------------------------------------------------------------
    app.setGroup("security");
    CHECK(waitUntil([&] { return app.listed() && app.rows().size() == 5; }));   // 3 reused; Home router and Old forum weak
    {
        QStringList subs;
        for (const QVariant &r : app.rows()) subs << r.toMap().value("title").toString() + ": " + r.toMap().value("sub").toString();
        CHECK(subs.contains("Riverfront Council: Reused on 3 websites"));
        CHECK(subs.contains("Home router: Weak password"));
        app.select(idOf(app, "Riverfront Council"));
        CHECK(waitUntil([&] { return app.detail().value("note").toMap().value("title").toString().startsWith("Also used for"); }));
        const QString title = app.detail().value("note").toMap().value("title").toString();
        CHECK(title.contains("Library") && title.contains("Fieldnote Roastery"));
        CHECK_EQ(app.detail().value("note").toMap().value("tone").toString(), QString("warn"));
        CHECK_EQ(app.detail().value("note").toMap().value("actions").toList().size(), qsizetype(2));
        CHECK(app.detail().value("foot").toString().contains("never asks a breach service"));
    }

    // ---- Wi-Fi: honestly empty ------------------------------------------------------------------------------------
    app.setGroup("wifi");
    CHECK(waitUntil([&] { return app.listed(); }));
    CHECK(app.rows().isEmpty() && app.detail().isEmpty());

    // ---- making and editing ------------------------------------------------------------------------------------------
    app.setGroup("all");
    CHECK(waitUntil([&] { return app.listed() && app.rows().size() == 15; }));
    {
        QSignalSpy generated(&app, &PasswordsApp::generated);
        app.generate();
        CHECK(waitUntil([&] { return generated.size() == 1; }));
        const QString made = generated.value(0).value(0).toString();
        CHECK(QRegularExpression("^\\w{6}-\\w{6}-\\w{6}$").match(made).hasMatch());
        CHECK(app.rate(made).value("label").toString() == "Strong");

        QSignalSpy finished(&app, &PasswordsApp::finished);
        app.save({}, {{"kind", "login"}, {"title", "shop.example"}, {"sites", QStringList{"shop.example"}}, {"username", "alex@example.com"}},
                 {{"password", made}, {"notes", ""}, {"otpauth", "JBSW Y3DP EHPK 3PXP"}});
        CHECK(waitUntil([&] { return finished.size() == 1; }));
        CHECK(finished.value(0).value(1).toBool());
        const QString newId = finished.value(0).value(3).toMap().value("id").toString();
        CHECK(waitUntil([&] { return app.selectedId() == newId; }));   // the new one is picked
        CHECK(app.detail().value("hasCode").toBool());
        CHECK_EQ(a->prompts().size(), afterOpen);
    }
    {
        // Edit: secrets load for the sheet; only what's given changes.
        QSignalSpy loaded(&app, &PasswordsApp::secretsLoaded);
        app.loadSecrets(gitforge);
        CHECK(waitUntil([&] { return loaded.size() == 1; }));
        CHECK_EQ(loaded.value(0).value(1).toMap().value("password").toString(), QString("kXu4vb-qafpe7-nymcoS"));
        QSignalSpy finished(&app, &PasswordsApp::finished);
        app.save(gitforge, {{"title", "Gitforge (work)"}}, {{"notes", "Codes are in the drawer."}});
        CHECK(waitUntil([&] { return finished.size() == 1 && finished.value(0).value(1).toBool(); }));
        CHECK(waitUntil([&] { return !idOf(app, "Gitforge (work)").isEmpty(); }));
        app.select(gitforge);
        CHECK(waitUntil([&] { return app.notes() == "Codes are in the drawer."; }));
        app.reveal(true);
        CHECK(waitUntil([&] { return app.revealed() == "kXu4vb-qafpe7-nymcoS"; }));   // the password stayed
        // A bad setup key is refused by the keyring too
        finished.clear();
        app.save(gitforge, {}, {{"otpauth", "not-a-key-1!"}});
        CHECK(waitUntil([&] { return finished.size() == 1; }));
        CHECK(!finished.value(0).value(1).toBool());
    }

    // ---- Recently deleted: delete, recover, delete for good -----------------------------------------------------------
    {
        const QString library = idOf(app, "Library");
        QSignalSpy finished(&app, &PasswordsApp::finished);
        app.remove(oldForum);
        CHECK(waitUntil([&] { return finished.size() == 1 && app.counts().value("deleted").toInt() == 1; }));
        app.setGroup("deleted");
        CHECK(waitUntil([&] { return app.listed() && app.rows().size() == 1; }));
        CHECK(app.rows().value(0).toMap().value("sub").toString() == "Deleted today");
        CHECK(app.detail().value("line").toString().contains("removed for good on"));
        CHECK(app.detail().value("deleted").toBool());
        CHECK_EQ(app.detail().value("buttons").toList().value(0).toMap().value("id").toString(), QString("recover"));
        app.restore(oldForum);
        CHECK(waitUntil([&] { return app.rows().isEmpty() && app.counts().value("deleted").toInt() == 0; }));
        app.remove(library);
        CHECK(waitUntil([&] { return app.rows().size() == 1; }));
        app.purge(library);
        CHECK(waitUntil([&] { return app.rows().isEmpty() && app.counts().value("all").toInt() == 15; }));
        app.setGroup("all");
        CHECK(waitUntil([&] { return app.listed() && idOf(app, "Library").isEmpty() && !idOf(app, "Old forum").isEmpty(); }));
    }
    CHECK_EQ(a->prompts().size(), afterOpen);   // all of it within the 5 minutes

    // ---- export ---------------------------------------------------------------------------------------------------------
    const QString exported = root + "/Passwords test.zirahpasswords";
    int exportedItems = 0;
    {
        QSignalSpy finished(&app, &PasswordsApp::finished);
        app.exportTo(exported, "correct-meadow-lantern-42");
        CHECK(waitUntil([&] { return finished.size() == 1; }, 60000));
        CHECK(finished.value(0).value(1).toBool());
        exportedItems = finished.value(0).value(3).toMap().value("items").toInt();
        CHECK_EQ(exportedItems, 15);   // not Recently deleted (empty now)
        CHECK(QFileInfo(exported).size() > 0 && !QFileInfo::exists(exported + ".part"));
        const QByteArray bytes = readAll(exported);
        CHECK(bytes.contains("zirah-keyring-export") && !bytes.contains("kXu4vb") && !bytes.contains("Gitforge"));
    }

    // ---- the 5 minutes end: everything secret goes, and copying asks again ---------------------------------------------
    app.select(gitforge);
    app.reveal(true);
    CHECK(waitUntil([&] { return !app.revealed().isEmpty() && !app.codes().isEmpty() && app.notesLoaded(); }));
    CHECK(waitUntil([&] { return !app.unlocked(); }, 50000));
    CHECK(app.revealed().isEmpty() && app.notes().isEmpty() && app.codes().isEmpty() && app.rows().isEmpty() && app.detail().isEmpty());
    {
        a->answer({"password login-pw"});
        const qsizetype before = a->prompts().size();
        app.copyPassword(gitforge);
        CHECK(waitUntil([&] { return clip->text() == "kXu4vb-qafpe7-nymcoS"; }));
        CHECK_EQ(a->prompts().size(), before + 1);
        CHECK(a->prompts().constLast().value("title").toString().contains("wants to copy your password for gitforge.example"));
        CHECK(waitUntil([&] { return app.unlocked() && app.listed(); }));   // that gave Passwords its time again
    }
    // Lock now
    app.lock();
    CHECK(waitUntil([&] { return !app.unlocked(); }));
    CHECK(app.rows().isEmpty());
    {
        // Cancelling the prompt leaves it locked
        a->answer({"cancel"});
        app.unlock();
        CHECK(waitUntil([&] { return !app.asking(); }));
        CHECK(!app.unlocked());
    }

    // ---- a program that goes away while its card is up: the card goes too, refused ------------------------------------
    {
        auto count = [&](const char *key, qsizetype from) {
            int n = 0;
            const QList<QJsonObject> p = a->prompts();
            for (qsizetype i = from; i < p.size(); ++i) n += p.at(i).contains(QLatin1String(key));
            return n;
        };
        // Killed while its card shows
        a->answer({"hold"});
        qsizetype before = a->prompts().size();
        QProcess asker;
        asker.setProcessChannelMode(QProcess::ForwardedChannels);
        asker.start(QCoreApplication::applicationFilePath(), {"--ask-then-wait"});
        CHECK(asker.waitForStarted(5000));
        CHECK(waitUntil([&] { return count("title", before) == 1; }));
        CHECK(a->prompts().value(before).value("title").toString().contains("wants to show your passwords"));
        asker.kill();
        asker.waitForFinished(5000);
        // (not after the prompt's three minutes: at once)
        CHECK(waitUntil([&] { return count("closed", before) == 1; }, 10000));
        CHECK(!app.unlocked());

        // Gone before the keyring read its call: a card, if one showed at all, goes as well
        a->answer({"hold"});
        before = a->prompts().size();
        asker.start(QCoreApplication::applicationFilePath(), {"--ask-then-leave"});
        CHECK(asker.waitForFinished(10000));
        waitUntil([] { return false; }, 2000);
        CHECK(waitUntil([&] { return count("closed", before) == count("title", before); }, 10000));
        // Nothing is left in the way, and nothing was allowed for it: Passwords asks again
        a->answer({"password login-pw"});
        before = a->prompts().size();
        app.unlock();
        CHECK(waitUntil([&] { return app.unlocked() && app.listed(); }));
        CHECK_EQ(count("title", before), 1);

        // The whole keyring locked, and two waiting on its one card: the one
        // it is for goes, and the other is asked on a card of its own
        seeder.lockAll();
        CHECK(waitUntil([&] { return !app.keyringOpen(); }));
        a->answer({"hold", "password login-pw"});
        before = a->prompts().size();
        asker.start(QCoreApplication::applicationFilePath(), {"--ask-then-wait"});
        CHECK(asker.waitForStarted(5000));
        CHECK(waitUntil([&] { return count("title", before) == 1; }));
        bool answered = false, allowed = false;
        seeder.unlock(QStringLiteral("open"), {}, [&](bool ok, Error) { answered = true; allowed = ok; });
        // (handled by the keyring once it has answered this, from the same connection)
        QDBusConnection::sessionBus().call(QDBusMessage::createMethodCall("org.zirah.Keyring", "/org/zirah/Keyring",
                                                                          "org.zirah.Keyring", "GetStatus"));
        CHECK_EQ(count("title", before), 1);
        asker.kill();
        asker.waitForFinished(5000);
        CHECK(waitUntil([&] { return answered; }));
        CHECK(allowed);
        CHECK_EQ(count("closed", before), 1);
        CHECK_EQ(count("title", before), 2);
        CHECK(waitUntil([&] { return app.keyringOpen(); }));
    }

    // ---- a new install: import into a fresh keyring ----------------------------------------------------------------
    a->stop();
    auto b = std::make_unique<Daemon>(root + "/b", bin, 120);
    CHECK(b->start("other-pw"));
    app.refresh();
    CHECK(waitUntil([&] { return app.ready() && !app.unlocked(); }));
    b->answer({"password other-pw"});
    app.unlock();
    CHECK(waitUntil([&] { return app.unlocked() && app.listed(); }));
    CHECK(waitUntil([&] { return app.counts().value("all").toInt() == 0 && app.rows().isEmpty(); }));
    {
        QSignalSpy finished(&app, &PasswordsApp::finished);
        app.importFrom(exported, "wrong-meadow");
        CHECK(waitUntil([&] { return finished.size() == 1; }, 60000));
        CHECK(!finished.value(0).value(1).toBool());
        CHECK(finished.value(0).value(2).toString().contains("passphrase"));
        app.importFrom(exported, "correct-meadow-lantern-42");
        CHECK(waitUntil([&] { return finished.size() == 2; }, 60000));
        CHECK(finished.value(1).value(1).toBool());
        CHECK_EQ(finished.value(1).value(3).toMap().value("added").toInt(), exportedItems);
        CHECK(waitUntil([&] { return app.rows().size() == exportedItems; }));
        const QString moved = idOf(app, "Gitforge (work)");
        app.select(moved);
        app.reveal(true);
        CHECK(waitUntil([&] { return app.revealed() == "kXu4vb-qafpe7-nymcoS"; }));
        CHECK(waitUntil([&] { return app.notes() == "Codes are in the drawer."; }));
        // Importing again lists nothing twice
        app.importFrom(exported, "correct-meadow-lantern-42");
        CHECK(waitUntil([&] { return finished.size() == 3; }, 60000));
        CHECK_EQ(finished.value(2).value(3).toMap().value("added").toInt(), 0);
    }

    // ---- CSV from another browser, then to the Trash ------------------------------------------------------------
    {
        const QString csv = root + "/Chrome Passwords.csv";
        writeAll(csv, "name,url,username,password,note\n"
                      "forum.example,https://forum.example/login,alex_m,letmein2019,\n"
                      "Recipes,https://recipes.example/,alex@example.com,tomato-Basil-9-oven,\n"
                      "Plants,https://plants.example/,alex@example.com,fern-Moss-4-lichen,\n");
        QSignalSpy finished(&app, &PasswordsApp::finished);
        app.importCsv(csv);
        CHECK(waitUntil([&] { return finished.size() == 1; }, 30000));
        CHECK(finished.value(0).value(1).toBool());
        const QVariantMap r = finished.value(0).value(3).toMap();
        CHECK_EQ(r.value("layout").toString(), QString("chrome"));
        CHECK_EQ(r.value("added").toInt(), 2);     // forum.example's was already there
        CHECK_EQ(r.value("skipped").toInt(), 1);
        CHECK(finished.value(0).value(2).toString().contains("Chrome"));
        CHECK(app.moveToTrash(csv).isEmpty());
        CHECK(!QFileInfo::exists(csv));
        CHECK(QFileInfo::exists(root + "/data/Trash/files/Chrome Passwords.csv"));
        CHECK(waitUntil([&] { return app.rows().size() == exportedItems + 2; }));
    }

    // ---- other programs' passwords, counted for the export sheet (paths only) ----------------------------------------
    {
        QSignalSpy counted(&app, &PasswordsApp::appSecretsChanged);
        app.countAppSecrets();
        CHECK(waitUntil([&] { return app.appSecrets() >= 0; }, 5000));
    }

    b->stop();
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
