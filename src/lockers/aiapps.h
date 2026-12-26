#pragma once
// "Set up in the box's AI apps" (Lockers, 0.9.8: the Calculator for AI tools):
// Zirah's own MCP entry for the Calculator (zirah-calculator-mcp, the box's
// end of its door) and its skill, written into each ticked app's own settings
// in the box's home folder, and taken out again when unticked. Everything
// else in those files stays as it was, byte for byte.
//
//   Claude (app and Claude Code)  .config/Claude/claude_desktop_config.json   "mcpServers"
//                                 .claude.json                                "mcpServers" (Claude Code's own)
//                                 .claude/skills/zirah-calculator/SKILL.md
//   ChatGPT and Codex             .codex/config.toml                          [mcp_servers.zirah-calculator]
//                                 .agents/skills/zirah-calculator/SKILL.md
//   Kiro                          .kiro/settings/mcp.json                     "mcpServers"
//                                 .kiro/skills/zirah-calculator/SKILL.md
//
// The skill is a link to the copy the box's doors put in the box
// (/usr/local/share/zirah/skills/calculator/SKILL.md), so it is always the
// Calculator's own.
//
// The box's home is the box's: anything in it may be a link planted to make
// Zirah write elsewhere. So every folder is opened one at a time without
// following links, from the home folder's own descriptor; a file is read only
// when it is a plain file of the person's with one name; and a change is
// written to a new file beside it, then put in its place. A file that isn't
// what Zirah can read safely (not plain JSON, a link, too big) is left alone,
// and the person is told.
#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace lockers::aiapps
{
inline constexpr const char *kEntry = "zirah-calculator";
inline constexpr const char *kCommand = "/usr/local/bin/zirah-calculator-mcp";
inline constexpr const char *kSkillTarget = "/usr/local/share/zirah/skills/calculator/SKILL.md";

/** {claude, codex, kiro}: whether Zirah's entry is in that app's settings in this box home. */
QVariantMap look(const QString &home);
/** {claude, codex, kiro}: whether that app has been in this box home (its own folder or settings
 *  file there, a real one of the person's, not a link): the box page shows the Calculator then. */
QVariantMap found(const QString &home);
/** Zirah's entry into the apps ticked ({claude, codex, kiro}: true), out of those unticked
 *  (false); others aren't touched. Returns what couldn't be done, in plain words (empty: all done). */
QStringList apply(const QString &home, const QVariantMap &ticks);

// ---- the pieces (tests/tst_aiapps.cpp) ----
/** JSON text with member `name` of the top-level object `servers` set to `value` (on) or
 *  taken out (off); the rest exactly as it was. Empty text: a new file. A null result (and why)
 *  when the text isn't a JSON object Zirah can change safely. */
QByteArray spliceJson(const QByteArray &text, const QString &servers, const QString &name, const QJsonObject &value, bool on, QString *why);
/** Codex's config.toml with Zirah's [mcp_servers.zirah-calculator] table (and those under
 *  it) put in (on) or taken out (off). Null (and why) when it has the Calculator some other way. */
QByteArray spliceToml(const QByteArray &text, bool on, QString *why);
/** Whether Zirah's entry is there. */
bool hasJsonEntry(const QByteArray &text, const QString &servers, const QString &name);
bool hasTomlEntry(const QByteArray &text);
}
