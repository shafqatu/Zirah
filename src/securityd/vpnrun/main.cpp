// SPDX-License-Identifier: GPL-3.0-or-later
// ferrix-vpn-run: the kinds of VPN that need more than systemd-networkd or
// OpenVPN (runner.h). Four programs in one file:
//   ferrix-vpn-run ID          one VPN (ferrix-vpn-run@ID.service)
//   ferrix-vpn-run --gateway   its half that talks to a company's gateway,
//                              without rights (gateway.h); fd 3 is the other half
//   ferrix-vpn-run --probe A   which kind of VPN answers at A (probe.h), as the person
//   ferrix-vpn-run --ping      how far servers are, as the person
//   ferrix-vpn-run --lookup H  a server's address now, past the kill switch
//                              (ferrix-vpn-lookup@.service; the answer is in vpn-ip.json)
//   ferrix-vpn-run --cleanup   after one stopped, however it did
//   ferrix-vpn-hook            (the same file) strongSwan's and pppd's script
#include "../tools.h"
#include "gateway.h"
#include "names.h"
#include "probe.h"
#include "runner.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSocketNotifier>

#include <csignal>
#include <fcntl.h>
#include <unistd.h>

namespace {
int s_pipe[2] = {-1, -1};
void onStop(int) { const char c = 1; [[maybe_unused]] const ssize_t n = ::write(s_pipe[1], &c, 1); }
}   // namespace

int main(int argc, char **argv)
{
    if (QFileInfo(QString::fromLocal8Bit(argv[0])).fileName() == QLatin1String("ferrix-vpn-hook")) return runHook(argc, argv);
    const QByteArray what = argc > 1 ? argv[1] : "";
    if (what == "--gateway") return runGateway(3);
    if (what == "--ping") return runPing();
    QCoreApplication app(argc, argv);
    if (what == "--probe" && argc > 2) return runProbe(QString::fromLocal8Bit(argv[2]));
    if (::geteuid() != 0) { qWarning("ferrix-vpn-run: run by Ferrix's security service"); return 1; }
    if (what == "--cleanup") { tunnel::undo(); return 0; }
    if (what == "--lookup" && argc > 2) {
        const QString host = QString::fromLocal8Bit(argv[2]);
        const QString ip = vpnnames::lookUp(host, Runner::mark);
        return tools::writeFile(QStringLiteral("/run/ferrix-security/vpn-ip.json"), QJsonDocument(QJsonObject{{"host", host}, {"ip", ip}}).toJson(QJsonDocument::Compact), 0600) ? 0 : 1;
    }
    static const QRegularExpression id(QStringLiteral("^[0-9a-f]{10}$"));
    if (!id.match(QString::fromLatin1(what)).hasMatch()) return 1;

    // (A handler and a pipe, not a blocked signal: the programs this one starts
    // would inherit the block and never hear "stop")
    if (::pipe2(s_pipe, O_CLOEXEC | O_NONBLOCK) != 0) return 1;
    ::signal(SIGPIPE, SIG_IGN);
    ::signal(SIGTERM, onStop);
    ::signal(SIGINT, onStop);
    Runner r(QString::fromLatin1(what));
    QSocketNotifier stop(s_pipe[0], QSocketNotifier::Read);
    QObject::connect(&stop, &QSocketNotifier::activated, &r, [&r, &stop] { stop.setEnabled(false); r.stop(); });
    if (!r.start()) return 1;
    return app.exec();
}
