#include "aishell.h"
#include "opener.h"
#include "shell.h"

#include <QRegularExpression>
#include <QStandardPaths>

bool AiShell::start(const QStringList &args) const
{
    if (ShellController *s = ShellController::instance()) s->closePanels();
    if (zirah::launchApp(QStringLiteral("org.zirah.Ask"), args)) return true;
    // (a development copy without its desktop file)
    const QString exe = QStandardPaths::findExecutable(QStringLiteral("zirah-ask"));
    return !exe.isEmpty() && zirah::launchDetached(QStringList{exe} + args, QStringLiteral("org.zirah.Ask"));
}

bool AiShell::ask(const QString &question) const
{
    const QString q = question.simplified();
    if (q.isEmpty()) return open();
    return start({QStringLiteral("--"), q.left(2000)});
}

bool AiShell::open() const { return start({}); }

bool AiShell::openHistory() const { return start({QStringLiteral("--history")}); }

void AiShell::stopAsk() const
{
    // Not through start(): the window stays where it is
    const QString exe = QStandardPaths::findExecutable(QStringLiteral("zirah-ask"));
    if (!exe.isEmpty()) zirah::launchDetached({exe, QStringLiteral("--stop")}, QStringLiteral("org.zirah.Ask"));
}

bool AiShell::looksLikeQuestion(const QString &text) const
{
    const QString t = text.simplified();
    if (t.size() < 4 || (!t.contains(u' ') && !t.endsWith(u'?'))) return false;
    if (t.endsWith(u'?')) return true;
    // A question, or something to do ("turn on night light", "set a timer for 5 minutes")
    static const QRegularExpression first(QStringLiteral("^(how|what|why|when|where|who|which|can|should|is|are|do|does|explain|help|please|turn|switch|set|make|"
                                                         "put|open|start|take|lock|mute|unmute|create|change|move|show|restart|remind|wake)\\b"),
                                          QRegularExpression::CaseInsensitiveOption);
    return first.match(t).hasMatch();
}
