// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Wrong tries at remote desktop's door (remotedesktop.cpp): wrong passwords,
// and wrong six numbers of a second step, from other computers. Who they're
// counted against, and when sign-ins stop for ten minutes. Only plain rules
// here, so tests/tst_remotetries.cpp can check them.
//
//   - Each paired app, by its key (the one TLS proved): 5 wrong in ten
//     minutes, whichever way it came, then that app is ignored for ten.
//   - Straight to this computer (UDP, or TCP 443): also by where it came
//     from, an IPv4 address or an IPv6 /64 (as the line counts places: one
//     computer can have a whole /64), 5 in ten minutes, then that place is
//     ignored for ten.
//   - Through the relay (CONTRACT.md "Through a relay"): the address is only
//     what the relay says, and one that's taken over can say any, so nothing
//     is counted by it. All that comes through the relay shares one count
//     instead: 20 wrong in ten minutes, then no sign-ins through the relay
//     for ten (each app's own 5 still hold).
//   - 3 a connection is remotedesktop.cpp's own count.
#include <QHash>
#include <QHostAddress>
#include <QList>
#include <QString>

#include <algorithm>

namespace remotetries {

constexpr int kEach = 5;            // from one app, or one place, in ten minutes
constexpr int kThroughRelay = 20;   // all of them through the relay, in ten minutes
constexpr qint64 kWindow = 600;     // seconds a wrong one counts for
constexpr qint64 kIgnored = 600;    // seconds ignored after too many

// Where a connection straight here came from, as wrong tries count it: an
// IPv4 address (one written as IPv6 too), or an IPv6 address's /64
inline QString placeOf(const QString &address)
{
    const QHostAddress a(address);
    if (a.isNull()) return address;
    bool four = false;
    const quint32 v4 = a.toIPv4Address(&four);
    if (four) return QHostAddress(v4).toString();
    Q_IPV6ADDR six = a.toIPv6Address();
    for (int i = 8; i < 16; ++i) six[i] = 0;
    return QHostAddress(six).toString() + QStringLiteral("/64");
}

// Whom a connection's wrong tries count against
struct Who {
    QString key;     // the app's key (its id)
    QString place;   // placeOf its address, straight here; "" through the relay
    bool relay = false;
};

inline Who who(const QString &key, const QString &address, bool throughRelay)
{
    return Who{key, throughRelay ? QString() : placeOf(address), throughRelay};
}

class Tries
{
public:
    // Ignored now: the app, where it came from (straight here), or all that
    // comes through the relay
    bool ignored(const Who &w, qint64 now) const
    {
        if (m_keyUntil.value(w.key) > now) return true;
        return w.relay ? m_relayUntil > now : m_placeUntil.value(w.place) > now;
    }

    // A wrong one at NOW: how many more may come before it's ignored (0: it
    // is, once ignore() is called)
    int wrong(const Who &w, qint64 now)
    {
        if (m_key.size() + m_place.size() > 1024) tidy(now);
        int left = kEach - add(m_key[w.key], now);
        if (w.relay) left = std::min(left, kThroughRelay - add(m_relay, now));
        else left = std::min(left, kEach - add(m_place[w.place], now));
        return std::max(0, left);
    }

    // Too many: the app is ignored for ten minutes from NOW, and so is where
    // it came from straight here. Through the relay, once all that came
    // through it is too many, sign-ins through it stop for ten minutes too:
    // true then
    bool ignore(const Who &w, qint64 now)
    {
        m_keyUntil.insert(w.key, now + kIgnored);
        m_key.remove(w.key);
        if (!w.relay) {
            m_placeUntil.insert(w.place, now + kIgnored);
            m_place.remove(w.place);
            return false;
        }
        prune(m_relay, now);
        if (m_relay.size() < kThroughRelay) return false;
        m_relayUntil = now + kIgnored;
        m_relay.clear();
        return true;
    }

    // Right (the password, and the six numbers when they're asked): the
    // app's wrong ones and its place's are forgotten. Never the relay's:
    // someone else's right password through it doesn't make room for more
    void right(const Who &w)
    {
        m_key.remove(w.key);
        if (!w.relay) m_place.remove(w.place);
    }

private:
    static void prune(QList<qint64> &times, qint64 now)
    {
        times.erase(std::remove_if(times.begin(), times.end(), [now](qint64 t) { return now - t >= kWindow; }), times.end());
    }

    // One more at NOW: how many in the last ten minutes
    static int add(QList<qint64> &times, qint64 now)
    {
        prune(times, now);
        times.append(now);
        return int(times.size());
    }

    // (what has run out goes, so nobody fills these with apps or places)
    void tidy(qint64 now)
    {
        for (QHash<QString, QList<qint64>> *h : {&m_key, &m_place})
            for (auto it = h->begin(); it != h->end();) {
                prune(*it, now);
                it = it->isEmpty() ? h->erase(it) : std::next(it);
            }
        for (QHash<QString, qint64> *h : {&m_keyUntil, &m_placeUntil})
            for (auto it = h->begin(); it != h->end();) it = *it <= now ? h->erase(it) : std::next(it);
    }

    QHash<QString, QList<qint64>> m_key, m_place;   // the wrong ones: app key → when, place → when
    QList<qint64> m_relay;                          // all through the relay → when
    QHash<QString, qint64> m_keyUntil, m_placeUntil;
    qint64 m_relayUntil = 0;
};

}   // namespace remotetries
