// fuzz-nearby-engine: another device sending to this computer, all the way
// through Nearby Share's real engine (src/nearby/engine.cpp): the door
// (httpserver.cpp), /register, /prepare-upload with its device and files
// (protocol.cpp), who may send, the code, the person's answer, /upload
// writing files under names the sender chose, checksums, /cancel.
//
// A fresh engine per input, in a home folder of this program's own (HOME),
// with its key made once, on a "trusted network" (the engine's own way when
// there is no security service: no system bus here), in this program's own
// network (fuzznet.h). One device is known (by its certificate; the client
// shows it when the input says so). The person answers each card at once
// (yes or no, as the input says).
//
// The sender learns the session, the tokens and (from the person) the code;
// the input names them with placeholders the harness fills in from the
// answers so far:  @S the session  @I the first file's id  @T its token  @P the code
// and @F names the known device's fingerprint (its key is made at each run).
// @N ends a connection and opens the next (the server closes one after any
// request with a body, as LocalSend's do; a sender opens a new one per
// request). When the server closes early the rest goes on a new one too.
// At most 8 connections an input.
//
// After each input: no file anywhere in the home folder but the engine's own
// and those under the folder files go to (names come from the network).
//
// Input: one control byte, then the bytes sent.
//   bit 0      the client shows the known device's certificate
//   bit 1      "everyone" may send (with the code); else devices it knows
//   bit 2      the person says no
//   bit 3      the known device is accepted without asking
//   bits 4–7   how the bytes are cut into pieces (fuzznet::Pieces)
#include "fuzz/nearby/fuzznet.h"
#include "engine.h"
#include "identity.h"

#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QRegularExpression>
#include <QSslSocket>

#include <cstdlib>

namespace
{
// How long the sender waits for an answer that hasn't come: a request the
// server still wants bytes for never gets one, and most changed inputs are
// such (a whole answer comes within the quick rounds of pumpUntil)
constexpr int kWaitMs = 20;
QString g_home, g_saveDir;
Identity *g_other = nullptr;

void writeSettings(uint8_t ctl)
{
    const bool everyone = ctl & 2, autoAccept = ctl & 8;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const QJsonObject known{{"fingerprint", g_other->fingerprint()}, {"alias", "Test phone"}, {"model", "Pixel"}, {"type", "mobile"},
                            {"autoAccept", autoAccept}, {"kept", now - 86400}, {"lastSeen", now - 3600}};
    const QJsonObject s{{"mode", everyone ? "everyone" : "known"}, {"everyoneUntil", everyone ? now + 600 : 0}, {"name", "Test computer"},
                        {"saveDir", g_saveDir}, {"known", QJsonArray{known}}};
    QDir().mkpath(g_home + QStringLiteral("/.config/zirah"));
    QFile f(g_home + QStringLiteral("/.config/zirah/nearby.json"));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) std::abort();
    f.write(QJsonDocument(s).toJson());
}

// What the sender knows from the answers so far
struct Learnt
{
    QString session, fileId, token;
    void from(const QByteArray &answers)
    {
        static const QRegularExpression re(QStringLiteral("\\{\"files\":(\\{[^}]*\\}),\"sessionId\":\"([^\"]+)\"\\}"));
        QRegularExpressionMatchIterator it = re.globalMatch(QString::fromUtf8(answers));
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            session = m.captured(2);
            const QJsonObject files = QJsonDocument::fromJson(m.captured(1).toUtf8()).object();
            fileId = files.isEmpty() ? QString() : files.begin().key();
            token = files.isEmpty() ? QString() : files.begin().value().toString();
        }
    }
};

// Files the engine keeps for itself; anything else must be under the save folder
void checkHome()
{
    const QStringList own{g_home + QStringLiteral("/.config/zirah/nearby.json"), g_home + QStringLiteral("/.local/share/zirah/nearby/key.pem"),
                          g_home + QStringLiteral("/.local/share/zirah/nearby/cert.pem"), g_home + QStringLiteral("/.local/share/zirah/nearby/history.json")};
    QDirIterator it(g_home, QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString p = it.next();
        if (own.contains(p) || p.startsWith(g_saveDir + u'/')) continue;
        // (QSaveFile's leftovers of the engine's own files are theirs too)
        if (p.startsWith(g_home + QStringLiteral("/.config/zirah/nearby.json.")) || p.startsWith(g_home + QStringLiteral("/.local/share/zirah/nearby/history.json.")))
            continue;
        std::fprintf(stderr, "==fuzz== a file outside the folder files go to: %s\n", qPrintable(p));
        std::abort();
    }
}
}

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
    fuzznet::isolate();
    // No system bus: the engine counts the network as trusted (its test path, engine.cpp followNetwork)
    qputenv("DBUS_SYSTEM_BUS_ADDRESS", "unix:path=/nonexistent/zirah-fuzz");
    const QString dir = fuzznet::tempDir("nearby-engine");
    g_home = dir + QStringLiteral("/home");
    g_saveDir = g_home + QStringLiteral("/Downloads/Nearby");
    QDir().mkpath(g_home);
    qputenv("HOME", g_home.toUtf8());
    qputenv("XDG_CACHE_HOME", (g_home + QStringLiteral("/.cache")).toUtf8());
    fuzznet::app();
    // The computer's key, made once (the engine loads it at each start); the known device's
    Identity me;
    if (!me.load(g_home + QStringLiteral("/.local/share/zirah/nearby")).isEmpty()) std::abort();
    g_other = new Identity;
    if (!g_other->load(dir + QStringLiteral("/other")).isEmpty()) std::abort();
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1 || size > (1 << 20)) return 0;
    const uint8_t ctl = data[0];
    const bool cert = ctl & 1, decline = ctl & 4;
    fuzznet::Pieces pieces(ctl >> 4);

    QDir(g_saveDir).removeRecursively();
    QFile::remove(g_home + QStringLiteral("/.local/share/zirah/nearby/history.json"));
    writeSettings(ctl);
    auto *engine = new Engine;
    if (!engine->start().isEmpty()) std::abort();
    if (!engine->status().value(QLatin1String("listening")).toBool()) std::abort();
    // The person's answer (from the shell, a moment later)
    QObject::connect(engine, &Engine::asking, engine, [engine, decline](const QJsonObject &ask) {
        const QString id = ask.value(QLatin1String("id")).toString();
        QTimer::singleShot(0, engine, [engine, id, decline] { engine->answer(id, !decline, false, false); });
    });

    QByteArray answers, sent;   // (sent: its request lines, what answers to wait for)
    auto answered = [&answers] { return answers.count("HTTP/1.1 ") - answers.count("HTTP/1.1 100 "); };
    QByteArray rest(reinterpret_cast<const char *>(data) + 1, qsizetype(size - 1));
    rest.replace("@F", g_other->fingerprint().toLatin1());
    Learnt learnt;
    static const QByteArray marks[] = {"@S", "@I", "@T", "@P", "@N"};
    for (int conn = 0; conn < 8 && !rest.isEmpty(); ++conn) {
        auto *client = new QSslSocket;
        client->setProxy(QNetworkProxy::NoProxy);
        QSslConfiguration c = cert ? g_other->clientConfig() : QSslConfiguration::defaultConfiguration();
        c.setPeerVerifyMode(QSslSocket::VerifyNone);
        c.setCaCertificates({});
        client->setSslConfiguration(c);
        QObject::connect(client, &QSslSocket::readyRead, client, [client, &answers] {
            answers += client->readAll();
            if (answers.size() > (1 << 20)) answers = answers.right(1 << 16);
        });
        client->connectToHostEncrypted(QStringLiteral("127.0.0.1"), localsend::kPort);
        fuzznet::pumpUntil([client] { return client->isEncrypted() || client->state() == QAbstractSocket::UnconnectedState; }, 5000);
        if (!client->isEncrypted()) {
            std::fprintf(stderr, "==fuzz== connection %d: no handshake with the engine\n", conn + 1);
            std::abort();
        }
        while (!rest.isEmpty() && client->state() == QAbstractSocket::ConnectedState) {
            qsizetype at = -1;
            for (const QByteArray &m : marks)
                if (const qsizetype i = rest.indexOf(m); i >= 0 && (at < 0 || i < at)) at = i;
            if (at == 0) {
                const char what = rest.at(1);
                rest.remove(0, 2);
                if (what == 'N') break;
                // What the sender learnt: it waits (a little) for the answers to what it sent
                const qsizetype requests = sent.count(" HTTP/1.");
                if (what != 'P') fuzznet::pumpUntil([&] { return answered() >= requests; }, kWaitMs);
                learnt.from(answers);
                rest.prepend(what == 'S' ? learnt.session.toUtf8() : what == 'I' ? QUrl::toPercentEncoding(learnt.fileId)
                           : what == 'T' ? learnt.token.toUtf8() : engine->code().toUtf8());
                continue;
            }
            qsizetype n = qsizetype(pieces.next(size_t(rest.size())));
            if (at > 0 && n > at) n = at;
            const QByteArray piece = rest.left(n);
            sent += piece;
            client->write(piece);
            client->flush();
            rest.remove(0, n);
            fuzznet::settle(2);
        }
        // Its answers, then it goes
        const qsizetype requests = sent.count(" HTTP/1.");
        fuzznet::pumpUntil([&] { return answered() >= requests || client->state() != QAbstractSocket::ConnectedState; }, kWaitMs);
        for (int quiet = 0, i = 0; i < 200 && quiet < 3 && client->state() == QAbstractSocket::ConnectedState; ++i) {
            const qsizetype before = answers.size();
            fuzznet::settle(1);
            quiet = answers.size() == before ? quiet + 1 : 0;
        }
        client->abort();
        delete client;
        fuzznet::settle(2);
    }
    fuzznet::show("the answers", answers);
    // What the window and the shell are told
    fuzznet::show("incoming", QJsonDocument(engine->incoming()).toJson(QJsonDocument::Compact));
    fuzznet::show("asks", QJsonDocument(engine->asks()).toJson(QJsonDocument::Compact));
    fuzznet::show("peers", QJsonDocument(engine->peers()).toJson(QJsonDocument::Compact));
    fuzznet::show("history", QJsonDocument(engine->store()->history()).toJson(QJsonDocument::Compact));
    (void)engine->status();

    fuzznet::settle(2);
    delete engine;
    fuzznet::settle(3);
    checkHome();
    return 0;
}
