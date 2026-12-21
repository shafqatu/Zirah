#pragma once
// Connect to AI…: puts Whiteboard's MCP server (mcpserver.h) into the AI apps on
// this computer, and its Agent Skills where an app reads them, with one click;
// and takes them out again. Only the user's own settings files are changed,
// and only Whiteboard's entry in them ("whiteboard"); the rest is kept.
//
//   app            MCP servers                                     skills
//   Claude         ~/Library/Application Support/Claude/           (in Claude's settings;
//                  claude_desktop_config.json   (Mac only)          the server brings its own)
//   Claude Code    ~/.claude.json                                  ~/.claude/skills
//   Codex          ~/.codex/config.toml [mcp_servers.whiteboard]   ~/.agents/skills
//   Kiro           ~/.kiro/settings/mcp.json                       ~/.kiro/skills
//   Cursor         ~/.cursor/mcp.json
//   VS Code        Code/User/mcp.json ("servers")
//   Windsurf       ~/.codeium/windsurf/mcp_config.json
//   LM Studio      ~/.lmstudio/mcp.json  (local Llama, Qwen, Gemma… models)
//   Gemini CLI     ~/.gemini/settings.json
// Other app…: the lines to paste, and `Whiteboard --ai-schema` for function calling.
// ChatGPT's app reaches only servers on the internet, which would put the board
// online: Whiteboard doesn't, and points to Codex, OpenAI's app on this computer.
// On Zirah, only apps there are for Linux.
#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace Wb
{
class AiConnect : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Whiteboard has one: WhiteboardApp.aiApps")
    // [{id, name, found, added, skills, note, where}]: the apps there are, found ones first
    Q_PROPERTY(QVariantList apps READ apps NOTIFY appsChanged)
    Q_PROPERTY(QString command READ command CONSTANT)     // what AI apps start
    Q_PROPERTY(bool allowed READ allowed NOTIFY appsChanged)

  public:
    explicit AiConnect(QObject *parent = nullptr);
    QVariantList apps() const { return m_apps; }
    QString command() const;
    bool allowed() const;

    Q_INVOKABLE void refresh();
    // Whiteboard into the app (and its skills): an empty string, or what went wrong
    Q_INVOKABLE QString add(const QString &id);
    Q_INVOKABLE QString remove(const QString &id);
    // For apps not listed: {mcp: the JSON most apps take, toml: Codex's, command, schema: the --ai-schema line}
    Q_INVOKABLE QVariantMap snippets() const;
    Q_INVOKABLE void copy(const QString &text) const;

  signals:
    void appsChanged();

  private:
    QVariantList m_apps;
};
}
