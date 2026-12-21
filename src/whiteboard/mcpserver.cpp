#include "mcpserver.h"

#include "aibridge.h"
#include "aitools.h"
#include "app.h"
#include "board.h"
#include "parts.h"
#include "policy.h"

#include <QBuffer>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScopedPointer>

#include <cstdio>
#include <cstring>

namespace Wb::Mcp
{
namespace
{
const char *kNoAI = "Your organization has turned off AI apps' access to Whiteboard (AllowAI).";

// The AI app's own name for itself, as people know it
QString niceClient(const QJsonObject &info)
{
    const QString name = info.value("name").toString().trimmed(), title = info.value("title").toString().trimmed();
    const QString n = name.toLower();
    if (n == "claude-ai" || n == "claude desktop") return QStringLiteral("Claude");
    if (n.startsWith("claude-code") || n == "claude code") return QStringLiteral("Claude Code");
    if (n.startsWith("codex")) return QStringLiteral("Codex");
    if (n.startsWith("kiro")) return QStringLiteral("Kiro");
    if (n.startsWith("cursor")) return QStringLiteral("Cursor");
    if (n.contains("visual studio code") || n == "vscode" || n.contains("copilot")) return QStringLiteral("VS Code");
    if (n.startsWith("lmstudio") || n.startsWith("lm studio") || n.startsWith("lm-studio")) return QStringLiteral("LM Studio");
    if (n.startsWith("gemini")) return QStringLiteral("Gemini");
    if (n.startsWith("goose")) return QStringLiteral("Goose");
    if (n.startsWith("windsurf")) return QStringLiteral("Windsurf");
    if (n.startsWith("zed")) return QStringLiteral("Zed");
    if (n.startsWith("ollama")) return QStringLiteral("Ollama");
    if (n.startsWith("openai") || n.startsWith("chatgpt")) return QStringLiteral("ChatGPT");
    QString s = !title.isEmpty() ? title : name;
    s.remove(QRegularExpression(QStringLiteral("[-_ ]?(mcp|client)$"), QRegularExpression::CaseInsensitiveOption));
    if (s.isEmpty()) return QStringLiteral("AI");
    s[0] = s[0].toUpper();
    return s.left(40);
}

QString lastBoard()
{
    QFile f(WhiteboardApp::settingsFile());
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object().value("lastBoard").toString();
}

// The board the AI made with Whiteboard closed: it opens next time
void rememberBoard(const QString &path)
{
    const QString file = WhiteboardApp::settingsFile();
    QFile in(file);
    QJsonObject o;
    if (in.open(QIODevice::ReadOnly)) o = QJsonDocument::fromJson(in.readAll()).object();
    in.close();
    if (o.value("lastBoard").toString() == path) return;
    o.insert("lastBoard", path);
    QJsonArray recent = o.value("recent").toArray();
    for (qsizetype i = recent.size() - 1; i >= 0; --i)
        if (recent[i].toString() == path) recent.removeAt(i);
    recent.prepend(path);
    while (recent.size() > 12) recent.removeLast();
    o.insert("recent", recent);
    QDir().mkpath(QFileInfo(file).absolutePath());
    QSaveFile out(file);
    if (out.open(QIODevice::WriteOnly)) {
        out.write(QJsonDocument(o).toJson());
        out.commit();
    }
}

QString pngBase64(const QImage &image)
{
    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    image.save(&buf, "PNG");
    return QString::fromLatin1(png.toBase64());
}

// One AI app's calls: to the open Whiteboard when there is one, else to a board file
class Session
{
  public:
    Session(QString board, QString client) : m_file(std::move(board)), m_client(std::move(client)) {}

    QString client() const { return m_client.isEmpty() ? QStringLiteral("AI") : m_client; }
    void setClient(const QString &c) { if (m_given.isEmpty()) m_client = c; }
    void fixClient(const QString &c) { m_given = m_client = c; }

    // {result, error, image (base64)} as the bridge answers
    QJsonObject call(const QString &tool, const QJsonObject &args)
    {
        if (!Policy::instance()->allowAI()) return {{"error", QString::fromLatin1(kNoAI)}};
        if (live()) {
            QJsonObject req{{"id", ++m_seq}, {"client", client()}, {"tool", tool}, {"args", args}};
            m_socket->write(QJsonDocument(req).toJson(QJsonDocument::Compact) + '\n');
            m_socket->flush();
            while (!m_socket->canReadLine()) {
                if (!m_socket->waitForReadyRead(90000)) {
                    m_socket->abort();
                    return {{"error", QStringLiteral("Whiteboard didn't answer (it may be busy, or was closed). Try again.")}};
                }
            }
            return QJsonDocument::fromJson(m_socket->readLine()).object();
        }
        return fileCall(tool, args);
    }

    bool live()
    {
        if (m_socket && m_socket->state() == QLocalSocket::ConnectedState) return true;
        if (!m_socket) m_socket.reset(new QLocalSocket);
        m_socket->abort();
        m_socket->connectToServer(AiBridge::socketPath());
        return m_socket->waitForConnected(300);
    }

  private:
    QJsonObject fileCall(const QString &tool, const QJsonObject &args)
    {
        if (tool == QLatin1String("open_board")) {
            const QString path = QFileInfo(args.value("file").toString()).absoluteFilePath();
            if (args.value("file").toString().isEmpty()) return {{"error", QStringLiteral("Give the board's file: {\"file\": \"/path/Plan.fxboard\"}.")}};
            if (!QFileInfo(path).isFile() && !path.endsWith(QLatin1Char('.') + Board::extension()))
                return {{"error", QStringLiteral("There's no board at %1 (a new one needs the .%2 ending).").arg(path, Board::extension())}};
            m_file = path;
            m_board.reset();
            return {{"result", QJsonObject{{"file", path}, {"new", !QFileInfo(path).isFile()}}}};
        }
        if (!m_board) {
            m_board.reset(new Board);
            if (m_file.isEmpty()) m_file = lastBoard();
            if (!m_file.isEmpty() && QFileInfo(m_file).isFile()) {
                QString error;
                if (!m_board->open(m_file, &error)) {
                    m_board.reset();
                    return {{"error", QStringLiteral("The board %1 can't be opened: %2").arg(m_file, error)}};
                }
            }
        }
        Ai::Context ctx;
        ctx.client = client();
        ctx.live = false;
        ctx.file = m_board->path().isEmpty() ? m_file : m_board->path();
        ctx.style = Element();
        ctx.style.type = Type::Rect;
        const bool changes = Ai::ownStep(tool);
        if (changes) m_board->begin();
        Ai::Reply r = Ai::call(*m_board, tool, args, ctx);
        QJsonObject out;
        if (changes) {
            if (r.changes) {
                m_board->nameStep(QStringLiteral("%1: %2").arg(client(), ctx.step));
                m_board->commit();
            } else {
                m_board->cancel();
            }
        }
        if (r.changes && !save()) out["error"] = QStringLiteral("The change couldn't be saved to %1.").arg(m_file);
        out["result"] = r.result;
        if (!r.error.isEmpty()) out["error"] = r.error;
        if (!r.image.isNull()) out["image"] = pngBase64(r.image);
        return out;
    }

    bool save()
    {
        bool ok;
        if (m_board->path().isEmpty() && !m_file.isEmpty()) {
            // A new board where the AI said
            QDir().mkpath(QFileInfo(m_file).absolutePath());
            QSaveFile f(m_file);
            ok = f.open(QIODevice::WriteOnly) && f.write(m_board->toJson()) >= 0 && f.commit();
            if (ok) {
                QString error;
                auto *again = new Board;
                if (again->open(m_file, &error)) m_board.reset(again);
                else delete again;
            }
        } else {
            ok = m_board->save();
            m_file = m_board->path();
        }
        if (ok) rememberBoard(m_board->path().isEmpty() ? m_file : m_board->path());
        return ok;
    }

    QString m_file, m_client, m_given;
    QScopedPointer<QLocalSocket> m_socket;
    QScopedPointer<Board> m_board;
    int m_seq = 0;
};

QJsonObject openBoardTool()
{
    return {{"name", "open_board"},
            {"title", "Open a board"},
            {"description", "Which board to work on when Whiteboard isn't open: a .fxboard file (a new one is made if it isn't there). "
                            "With Whiteboard open, it opens the file in the window."},
            {"inputSchema", QJsonObject{{"type", "object"},
                                        {"properties", QJsonObject{{"file", QJsonObject{{"type", "string"}, {"description", "the board's path"}}}}},
                                        {"required", QJsonArray{"file"}}}},
            {"annotations", QJsonObject{{"readOnlyHint", false}, {"openWorldHint", false}}}};
}

QJsonObject toolResult(const QJsonObject &reply)
{
    QJsonArray content;
    const QJsonObject result = reply.value("result").toObject();
    const QString error = reply.value("error").toString();
    QString text = error.isEmpty() ? QString() : error + QStringLiteral("\n");
    if (!result.isEmpty()) text += QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));
    if (text.isEmpty()) text = QStringLiteral("Done.");
    content.append(QJsonObject{{"type", "text"}, {"text", text}});
    if (reply.contains("image")) content.append(QJsonObject{{"type", "image"}, {"data", reply.value("image")}, {"mimeType", "image/png"}});
    return {{"content", content}, {"isError", !error.isEmpty()}};
}

void write(FILE *out, const QJsonObject &message)
{
    const QByteArray line = QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';
    std::fwrite(line.constData(), 1, size_t(line.size()), out);
    std::fflush(out);
}

QJsonObject rpcError(const QJsonValue &id, int code, const QString &message)
{
    return {{"jsonrpc", "2.0"}, {"id", id}, {"error", QJsonObject{{"code", code}, {"message", message}}}};
}
}

void prepare(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i) {
        const char *a = argv[i];
        if (!std::strcmp(a, "--mcp") || !std::strcmp(a, "--ai-call") || !std::strcmp(a, "--ai-schema") || !std::strcmp(a, "--ai-skills")) {
            if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
            qputenv("QT_MAC_DISABLE_FOREGROUND_APPLICATION_TRANSFORM", "1");
            return;
        }
    }
}

QList<QCommandLineOption> options()
{
    return {
        QCommandLineOption("mcp", QObject::tr("For AI apps: an MCP server on stdin and stdout (Connect to AI… sets it up)")),
        QCommandLineOption("board", QObject::tr("With --mcp or --ai-call: the board file to change when Whiteboard isn't open"), "file"),
        QCommandLineOption("client", QObject::tr("With --mcp or --ai-call: the AI app's name, shown on the board"), "name"),
        QCommandLineOption("ai-call", QObject::tr("Run one AI tool and print its answer as JSON"), "tool"),
        QCommandLineOption("args", QObject::tr("With --ai-call: the tool's arguments as JSON (- reads them from stdin)"), "json"),
        QCommandLineOption("image", QObject::tr("With --ai-call view_board: save the picture to this PNG"), "file"),
        QCommandLineOption("ai-schema", QObject::tr("Print the AI tools as JSON function definitions")),
        QCommandLineOption("ai-skills", QObject::tr("Write the Agent Skills (SKILL.md) into a folder"), "folder"),
    };
}

int serve(const QString &board, const QString &client, FILE *in, FILE *out)
{
    Session session(board, client);
    if (!client.isEmpty()) session.fixClient(client);
    static const QStringList versions{"2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"};
    QByteArray line;
    char buf[65536];
    while (std::fgets(buf, sizeof buf, in)) {
        line += buf;
        if (!line.endsWith('\n') && !std::feof(in)) continue;   // (a long line, in parts)
        const QByteArray text = line.trimmed();
        line.clear();
        if (text.isEmpty()) continue;
        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(text, &err);
        if (!doc.isObject()) {
            write(out, rpcError(QJsonValue::Null, -32700, QStringLiteral("Not JSON: %1").arg(err.errorString())));
            continue;
        }
        const QJsonObject m = doc.object();
        const QString method = m.value("method").toString();
        const QJsonValue id = m.value("id");
        const bool request = m.contains("id") && !method.isEmpty();
        const QJsonObject params = m.value("params").toObject();
        if (!request) continue;   // notifications (initialized, cancelled) and answers: nothing to say
        QJsonObject result;
        if (method == QLatin1String("initialize")) {
            const QString asked = params.value("protocolVersion").toString();
            session.setClient(niceClient(params.value("clientInfo").toObject()));
            QString instructions = Ai::instructions();
            if (!Policy::instance()->allowAI()) instructions = QString::fromLatin1(kNoAI);
            result = {{"protocolVersion", versions.contains(asked) ? asked : versions[1]},
                      {"capabilities", QJsonObject{{"tools", QJsonObject{{"listChanged", false}}}, {"prompts", QJsonObject{{"listChanged", false}}}}},
                      {"serverInfo", QJsonObject{{"name", "whiteboard"}, {"title", "Zirah Whiteboard"}, {"version", QCoreApplication::applicationVersion()}}},
                      {"instructions", instructions}};
        } else if (method == QLatin1String("ping")) {
            result = {};
        } else if (method == QLatin1String("tools/list")) {
            QJsonArray tools = Ai::tools();
            tools.append(openBoardTool());
            result = {{"tools", tools}};
        } else if (method == QLatin1String("tools/call")) {
            const QString name = params.value("name").toString();
            result = toolResult(session.call(name, params.value("arguments").toObject()));
        } else if (method == QLatin1String("prompts/list")) {
            QJsonArray prompts;
            for (const Ai::Skill &s : Ai::skills())
                prompts.append(QJsonObject{{"name", s.name}, {"title", s.title}, {"description", s.description}});
            result = {{"prompts", prompts}};
        } else if (method == QLatin1String("prompts/get")) {
            const QString name = params.value("name").toString();
            bool found = false;
            for (const Ai::Skill &s : Ai::skills()) {
                if (s.name != name) continue;
                found = true;
                result = {{"description", s.description},
                          {"messages", QJsonArray{QJsonObject{{"role", "user"}, {"content", QJsonObject{{"type", "text"}, {"text", s.body}}}}}}};
            }
            if (!found) {
                write(out, rpcError(id, -32602, QStringLiteral("No prompt is called %1.").arg(name)));
                continue;
            }
        } else if (method == QLatin1String("resources/list")) {
            result = {{"resources", QJsonArray()}};
        } else if (method == QLatin1String("resources/templates/list")) {
            result = {{"resourceTemplates", QJsonArray()}};
        } else {
            write(out, rpcError(id, -32601, QStringLiteral("Whiteboard doesn't know %1.").arg(method)));
            continue;
        }
        write(out, {{"jsonrpc", "2.0"}, {"id", id}, {"result", result}});
    }
    return 0;
}

int runIfAsked(const QCommandLineParser &parser)
{
    if (parser.isSet("mcp")) return serve(parser.value("board"), parser.value("client"), stdin, stdout);
    if (parser.isSet("ai-schema")) {
        QJsonObject schema = Ai::functionSchema();
        QJsonArray fns = schema.value("tools").toArray();
        const QJsonObject open = openBoardTool();
        fns.append(QJsonObject{{"type", "function"},
                               {"function", QJsonObject{{"name", open.value("name")}, {"description", open.value("description")},
                                                        {"parameters", open.value("inputSchema")}}}});
        schema.insert("tools", fns);
        std::fputs(QJsonDocument(schema).toJson().constData(), stdout);
        return 0;
    }
    if (parser.isSet("ai-skills")) {
        const QDir dir(parser.value("ai-skills"));
        for (const Ai::Skill &s : Ai::skills()) {
            dir.mkpath(s.name);
            QSaveFile f(dir.filePath(s.name + QStringLiteral("/SKILL.md")));
            if (!f.open(QIODevice::WriteOnly) || f.write(Ai::skillFile(s).toUtf8()) < 0 || !f.commit()) {
                std::fprintf(stderr, "%s can't be written\n", qPrintable(f.fileName()));
                return 1;
            }
            std::printf("%s\n", qPrintable(f.fileName()));
        }
        return 0;
    }
    if (parser.isSet("ai-call")) {
        QByteArray json = parser.value("args").toUtf8();
        if (json == "-") {
            QFile in;
            if (in.open(stdin, QIODevice::ReadOnly)) json = in.readAll();
        }
        QJsonObject args;
        if (!json.trimmed().isEmpty()) {
            QJsonParseError err;
            const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
            if (!doc.isObject()) {
                std::fprintf(stderr, "--args isn't a JSON object: %s\n", qPrintable(err.errorString()));
                return 2;
            }
            args = doc.object();
        }
        Session session(parser.value("board"), QString());
        session.fixClient(parser.value("client").isEmpty() ? QStringLiteral("Script") : parser.value("client"));
        QJsonObject reply = session.call(parser.value("ai-call"), args);
        reply.remove("id");
        if (reply.contains("image") && parser.isSet("image")) {
            QFile f(parser.value("image"));
            if (f.open(QIODevice::WriteOnly)) f.write(QByteArray::fromBase64(reply.value("image").toString().toLatin1()));
            reply.insert("image", parser.value("image"));
        }
        std::fputs(QJsonDocument(reply).toJson().constData(), stdout);
        return reply.contains("error") && reply.value("result").toObject().isEmpty() ? 1 : 0;
    }
    return -1;
}
}
