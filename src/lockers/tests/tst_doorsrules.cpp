// The doors in a Linux box's walls (doorsrules.h): what may go out, which
// return port a sign-in names, which kinds of link box apps may take and
// which box a link coming back goes to. The links are shaped like the real
// sign-ins of the apps people put in boxes (OAuth with a localhost return
// address, an app's own kind of link), with made-up names.
//
//   make tests APP=doorsrules
#include "doorsrules.h"

#include <QTemporaryDir>
#include <QTest>

using namespace lockers::doors;

class DoorsRulesTest : public QObject
{
    Q_OBJECT

    static void write(const QString &path, const QByteArray &text)
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(text);
    }

  private slots:
    void webLinksOnly()
    {
        QVERIFY(checkLinkOut("https://docs.tally.example/start").ok);
        QVERIFY(checkLinkOut("http://example.org").ok);
        QVERIFY(checkLinkOut("HTTPS://Example.ORG/a").ok);
        QCOMPARE(checkLinkOut("HTTPS://Example.ORG/a").host, QStringLiteral("example.org"));
        for (const char *bad : {"file:///etc/passwd", "file:///home/river/.ssh/id_ed25519", "mailto:river@example.org",
                                "zirah-whiteboard://open", "smb://nas/share", "javascript:alert(1)", "data:text/html,hi",
                                "ftp://example.org/x", "quillmate://auth", "/home/river/notes.txt", "", "https://",
                                "https:///nohost", "https://exa mple.org/", "https://example.org/\nx"})
            QVERIFY2(!checkLinkOut(QString::fromUtf8(bad)).ok, bad);
        QVERIFY(!checkLinkOut(QString(kMaxUrl + 1, u'a').prepend("https://example.org/?")).ok);
    }
    void neverThisComputer()
    {
        for (const char *bad : {"http://localhost:631/admin", "http://127.0.0.1/", "http://127.9.9.9:8080/", "http://[::1]:3000/",
                                "http://foo.localhost/", "http://LOCALHOST./", "http://0.0.0.0:80/", "http://[::]/",
                                "http://[::ffff:127.0.0.1]/", "http://2130706433/", "http://127.1/", "http://0x7f.0.0.1/",
                                "http://0177.0.0.1/", "http://0/"})
            QVERIFY2(!checkLinkOut(QString::fromUtf8(bad)).ok, bad);
        // A host that ends in a number but isn't an address is no link at all (browsers refuse it too)
        QVERIFY(!checkLinkOut("http://example.999999999999/").ok);
        QVERIFY(checkLinkOut("http://192.168.1.10/").ok);
        QVERIFY(checkLinkOut("http://10.0.2.2:8000/sign-in").ok);
        QVERIFY(checkLinkOut("http://localhost.example.org/").ok);
        QVERIFY(isThisComputer("localhost"));
        QVERIFY(isThisComputer("[::1]"));
        QVERIFY(!isThisComputer("example.org"));
        // Its own addresses on the network and its name, as zirah-box-doors passes them
        const QStringList own{"192.168.1.20", "fe80::1c2:3ff:fe04:5", "zirah-pc", "zirah-pc.local"};
        QVERIFY(isThisComputer("192.168.1.20", own));
        QVERIFY(isThisComputer("[fe80::1c2:3ff:fe04:5]", own));
        QVERIFY(isThisComputer("Zirah-PC", own));
        QVERIFY(isThisComputer("zirah-pc.local.", own));
        QVERIFY(isThisComputer("3232235796", own));   // 192.168.1.20 as one number
        QVERIFY(!isThisComputer("192.168.1.21", own));
        QVERIFY(!checkLinkOut("http://192.168.1.20:8384/", own).ok);
        QVERIFY(checkLinkOut("http://192.168.1.21:8384/", own).ok);
    }
    void returnPort()
    {
        // A command line's sign-in (as tally's, and Codex's): the return address on localhost
        const LinkOut a = checkLinkOut("https://login.tally.example/authorize?client_id=tally-cli&"
                                       "redirect_uri=http%3A%2F%2Flocalhost%3A53682%2Fcallback&state=7f3a");
        QVERIFY(a.ok);
        QVERIFY(a.signIn);
        QCOMPARE(a.port.host, QStringLiteral("localhost"));
        QCOMPARE(a.port.port, 53682);
        QCOMPARE(a.state, QStringLiteral("7f3a"));
        const LinkOut b = checkLinkOut("https://auth.example/oauth?redirect_uri=http://127.0.0.1:1455/auth/callback&response_type=code");
        QCOMPARE(b.port.host, QStringLiteral("127.0.0.1"));
        QCOMPARE(b.port.port, 1455);
        const LinkOut c = checkLinkOut("https://auth.example/oauth#redirect_uri=http%3A%2F%2F%5B%3A%3A1%5D%3A40000%2F");
        QCOMPARE(c.port.host, QStringLiteral("::1"));
        QCOMPARE(c.port.port, 40000);
        // Not a return port: a low port, https, another address, no port, a page of the computer's own
        for (const char *none : {"https://a.example/?redirect_uri=http://localhost:80/cb", "https://a.example/?redirect_uri=https://localhost:5000/",
                                 "https://a.example/?redirect_uri=http://127.0.0.2:5000/", "https://a.example/?redirect_uri=http://localhost/",
                                 "https://a.example/?next=http://192.168.1.1:8080/", "https://a.example/?redirect_uri=http://localhost:70000/",
                                 // only a return-address parameter names one: not any value in the link
                                 "https://a.example/?a=http://localhost:40000/", "https://a.example/?client_id=http://localhost:40000/",
                                 "https://a.example/#next=http://127.0.0.1:40000/"})
            QVERIFY2(checkLinkOut(QString::fromUtf8(none)).port.port == 0, none);
        // A plain page is no sign-in
        QVERIFY(!checkLinkOut("https://docs.tally.example/start?page=2").signIn);
        QVERIFY(checkLinkOut("https://id.example/authorize?client_id=x").signIn);
    }
    void schemesNamed()
    {
        // An app's own kind of link as where to come back (as Quillmate's, and Kiro's and Claude's)
        const LinkOut a = checkLinkOut("https://accounts.quillmate.example/login?return_to=quillmate%3A%2F%2Fauth%2Fdone");
        QVERIFY(a.ok);
        QCOMPARE(a.schemes, QStringList{"quillmate"});
        QVERIFY(a.signIn);
        QCOMPARE(a.port.port, 0);
        // The system's kinds are never a box's
        QVERIFY(checkLinkOut("https://a.example/?redirect_uri=mailto:x@example.org").schemes.isEmpty());
        QVERIFY(checkLinkOut("https://a.example/?redirect_uri=zirah-whiteboard://x").schemes.isEmpty());
        // …and nothing but a return-address parameter names one
        QVERIFY(checkLinkOut("https://a.example/?x=quillmate://auth/done").schemes.isEmpty());
        QVERIFY(checkLinkOut("https://a.example/?x=quillmate://auth/done&redirect_uri=https://a.example/cb").schemes.isEmpty());
    }
    void boxSchemes()
    {
        for (const char *ok : {"quillmate", "tally", "kiro", "claude", "vscode", "obsidian", "zoommtg", "steam", "magnet", "x-quill.app+1"})
            QVERIFY2(boxScheme(QString::fromLatin1(ok)), ok);
        for (const char *no : {"http", "https", "file", "mailto", "ssh", "smb", "tel", "zirah", "zirah-whiteboard", "x-zirah-help",
                               "ferrix-store", "javascript", "about", "web+coffee", "otpauth", "apt", "flatpak", "", "1abc", "Quillmate",
                               "a b", "abc/def"})
            QVERIFY2(!boxScheme(QString::fromLatin1(no)), no);
        QVERIFY(boxScheme(QString(64, u'q')));
        QVERIFY(!boxScheme(QString(65, u'q')));
    }
    void documentTypesKept()
    {
        QStringList s;
        QCOMPARE(documentTypes("text/markdown;x-scheme-handler/quillmate;x-scheme-handler/https;text/plain;", &s),
                 QStringLiteral("text/markdown;text/plain;"));
        QCOMPARE(s, QStringList{"quillmate"});
        s.clear();
        QCOMPARE(documentTypes("x-scheme-handler/http;x-scheme-handler/https;x-scheme-handler/mailto", &s), QString());
        QVERIFY(s.isEmpty());
        QCOMPARE(documentTypes("X-Scheme-Handler/Kiro;x-scheme-handler/kiro;", &s), QString());
        QCOMPARE(s, QStringList{"kiro"});
    }
    void whichBox()
    {
        const qint64 now = 1'766'480'000'000;
        const QList<SchemeApp> apps{{"quillmate", "debian-apps", "a", "Quillmate", ""}, {"quillmate", "Work", "b", "Quillmate", ""},
                                    {"tally", "Work", "c", "Tally", ""}};
        const QSet<QString> open{"debian-apps", "Work"};
        QStringList ask;
        auto sent = [](const QString &box, qint64 at, const QString &state) { return Recent{box, at, {"quillmate"}, {state}, true}; };
        // The only box with an app for it
        QCOMPARE(chooseBox("tally", "", apps, {}, open, now, &ask), QStringLiteral("Work"));
        // Two have it and neither asked: ask the person
        QCOMPARE(chooseBox("quillmate", "s1", apps, {}, open, now, &ask), QString());
        QCOMPARE(ask, (QStringList{"debian-apps", "Work"}));
        // The one that sent this state in a sign-in, minutes ago
        QCOMPARE(chooseBox("quillmate", "s1", apps, {sent("debian-apps", now - 60000, "s1")}, open, now, &ask), QStringLiteral("debian-apps"));
        // …not eleven minutes ago
        QCOMPARE(chooseBox("quillmate", "s1", apps, {sent("debian-apps", now - 11 * 60000, "s1")}, open, now, &ask), QString());
        // Naming the kind of link isn't enough: any box can name any kind in a link of its own
        QCOMPARE(chooseBox("quillmate", "s1", apps, {sent("Work", now - 1000, "other")}, open, now, &ask), QString());
        QCOMPARE(chooseBox("quillmate", "", apps, {sent("Work", now - 1000, "")}, open, now, &ask), QString());
        QCOMPARE(ask, (QStringList{"debian-apps", "Work"}));
        // Both sent the same state (one copied what it could guess): the person chooses
        QCOMPARE(chooseBox("quillmate", "s1", apps, {sent("Work", now - 1000, "s1"), sent("debian-apps", now - 2000, "s1")}, open, now, &ask),
                 QString());
        // A box that asked but has no app for it can't take it; a shut door neither
        QCOMPARE(chooseBox("tally", "", apps, {{"debian-apps", now - 1000, {"tally"}, {}, true}}, open, now, &ask), QStringLiteral("Work"));
        QCOMPARE(chooseBox("tally", "", apps, {}, {"debian-apps"}, now, &ask), QString());
        QVERIFY(ask.isEmpty());
        QCOMPARE(chooseBox("nothing", "", apps, {}, open, now, &ask), QString());
        QVERIFY(ask.isEmpty());
    }
    void execs()
    {
        const QString url = "quillmate://auth/done?code=a b&state=\"x\"";
        // (Podman's names have no spaces: the Debian apps box is debian-apps)
        QCOMPARE(execWithUrl("zirah-box run debian-apps /usr/bin/quillmate --no-sandbox %U", "debian-apps", url),
                 (QStringList{"/usr/bin/zirah-box", "run", "debian-apps", "/usr/bin/quillmate", "--no-sandbox", url}));
        QCOMPARE(execWithUrl("zirah-box run Work /opt/Tally\\sDesktop/tally %u", "Work", url),
                 (QStringList{"/usr/bin/zirah-box", "run", "Work", "/opt/Tally", "Desktop/tally", url}));
        QCOMPARE(execWithUrl("zirah-box run Work \"/opt/Tally Desktop/tally\" --open-url=%u %i %c", "Work", url),
                 (QStringList{"/usr/bin/zirah-box", "run", "Work", "/opt/Tally Desktop/tally", "--open-url=" + url}));
        QCOMPARE(execWithUrl("zirah-box run Work tally", "Work", url), (QStringList{"/usr/bin/zirah-box", "run", "Work", "tally", url}));
        QCOMPARE(execWithUrl("zirah-box run Work tally 100%% %u", "Work", url), (QStringList{"/usr/bin/zirah-box", "run", "Work", "tally", "100%", url}));
        // Another box's, or not through zirah-box at all
        QVERIFY(execWithUrl("zirah-box run Work tally %u", "debian-apps", url).isEmpty());
        QVERIFY(execWithUrl("/bin/sh -c tally %u", "Work", url).isEmpty());
        QVERIFY(execWithUrl("zirah-box enter Work", "Work", url).isEmpty());
        QVERIFY(execWithUrl("zirah-box run Work \"tally", "Work", url).isEmpty());
    }
    void shown()
    {
        QCOMPARE(shownLink("quillmate://auth/done?code=s3cr3t&state=x"), QStringLiteral("quillmate://auth/done?code=•••••••"));
        QCOMPARE(shownLink("kiro://kiro.kiroAgent/authenticate-success?token=abc"),
                 QStringLiteral("kiro://kiro.kiroagent/authenticate-success?token=•••••••"));
        QCOMPARE(shownLink("tally://x/y/a.b.c"), QStringLiteral("tally://x/•••"));
        QVERIFY(!shownLink("quillmate://auth#access_token=s3cr3t").contains("s3cr3t"));
    }
    void router()
    {
        QTemporaryDir dir, host;
        write(dir.filePath("zirah-box-debian-apps-quillmate.desktop"),
              "[Desktop Entry]\nType=Application\nName=Quillmate\nExec=zirah-box run debian-apps quillmate %U\n"
              "MimeType=text/markdown;\nX-Zirah-Box=debian-apps\nX-Zirah-Box-Schemes=quillmate;\n");
        write(dir.filePath("zirah-box-Work-tally.desktop"),
              "[Desktop Entry]\nType=Application\nName=Tally\nExec=zirah-box run Work tally %u\nX-Zirah-Box=Work\nX-Zirah-Box-Schemes=tally;https;\n");
        // The computer's own app for one kind: that kind stays the computer's
        write(host.filePath("org.example.Tally.desktop"), "[Desktop Entry]\nType=Application\nName=Tally\nMimeType=x-scheme-handler/tally;\n");
        const QList<SchemeApp> apps = schemeApps(dir.path());
        QCOMPARE(apps.size(), 2);
        QVERIFY(apps[0].box != apps[1].box);
        for (const SchemeApp &a : apps) QCOMPARE(a.scheme, a.box == QLatin1String("Work") ? QStringLiteral("tally") : QStringLiteral("quillmate"));
        QTemporaryDir cfg;
        const QString list = cfg.filePath("mimeapps.list");
        QCOMPARE(updateRouter(dir.path(), {host.path()}, "/usr/libexec/zirah/zirah-box-doors", list), QStringList{"quillmate"});
        {
            // …and the browser finds it (GIO reads the list, not the entry's MimeType)
            QFile l(list);
            QVERIFY(l.open(QIODevice::ReadOnly));
            QCOMPARE(l.readAll(), QByteArray("[Added Associations]\nx-scheme-handler/quillmate=org.zirah.BoxLinks.desktop;\n"));
        }
        QFile f(dir.filePath(kRouterId + ".desktop"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray entry = f.readAll();
        QVERIFY(entry.contains("MimeType=x-scheme-handler/quillmate;\n"));
        QVERIFY(entry.contains("Exec=/usr/libexec/zirah/zirah-box-doors link %u\n"));
        QVERIFY(!entry.contains("tally"));
        QVERIFY(!entry.contains("https"));
        // The router isn't a box app, and doesn't count as the computer's own
        QCOMPARE(schemeApps(dir.path()).size(), 2);
        QVERIFY(!hostSchemes({dir.path()}).contains("quillmate"));
        // No box apps with kinds of link: no router
        QFile::remove(dir.filePath("zirah-box-debian-apps-quillmate.desktop"));
        QVERIFY(updateRouter(dir.path(), {host.path()}, "/usr/libexec/zirah/zirah-box-doors", list).isEmpty());
        QVERIFY(!QFile::exists(dir.filePath(kRouterId + ".desktop")));
        QFile l(list);
        QVERIFY(l.open(QIODevice::ReadOnly));
        QVERIFY(!l.readAll().contains("quillmate"));
    }
    // The person's own mimeapps.list: only the router's lines change, and their defaults stay theirs
    void routerList()
    {
        const QByteArray mine = "[Default Applications]\ntext/html=firefox-esr.desktop\nx-scheme-handler/tally=org.example.Tally.desktop\n\n"
                                "[Added Associations]\nx-scheme-handler/quillmate=org.example.Other.desktop;\ntext/plain=org.zirah.Notes.desktop;\n\n"
                                "[Removed Associations]\nimage/png=gimp.desktop;\n";
        QCOMPARE(defaultsElsewhere(mine), QSet<QString>{"tally"});
        const QByteArray once = routerAssociations(mine, {"quillmate", "kiro"});
        QVERIFY(once.contains("x-scheme-handler/quillmate=org.zirah.BoxLinks.desktop;org.example.Other.desktop;\n"));
        QVERIFY(once.contains("text/plain=org.zirah.Notes.desktop;\nx-scheme-handler/kiro=org.zirah.BoxLinks.desktop;\n\n[Removed Associations]"));
        QVERIFY(once.startsWith("[Default Applications]\ntext/html=firefox-esr.desktop\nx-scheme-handler/tally=org.example.Tally.desktop\n"));
        QVERIFY(once.endsWith("[Removed Associations]\nimage/png=gimp.desktop;\n"));
        QCOMPARE(routerAssociations(once, {"quillmate", "kiro"}), once);   // (again: no change)
        // Taken out again: back to the person's own lines
        const QByteArray back = routerAssociations(once, {});
        QCOMPARE(back, mine);
        // Lines of the person's own that don't name the router stay exactly as they were
        const QByteArray loose = "[Added Associations]\nx-scheme-handler/foo = a.desktop\n";
        QCOMPARE(routerAssociations(loose, {"kiro"}), QByteArray("[Added Associations]\nx-scheme-handler/foo = a.desktop\nx-scheme-handler/kiro=org.zirah.BoxLinks.desktop;\n"));
        QCOMPARE(routerAssociations(routerAssociations(loose, {"kiro"}), {}), loose);
        // No file yet
        QCOMPARE(routerAssociations({}, {"quillmate"}), QByteArray("[Added Associations]\nx-scheme-handler/quillmate=org.zirah.BoxLinks.desktop;\n"));
        QCOMPARE(routerAssociations({}, {}), QByteArray());
        // A file without the group
        QCOMPARE(routerAssociations("[Default Applications]\ntext/html=firefox-esr.desktop\n", {"kiro"}),
                 QByteArray("[Default Applications]\ntext/html=firefox-esr.desktop\n\n[Added Associations]\nx-scheme-handler/kiro=org.zirah.BoxLinks.desktop;\n"));
        // The person gave tally:// to an app of theirs: the router doesn't take it
        QTemporaryDir dir, host, cfg;
        write(dir.filePath("zirah-box-Work-tally.desktop"),
              "[Desktop Entry]\nType=Application\nName=Tally\nExec=zirah-box run Work tally %u\nX-Zirah-Box=Work\nX-Zirah-Box-Schemes=tally;\n");
        write(cfg.filePath("mimeapps.list"), mine);
        QVERIFY(updateRouter(dir.path(), {host.path()}, "/usr/libexec/zirah/zirah-box-doors", cfg.filePath("mimeapps.list")).isEmpty());
        // A list kept elsewhere through a link: written there, the link stays a link
        QTemporaryDir kept;
        write(kept.filePath("mimeapps.list"), "[Default Applications]\ntext/html=firefox-esr.desktop\n");
        QFile::remove(cfg.filePath("mimeapps.list"));
        QVERIFY(QFile::link(kept.filePath("mimeapps.list"), cfg.filePath("mimeapps.list")));
        write(dir.filePath("zirah-box-Work-quillmate.desktop"),
              "[Desktop Entry]\nType=Application\nName=Quillmate\nExec=zirah-box run Work quillmate %u\nX-Zirah-Box=Work\nX-Zirah-Box-Schemes=quillmate;\n");
        // (this list gives tally:// to nobody, so the router takes it too)
        QCOMPARE(updateRouter(dir.path(), {host.path()}, "/usr/libexec/zirah/zirah-box-doors", cfg.filePath("mimeapps.list")), (QStringList{"quillmate", "tally"}));
        QVERIFY(QFileInfo(cfg.filePath("mimeapps.list")).isSymLink());
        QFile k(kept.filePath("mimeapps.list"));
        QVERIFY(k.open(QIODevice::ReadOnly));
        QVERIFY(k.readAll().contains("x-scheme-handler/quillmate=org.zirah.BoxLinks.desktop;"));
    }
    // A return port lets in a browser's visit to a page, and nothing of the browser's goes in
    void gateIn()
    {
        const QByteArray visit = "GET /callback?code=abc&state=7f3a HTTP/1.1\r\nHost: localhost:53682\r\n"
                                 "Cookie: session=secret-of-another-page\r\nAuthorization: Basic eDp5\r\n"
                                 "User-Agent: Mozilla/5.0 (X11; Linux aarch64)\r\nSec-Fetch-Mode: navigate\r\nSec-Fetch-Dest: document\r\n\r\n";
        const GateVisit v = gateVisit(visit);
        QCOMPARE(v.refuse, 0);
        QCOMPARE(v.target, QByteArray("/callback?code=abc&state=7f3a"));
        const QByteArray in = gateRequest(v, QStringLiteral("localhost"), 53682);
        QVERIFY(in.startsWith("GET /callback?code=abc&state=7f3a HTTP/1.0\r\nHost: localhost:53682\r\n"));
        QVERIFY(!in.contains("Cookie"));
        QVERIFY(!in.contains("secret"));
        QVERIFY(!in.contains("Authorization"));
        QVERIFY(in.contains("User-Agent: Mozilla/5.0 (X11; Linux aarch64)\r\n"));
        QVERIFY(in.endsWith("\r\n\r\n"));
        QCOMPARE(gateRequest(v, QStringLiteral("::1"), 8080).mid(0, 60).contains("Host: [::1]:8080"), true);

        // What a page loads, embeds or sends is turned away; so is anything but GET
        QCOMPARE(gateVisit("GET /x HTTP/1.1\r\nSec-Fetch-Mode: no-cors\r\nSec-Fetch-Dest: script\r\n\r\n").refuse, 403);
        QCOMPARE(gateVisit("GET /x HTTP/1.1\r\nSec-Fetch-Mode: cors\r\n\r\n").refuse, 403);
        QCOMPARE(gateVisit("GET /x HTTP/1.1\r\nSec-Fetch-Mode: navigate\r\nSec-Fetch-Dest: iframe\r\n\r\n").refuse, 403);
        QCOMPARE(gateVisit("POST /x HTTP/1.1\r\nContent-Length: 3\r\n\r\nabc").refuse, 405);
        QCOMPARE(gateVisit("OPTIONS * HTTP/1.1\r\n\r\n").refuse, 405);
        QCOMPARE(gateVisit("GET http://localhost:1/x HTTP/1.1\r\n\r\n").refuse, 400);
        QCOMPARE(gateVisit("GET //evil.example/x HTTP/1.1\r\n\r\n").refuse, 400);
        QCOMPARE(gateVisit("GET /a\x01b HTTP/1.1\r\n\r\n").refuse, 400);
        QCOMPARE(gateVisit("GET /x HTTP/1.1\r\nHost: a").refuse, 400);   // not all of it yet
        QCOMPARE(gateVisit("GET /x HTTP/2\r\n\r\n").refuse, 400);
        QCOMPARE(gateVisit(QByteArray("GET /") + QByteArray(20000, 'a') + " HTTP/1.1\r\n\r\n").refuse, 400);
        // A program of the person's own (curl) says nothing of what it fetches: let in
        QCOMPARE(gateVisit("GET /done HTTP/1.1\r\nHost: localhost:1\r\n\r\n").refuse, 0);
    }

    // …and what the box answers comes back as a plain page that can't run anything
    void gateOut()
    {
        const QByteArray answer = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=UTF-8\r\nSet-Cookie: a=b; Path=/\r\n"
                                  "Access-Control-Allow-Origin: *\r\nContent-Length: 27\r\n\r\n<script>alert(1)</script>ok";
        const QByteArray out = gateReply(answer, QStringLiteral("localhost"), 53682);
        QVERIFY(out.startsWith("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=UTF-8\r\n"));
        QVERIFY(out.contains("Content-Security-Policy: sandbox; default-src 'none'"));
        QVERIFY(out.contains("Cache-Control: no-store"));
        QVERIFY(!out.contains("Set-Cookie"));
        QVERIFY(!out.contains("Access-Control"));
        QVERIFY(out.endsWith("\r\n\r\n<script>alert(1)</script>ok"));
        QVERIFY(out.contains("Content-Length: 27\r\n"));

        // Other kinds of answer are only text to the browser
        const QByteArray js = gateReply("HTTP/1.1 200 OK\r\nContent-Type: application/javascript\r\n\r\nfetch('/')", QStringLiteral("localhost"), 1);
        QVERIFY(js.contains("Content-Type: text/plain; charset=utf-8\r\n"));
        QVERIFY(gateReply("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=\"x\r\nInjected: 1\"\r\n\r\n", QStringLiteral("localhost"), 1).contains("Content-Type: text/html; charset=x\r\n"));

        // On only to this same port, or to a web page a box may open
        auto loc = [](const QByteArray &where) {
            const QByteArray r = gateReply("HTTP/1.1 302 Found\r\nLocation: " + where + "\r\n\r\n", QStringLiteral("localhost"), 53682,
                                           {QStringLiteral("192.168.1.20")});
            const int at = r.indexOf("Location: ");
            return at < 0 ? QByteArray() : r.mid(at + 10, r.indexOf("\r\n", at) - at - 10);
        };
        QCOMPARE(loc("/done"), QByteArray("/done"));
        QCOMPARE(loc("http://localhost:53682/done?x=1"), QByteArray("/done?x=1"));
        QCOMPARE(loc("http://127.0.0.1:53682/"), QByteArray("/"));
        QCOMPARE(loc("https://example.org/welcome"), QByteArray("https://example.org/welcome"));
        QCOMPARE(loc("http://localhost:8384/rest/system"), QByteArray());     // another page of this computer
        QCOMPARE(loc("http://192.168.1.20:8384/"), QByteArray());             // …at its own address
        QCOMPARE(loc("//localhost:8384/"), QByteArray());
        QCOMPARE(loc("http://localhost:53682//127.0.0.1:8384/rest"), QByteArray());   // a path that is an address
        QCOMPARE(loc("http://localhost:53682//[::1]:631/admin"), QByteArray());
        QCOMPARE(loc("http://localhost:53682/%2F%2F127.0.0.1:8384/"), QByteArray("/%2F%2F127.0.0.1:8384/"));
        QCOMPARE(loc("file:///etc/passwd"), QByteArray());
        QCOMPARE(loc("zirah-whiteboard://open"), QByteArray());
        QCOMPARE(loc("javascript:alert(1)"), QByteArray());

        // An answer in chunks is put together
        const QByteArray chunked = gateReply("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nContent-Type: text/plain\r\n\r\n"
                                             "5\r\nhello\r\n7;x=1\r\n, world\r\n0\r\n\r\n",
                                             QStringLiteral("localhost"), 1);
        QVERIFY(chunked.endsWith("\r\n\r\nhello, world"));
        QVERIFY(!chunked.contains("Transfer-Encoding"));
        QVERIFY(gateReply("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\n", QStringLiteral("localhost"), 1).isEmpty());

        // Not HTTP: nothing; too big: cut
        QVERIFY(gateReply("SSH-2.0-OpenSSH\r\n\r\n", QStringLiteral("localhost"), 1).isEmpty());
        QVERIFY(gateReply("HTTP/1.1 200 OK\r\nContent-Type: text/plain", QStringLiteral("localhost"), 1).isEmpty());
        QVERIFY(gateReply("HTTP/1.1 99 X\r\n\r\n", QStringLiteral("localhost"), 1).isEmpty());
        const QByteArray big = gateReply("HTTP/1.1 200 OK\r\n\r\n" + QByteArray(2 * 1024 * 1024, 'a'), QStringLiteral("localhost"), 1);
        QVERIFY(big.size() < 1024 * 1024 + 2048);

        // Zirah's own pages are plain too, and say only what they're given
        const QByteArray page = gatePage(403, QStringLiteral("<b>Not</b> from here."));
        QVERIFY(page.startsWith("HTTP/1.1 403 Forbidden\r\n"));
        QVERIFY(page.contains("&lt;b&gt;Not&lt;/b&gt; from here."));
        QVERIFY(page.contains("Content-Security-Policy: sandbox"));
    }

    void procNet()
    {
        // A real /proc/net/tcp (arm64): 127.0.0.1:53682 listening, a connection from 127.0.0.1:40122 to it
        const QByteArray tcp =
            "  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode\n"
            "   0: 0100007F:D1B2 00000000:0000 0A 00000000:00000000 00:00000000 00000000  1000        0 41233 1 0000000000000000 100 0 0 10 0\n"
            "   1: 0100007F:9CBA 0100007F:D1B2 01 00000000:00000000 00:00000000 00000000  1000        0 41250 1 0000000000000000 20 4 30 10 -1\n";
        const QList<TcpEntry> l = parseProcNetTcp(tcp);
        QCOMPARE(l.size(), 2);
        QCOMPARE(l[0].local, QHostAddress("127.0.0.1"));
        QCOMPARE(l[0].localPort, quint16(53682));
        QCOMPARE(l[0].state, kTcpListen);
        QCOMPARE(l[1].remotePort, quint16(53682));
        QCOMPARE(l[1].localPort, quint16(40122));
        QCOMPARE(l[1].uid, 1000u);
        QCOMPARE(l[1].inode, quint64(41250));
        const QByteArray tcp6 =
            "  sl  local_address                         remote_address                        st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode\n"
            "   0: 00000000000000000000000001000000:9C40 00000000000000000000000000000000:0000 0A 00000000:00000000 00:00000000 00000000  1000        0 52011 1 0000000000000000 100 0 0 10 0\n";
        const QList<TcpEntry> l6 = parseProcNetTcp(tcp6);
        QCOMPARE(l6.size(), 1);
        QCOMPARE(l6[0].local, QHostAddress("::1"));
        QCOMPARE(l6[0].localPort, quint16(40000));
    }
};

QTEST_GUILESS_MAIN(DoorsRulesTest)
#include "tst_doorsrules.moc"
