#pragma once
// Is the printer still the one zirah-remote-printer made (printer.cpp)? Each
// job's printer, as cupsd says it is when the job comes: an administrator's
// program can change any printer over IPP (CUPS-Add-Modify-Printer) without a
// password, and a printer anyone may print to, or one that prints elsewhere,
// is no longer this person's. Plain, so the tests check it
// (src/remotedesktop/tests).
#include <string>
#include <vector>

namespace zrp
{
// What cupsd says of the printer (Get-Printer-Attributes)
struct QueueSeen
{
    std::string uri;                   // device-uri
    std::string policy;                // printer-op-policy
    std::vector<std::string> allowed;  // requesting-user-name-allowed (none: anyone)
    int shared = -1;                   // printer-is-shared: 1, 0, or -1 when cupsd didn't say
};

// What changed since it was made, or nullptr when nothing did: it prints to
// @uri, with the "authenticated" policy (a job needs its account), for @user
// alone, and isn't shared
inline const char *queueChanged(const QueueSeen &q, const std::string &uri, const std::string &user)
{
    if (q.uri != uri) return "device-uri";
    if (q.policy != "authenticated") return "printer-op-policy";
    if (q.allowed.size() != 1 || q.allowed.front() != user) return "requesting-user-name-allowed";
    if (q.shared != 0) return "printer-is-shared";
    return nullptr;
}
}
