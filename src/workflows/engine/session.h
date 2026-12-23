#pragma once
// The runner's own Session (actions.h): what boxes ask of the rest of Zirah,
// over the session bus or by starting Zirah's own programs.
//
//   ask              the agent's small windows (org.zirah.WorkflowsAgent1.Ask):
//                    {kind: text | choose | pick | show | confirm, title, question, …}
//   clipboard.get    the shell's clipboard (org.zirah.Shell.Clipboard Text / SetText)
//   clipboard.set
//   shell.do         the shell's settings, as the professor changes them (ProfessorDo)
//   open             a file, folder or link through zirah-open; an app through the
//                    shell; Terminal in a folder as an app of its own (systemd --user)
//   mail             Mail with an email to check (the Email portal: never sent from here)
//   nearby           Nearby Share with the files, which asks who to
//   download         Zirah Downloads, which asks on its own card
//   backup           Zirah Backup, now (as Control Panel › Backup's Back up now)
//   audio            Zirah Audio (MPRIS), or a file in it
//   box              Lockers: start or stop a box, by name (only Lockers' own)
//   ai               the professor on this computer (org.zirah.AI1, purposes workflows-*)
//   web              zirah-workflow-web, which sends only to addresses allowed for the workflow
#include "actions.h"

#include <functional>

namespace wf
{
class RunnerSession : public Session
{
public:
    explicit RunnerSession(std::function<bool()> cancelled) : m_cancelled(std::move(cancelled)) {}
    QJsonObject call(const QString &what, const QJsonObject &args) override;

private:
    std::function<bool()> m_cancelled;
};
}
