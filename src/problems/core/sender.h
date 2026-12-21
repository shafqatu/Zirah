// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Talking to the receiver, through the only part that goes online:
// /usr/libexec/zirah-problems-send, behind zirah-seal's walls (no files of
// yours, no session bus; the firewall lets it reach the receiver only). It
// takes one request as JSON on its standard input and answers on its output.
// Everything here waits for the answer: call it from the agent, or from a
// thread of its own in a window.
#include <QJsonObject>
#include <QString>

namespace problems
{
struct Answer {
    bool ok = false;
    QString error;            // offline (try later) | refused (the receiver won't take it) | failed | off
    QJsonObject data;         // the receiver's answer
};

/** {op: send | status | delete, …} → the answer (ZIRAH_PROBLEMS_SEND points tests elsewhere) */
Answer callSender(const QJsonObject &request, int ms = 40000);

/** Sends one waiting report and keeps what came of it: sent (its number and
 *  key), still waiting (offline), or refused. */
Answer sendOne(QJsonObject &report);
/** Everything waiting, oldest first; how many went. *offline: the receiver couldn't be reached. */
int sendWaiting(bool *offline = nullptr);
/** Once a day: how the sent ones are (read, fixed in a version, gone), by their numbers only */
bool checkStatus(bool evenIfDone = false);
/** Asks the receiver to delete a sent report with its key, then forgets it here */
Answer askDelete(const QString &id);
}
