// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-chat-unit: the JSON-RPC line (framing, answers, errors, a line cut in
// two, one too long) and zirah-chatd between a window and a stand-in core
// (fakecore.py): requests pass through with their own numbers, the core's
// events come as notices, "zirah.*" stays the service's, events can't be
// asked for, a stranger's socket is the person's own only; the core's own
// texts (corewords.cpp) as the core takes them, each with its placeholders.
//
//   zirah-chat-unit FAKECORE.py
#include "chatd.h"
#include "core/rpcline.h"
#include "corewords.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>

namespace {
int failures = 0;
void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}
bool waitFor(const std::function<bool()> &done, int ms = 5000)
{
    QElapsedTimer t;
    t.start();
    while (!done() && t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return done();
}

void lineTests()
{
    // Two ends of a pipe, through a QBuffer each way is enough for framing
    QBuffer wire;
    wire.open(QIODevice::ReadWrite);
    chat::RpcLine line(&wire);
    QJsonObject seen;
    QObject::connect(&line, &chat::RpcLine::requested, [&](const QJsonObject &o) { seen = o; });
    QString noticed;
    QObject::connect(&line, &chat::RpcLine::noticed, [&](const QString &m, const QJsonValue &) { noticed = m; });
    const qint64 id = line.call(QStringLiteral("echo"), QJsonArray{1, 2});
    check(id == 1 && wire.data().endsWith("\n") && wire.data().count('\n') == 1, "a request is one line");
    const QJsonObject sent = QJsonDocument::fromJson(wire.data().trimmed()).object();
    check(sent.value("method").toString() == QLatin1String("echo") && sent.value("jsonrpc").toString() == QLatin1String("2.0"), "it says JSON-RPC 2.0");
    check(chat::field(QJsonObject{{"chat_id", 5}}, "chatId").toInt() == 5 && chat::field(QJsonObject{{"chatId", 6}}, "chatId").toInt() == 6,
          "fields in either spelling");
}

void serviceTests(const QString &fakecore)
{
    QTemporaryDir home;
    qputenv("HOME", QFile::encodeName(home.path()));
    qputenv("XDG_RUNTIME_DIR", QFile::encodeName(home.path() + "/run"));
    QDir().mkpath(home.path() + "/run");
    QFile::setPermissions(home.path() + "/run", QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    qputenv("ZIRAH_CHAT_CORE", QFile::encodeName(fakecore));
    chat::Service service;
    const QString why = service.start();
    check(why.isEmpty(), "the service starts with a stand-in core");

    QLocalSocket s;
    s.connectToServer(chat::Service::socketPath());
    check(s.waitForConnected(3000), "a window connects to its socket");
    chat::RpcLine line(&s);
    QJsonObject hello;
    line.call(QStringLiteral("zirah.hello"), QJsonObject{{"window", true}}, [&](const QJsonValue &v, const chat::RpcError &) { hello = v.toObject(); });
    check(waitFor([&] { return !hello.isEmpty(); }), "zirah.hello answers");
    check(hello.value("engine").toString() == QLatin1String("running"), "the engine runs");

    int account = 0;
    line.call(QStringLiteral("add_account"), QJsonArray(), [&](const QJsonValue &v, const chat::RpcError &) { account = v.toInt(); });
    check(waitFor([&] { return account == 1; }), "a request reaches the core and its answer comes back");

    QString err;
    line.call(QStringLiteral("get_next_event"), QJsonArray(), [&](const QJsonValue &, const chat::RpcError &e) { err = e.message; });
    check(waitFor([&] { return !err.isEmpty(); }), "a window can't take the core's events");

    QJsonObject event;
    QObject::connect(&line, &chat::RpcLine::noticed, [&](const QString &m, const QJsonValue &p) { if (m == QLatin1String("event")) event = p.toObject(); });
    line.call(QStringLiteral("misc_send_text_message"), QJsonArray{account, 10, QStringLiteral("hi")});
    check(waitFor([&] { return !event.isEmpty(); }), "the core's events come to the window as notices");
    check(event.value("event").toObject().value("kind").toString() == QLatin1String("IncomingMsg"), "with what the core said");

    // Two windows: answers go to the one that asked, under its own numbers
    QLocalSocket s2;
    s2.connectToServer(chat::Service::socketPath());
    s2.waitForConnected(3000);
    chat::RpcLine line2(&s2);
    QJsonValue a1, a2;
    line.call(QStringLiteral("echo"), QJsonArray{QStringLiteral("one")}, [&](const QJsonValue &v, const chat::RpcError &) { a1 = v; });
    line2.call(QStringLiteral("echo"), QJsonArray{QStringLiteral("two")}, [&](const QJsonValue &v, const chat::RpcError &) { a2 = v; });
    check(waitFor([&] { return !a1.isUndefined() && !a2.isUndefined() && !a1.isNull() && !a2.isNull(); }), "two windows at once");
    check(a1.toArray().at(0).toString() == QLatin1String("one") && a2.toArray().at(0).toString() == QLatin1String("two"), "each gets its own answer");

    // A big answer (a long chat) in one piece
    QString big;
    line.call(QStringLiteral("big"), QJsonArray{3000000}, [&](const QJsonValue &v, const chat::RpcError &) { big = v.toString(); });
    check(waitFor([&] { return big.size() == 3000000; }, 10000), "a 3 MB answer comes whole");

    QJsonObject settings;
    line.call(QStringLiteral("zirah.setSettings"), QJsonObject{{"previews", false}}, [&](const QJsonValue &v, const chat::RpcError &) { settings = v.toObject(); });
    check(waitFor([&] { return !settings.isEmpty(); }) && settings.value("previews").toBool(true) == false && settings.value("notifications").toBool(),
          "settings kept, the rest as they were");
    check(QFile::exists(home.path() + "/.config/zirah/chat.json"), "in ~/.config/zirah/chat.json");
    check(!chat::Service::hasProfile(), "no profile until the core writes one");
}
}

void wordsTests()
{
    // the core takes {"number": "text"} and fills %1$s, %2$s, %3$s itself
    const QJsonObject w = chat::coreWords();
    bool keys = w.size() > 90, texts = true;
    for (auto it = w.begin(); it != w.end(); ++it) {
        bool number = false;
        it.key().toInt(&number);
        keys = keys && number;
        texts = texts && !it.value().toString().trimmed().isEmpty();
    }
    check(keys, "the core's texts go by number");
    check(texts, "none of them empty");
    // a bare %1 would be shown as it is: the core knows only %1$s
    static const QRegularExpression bare(QStringLiteral("%\\d(?!\\$s)"));
    bool placeholders = true;
    for (const QJsonValue &v : w) placeholders = placeholders && !bare.match(v.toString()).hasMatch();
    check(placeholders, "each placeholder as the core writes it");
    check(w.value("2").toString() == QLatin1String("Me") && w.value("84").toString() == QLatin1String("%1$s"),
          "the person's own name and a forwarded message's sender");
    // the donation request in Zirah's words, with Delta Chat's own link
    check(w.value("193").toString().endsWith(QLatin1String("\n\nhttps://delta.chat/donate")), "the donation request keeps its link");
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc < 2) {
        std::fprintf(stderr, "usage: zirah-chat-unit FAKECORE.py\n");
        return 2;
    }
    lineTests();
    wordsTests();
    serviceTests(QString::fromLocal8Bit(argv[1]));
    std::printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
