#pragma once
// zirah-open for the sealed apps (src/seal). Inside their walls there's no
// session bus, so zirah-open run there (by askopener.h, as always) hands the
// request on: to the zirah-open systemd --user starts for each connection on
// $XDG_RUNTIME_DIR/zirah-open/socket (zirah-open.socket, Accept=yes; the
// sealed apps see that socket and nothing else of systemd's). That one checks
// who asks, then the request as always (opencheck.h), and answers.
//
// Who may ask there: the zirah-open program itself (its executable), run by
// one of the sealed apps (the parent's executable and its AppArmor profile);
// a request for the printers page from any of them (it passes nothing on).
// Which app asked goes on with the request (Request::caller): scanning's
// requests are each for one app only (Zirah Reader's scan-into, Zirah Scan's
// scanned, main.cpp).
// Told by SO_PEERCRED and SO_PEERPIDFD, the process still alive after its
// details were read, so its number wasn't reused meanwhile.
//
// One JSON line each way: {"args": [...], "token": "..."} and
// {"code": n, "error": "...", "out": "..."}.
#include <QString>
#include <QStringList>

namespace zirahopen
{
struct Outcome
{
    int code = 0;    // main.cpp's exit codes
    QString error;   // one line for the person
    QString out;     // --dry-run's lines
};

/** $XDG_RUNTIME_DIR/zirah-open/socket, by the user's number. */
QString relaySocketPath();

/** Inside the walls: send the request, wait for the answer (20 s). */
Outcome forward(const QStringList &args, const QString &activationToken);

struct Request
{
    QStringList args;
    QString token;
    QString caller;   // the app that asked ("zirah-reader"), for the journal and the requests of one app only; never "" once checked
    QString error;    // refused before looking at the request: why
};

/** The server's side: read the request on @p fd and check who sent it. */
Request receive(int fd);
void reply(int fd, const Outcome &outcome);
}
