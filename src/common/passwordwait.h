#pragma once
// How long a D-Bus call may wait for a person at the administrator's password
// prompt (the shell's polkit agent). polkit itself never gives up on a prompt,
// so the service's own wait is the limit: past it the service withdraws the
// prompt (CancelCheckAuthorization) and answers "Not allowed.". Callers wait a
// minute longer, so the service always answers first and a slow password is
// never lost to the caller's own timeout ("The update service didn't answer"
// while the prompt was still up: the end-to-end test's first Go back took six
// minutes in an emulated computer, past the five both sides allowed then).
// Used by zirah-updated, zirah-securityd and Control Panel.
namespace ZirahPassword {
constexpr int kServiceWaitMs = 30 * 60 * 1000;               // a service waiting for polkit
constexpr int kCallerWaitMs = kServiceWaitMs + 60 * 1000;    // a caller waiting for the service
}
