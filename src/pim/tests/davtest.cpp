// zirah-pim-davtest: CalDAV/CardDAV discovery and sync against a pretend
// server on 127.0.0.1, with Radicale-like answers and broken ones (cut-off
// XML, unknown namespaces, a huge href, deep nesting, garbage). Meant to run
// under AddressSanitizer (a build folder with -fsanitize=address): remote
// servers feed this code, so it must never read freed or foreign memory.
// Prints each check; exits non-zero when one fails.
//
//   ninja zirah-pim-davtest && ./pim/zirah-pim-davtest
#include "dav.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QHash>
#include <QNetworkAccessManager>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#include <cstdio>

namespace
{
int failures = 0;
void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

// method + " " + path → (status, body); anything else: 404
using Answers = QHash<QByteArray, QPair<int, QByteArray>>;

class FakeServer : public QTcpServer
{
  public:
    Answers answers;
    int requests = 0;
    FakeServer()
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *s = nextPendingConnection()) {
                auto *buf = new QByteArray;
                connect(s, &QTcpSocket::readyRead, s, [this, s, buf] {
                    *buf += s->readAll();
                    const qsizetype end = buf->indexOf("\r\n\r\n");
                    if (end < 0) return;
                    const QByteArray head = buf->left(end);
                    qsizetype length = 0;
                    for (const QByteArray &line : head.split('\n'))
                        if (line.toLower().startsWith("content-length:")) length = line.mid(15).trimmed().toLongLong();
                    if (buf->size() < end + 4 + length) return;
                    const QList<QByteArray> first = head.left(head.indexOf('\r')).split(' ');
                    QByteArray key = first.value(0) + ' ' + first.value(1);
                    // A sync-collection REPORT and a multiget REPORT go to the same path
                    if (buf->mid(end + 4).contains("sync-collection") && answers.contains(key + " sync")) key += " sync";
                    ++requests;
                    const auto a = answers.value(key, {404, QByteArray()});
                    const QByteArray reason = a.first == 207 ? "Multi-Status" : a.first == 200 ? "OK" : "Not Found";
                    QByteArray out = "HTTP/1.1 " + QByteArray::number(a.first) + ' ' + reason + "\r\nContent-Type: application/xml; charset=utf-8\r\n"
                                     "DAV: 1, 2, 3, calendar-access, addressbook\r\nETag: \"e1\"\r\nContent-Length: "
                                     + QByteArray::number(a.second.size()) + "\r\nConnection: close\r\n\r\n" + a.second;
                    s->write(out);
                    s->disconnectFromHost();
                    buf->clear();
                });
                connect(s, &QTcpSocket::disconnected, s, [s, buf] { delete buf; s->deleteLater(); });
            }
        });
    }
};

const QByteArray kHead = R"(<?xml version="1.0" encoding="utf-8"?>)";
const char kGarbage[] = "\x00\xff<<<>>>&&&;;;\x01\x02 multistatus";
QByteArray principalAnswer()
{
    return kHead + R"(<multistatus xmlns="DAV:"><response><href>/</href><propstat><prop><current-user-principal><href>/alex/</href></current-user-principal></prop><status>HTTP/1.1 200 OK</status></propstat></response></multistatus>)";
}
QByteArray homeAnswer()
{
    return kHead + R"(<multistatus xmlns="DAV:" xmlns:C="urn:ietf:params:xml:ns:caldav" xmlns:CR="urn:ietf:params:xml:ns:carddav" xmlns:ICAL="http://apple.com/ns/ical/" xmlns:CS="http://calendarserver.org/ns/"><response><href>/alex/</href><propstat><prop><C:calendar-home-set><href>/alex/</href></C:calendar-home-set><CR:addressbook-home-set><href>/alex/</href></CR:addressbook-home-set><C:calendar-user-address-set><href>mailto:alex@example.com</href></C:calendar-user-address-set></prop><status>HTTP/1.1 200 OK</status></propstat></response></multistatus>)";
}
QByteArray collectionsAnswer()
{
    return kHead + R"(<multistatus xmlns="DAV:" xmlns:C="urn:ietf:params:xml:ns:caldav" xmlns:CR="urn:ietf:params:xml:ns:carddav" xmlns:ICAL="http://apple.com/ns/ical/" xmlns:CS="http://calendarserver.org/ns/">)"
           R"(<response><href>/alex/</href><propstat><prop><resourcetype><collection/><principal/></resourcetype></prop><status>HTTP/1.1 200 OK</status></propstat></response>)"
           R"(<response><href>/alex/work/</href><propstat><prop><resourcetype><collection/><C:calendar/></resourcetype><displayname>Work</displayname><ICAL:calendar-color>#7C3AED</ICAL:calendar-color>)"
           R"(<C:supported-calendar-component-set><C:comp name="VEVENT"/></C:supported-calendar-component-set><CS:getctag>"c1"</CS:getctag><sync-token>http://radicale.org/ns/sync/1</sync-token>)"
           R"(<current-user-privilege-set><privilege><all/></privilege></current-user-privilege-set></prop><status>HTTP/1.1 200 OK</status></propstat></response>)"
           R"(<response><href>/alex/family/</href><propstat><prop><resourcetype><collection/><CR:addressbook/></resourcetype><displayname>Family</displayname></prop><status>HTTP/1.1 200 OK</status></propstat></response>)"
           R"(</multistatus>)";
}
QByteArray syncAnswer(const QByteArray &href)
{
    return kHead + R"(<multistatus xmlns="DAV:"><response><href>)" + href + R"(</href><propstat><prop><getetag>"e9"</getetag></prop><status>HTTP/1.1 200 OK</status></propstat></response>)"
           R"(<response><href>/alex/work/gone.ics</href><status>HTTP/1.1 404 Not Found</status></response><sync-token>http://radicale.org/ns/sync/2</sync-token></multistatus>)";
}
QByteArray multigetAnswer(const QByteArray &href)
{
    return kHead + R"(<multistatus xmlns="DAV:" xmlns:C="urn:ietf:params:xml:ns:caldav"><response><href>)" + href + R"(</href><propstat><prop><getetag>"e9"</getetag><C:calendar-data>BEGIN:VCALENDAR
VERSION:2.0
BEGIN:VEVENT
UID:x@example.org
DTSTART:20261208T140000Z
SUMMARY:From the pretend server
END:VEVENT
END:VCALENDAR
</C:calendar-data></prop><status>HTTP/1.1 200 OK</status></propstat></response></multistatus>)";
}

template <typename Start> bool wait(Start start, int ms = 8000)
{
    QEventLoop loop;
    bool done = false;
    start([&] { done = true; loop.quit(); });
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    if (!done) loop.exec();
    return done;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    FakeServer server;
    if (!server.listen(QHostAddress::LocalHost)) return 2;
    const QString base = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
    QNetworkAccessManager nam;
    pim::DavConfig cfg;
    cfg.account = "test";
    cfg.calendars = QUrl(base + "/");
    cfg.contacts = QUrl(base + "/");
    cfg.username = "alex";
    cfg.password = "test";

    // ---- discovery, as Radicale answers ----
    server.answers = {{"PROPFIND /", {207, principalAnswer()}}, {"PROPFIND /alex/", {207, homeAnswer()}},
                      {"OPTIONS /alex/", {200, {}}}};
    {
        // The home's listing (Depth 1) and the principal's (Depth 0) share a path: one answer has both
        server.answers["PROPFIND /alex/"] = {207, homeAnswer().replace("</multistatus>", "") + collectionsAnswer().mid(collectionsAnswer().indexOf("<response>"))};
        pim::Dav dav(&nam, cfg);
        pim::DavFound found;
        const bool done = wait([&](auto finish) { dav.discover({}, [&, finish](const pim::DavFound &f) { found = f; finish(); }); });
        check(done && found.ok, "discovery finishes");
        bool work = false, family = false;
        for (const auto &c : found.collections) {
            if (c.name == "Work" && c.kind == "calendar" && c.color == "#7C3AED" && !c.readOnly) work = true;
            if (c.name == "Family" && c.kind == "contacts") family = true;
        }
        check(work && family, "finds the Work calendar and the Family address book");
        check(found.principalEmail == "alex@example.com", "and the address the server knows me by");
    }

    // ---- sync and fetch ----
    {
        const QByteArray href = "/alex/work/new.ics";
        server.answers = {{"REPORT /alex/work/ sync", {207, syncAnswer(href)}}, {"REPORT /alex/work/", {207, multigetAnswer(href)}}};
        pim::Dav dav(&nam, cfg);
        pim::DavSync got;
        bool first = true;
        const bool done = wait([&](auto finish) {
            dav.sync(QUrl(base + "/alex/work/"), "calendar", "http://radicale.org/ns/sync/1", {}, [&, finish](const pim::DavSync &s) {
                if (first) { got = s; first = false; finish(); }
            });
        });
        check(done && got.syncToken == "http://radicale.org/ns/sync/2", "sync-collection gives the new token");
        check(got.removed.contains("/alex/work/gone.ics"), "and what's gone");
        check(got.changed.size() == 1 && got.changed.first().data.contains("From the pretend server"), "and fetches what's new (multiget)");
    }

    // ---- hostile answers: nothing may crash or read freed memory ----
    const QList<QPair<const char *, QByteArray>> bad{
        {"cut-off XML", principalAnswer().left(principalAnswer().size() / 2)},
        {"unknown namespaces", kHead + R"(<x:multistatus xmlns:x="urn:nobody"><x:response><x:href>/</x:href></x:response></x:multistatus>)"},
        {"a 200 KB href", kHead + R"(<multistatus xmlns="DAV:"><response><href>)" + QByteArray(200 * 1024, 'a') + R"(</href><propstat><prop><current-user-principal><href>)" + QByteArray(100 * 1024, 'b') + R"(</href></current-user-principal></prop><status>HTTP/1.1 200 OK</status></propstat></response></multistatus>)"},
        {"1000 levels deep", kHead + QByteArray("<a xmlns=\"DAV:\">").repeated(1000) + QByteArray("</a>").repeated(1000)},
        {"garbage", QByteArray(kGarbage, sizeof kGarbage - 1)},
        {"207 with another root", kHead + "<html><body>hello</body></html>"},
        {"empty 207", QByteArray()},
        {"properties with no status", kHead + R"(<multistatus xmlns="DAV:"><response><href>/alex/x/</href><propstat><prop><resourcetype><collection/></resourcetype></prop></propstat></response></multistatus>)"},
    };
    for (const auto &[what, body] : bad) {
        server.answers = {{"PROPFIND /", {207, body}}, {"PROPFIND /.well-known/caldav", {207, body}}, {"PROPFIND /.well-known/carddav", {207, body}},
                          {"PROPFIND /alex/", {207, body}}, {"REPORT /alex/work/", {207, body}}};
        pim::Dav dav(&nam, cfg);
        bool ok = wait([&](auto finish) { dav.discover({}, [finish](const pim::DavFound &) { finish(); }); });
        ok = ok && wait([&](auto finish) {
                 dav.sync(QUrl(base + "/alex/work/"), "calendar", "t", {{"/alex/work/old.ics", "\"e0\""}}, [finish](const pim::DavSync &) { finish(); });
             });
        check(ok, qPrintable(QStringLiteral("survives %1").arg(QString::fromLatin1(what))));
    }
    std::printf("%s (%d failed, %d requests)\n", failures ? "FAILED" : "all passed", failures, server.requests);
    return failures ? 1 : 0;
}
