#pragma once
// Which set of add-ons a process sees in /usr.
//
// systemd-sysext merges add-ons by laying an overlay ("sysext") over /usr.
// When the set changes while Ferrix runs (an add-on with Live=yes), the new
// overlay takes the old one's place for the system and everything started from
// then on. A service that was running already and has a mount namespace of its
// own (most do: PrivateTmp, ProtectHome…) gets the new one *under* the old
// one it was started with, and goes on seeing the old set until the next
// start. (Found on 20 Dec 2026: on a computer with an NVIDIA or any other
// add-on, Tailscale came and joined, and Control Panel went on offering to
// get it, because neither ferrix-updated nor ferrix-securityd could see it.)
#include <QByteArray>
#include <QHash>
#include <QList>

namespace usrsets {

// Is the set on top of /usr one that was overtaken: a sysext overlay laid
// on another? (The text of /proc/PID/mountinfo.)
inline bool overtaken(const QByteArray &mountinfo)
{
    struct Mount { QByteArray parent; bool set = false; };
    QHash<QByteArray, Mount> usr;   // by mount number
    for (const QByteArray &line : mountinfo.split('\n')) {
        const QList<QByteArray> f = line.split(' ');
        const qsizetype dash = f.indexOf("-");
        if (dash < 6 || dash + 2 >= f.size() || f[4] != "/usr") continue;
        usr.insert(f[0], {f[1], f[dash + 1] == "overlay" && f[dash + 2] == "sysext"});
    }
    for (auto it = usr.cbegin(); it != usr.cend(); ++it) {
        bool top = true;
        for (const Mount &m : usr) top = top && m.parent != it.key();
        if (top) return it->set && usr.value(it->parent).set;
    }
    return false;
}

}   // namespace usrsets
