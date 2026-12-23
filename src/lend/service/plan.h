#pragma once
// Lend it safely (../CONTRACT.md): what the owner chose on the Lend sheet, and
// the walls that follow from it. Plain values, no system calls: tested in
// tests/tst_lend.cpp.
#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace lend
{
constexpr uint kFirstUid = 59000;   // zlent0: every lending that isn't a kept desktop
constexpr uint kLastUid = 59099;    // zlent99
inline bool isLentUid(uint uid) { return uid >= kFirstUid && uid <= kLastUid; }
// A person: an account of someone who lives here (not a system account, not a lent one)
inline bool isPerson(uint uid) { return uid >= 1000 && uid < 60000 && !isLentUid(uid); }
QString accountFor(uint uid);   // zlent0 … zlent99

struct Switches
{
    bool internet = true;       // the internet at all
    bool homeDevices = false;   // printers, TVs, other computers at home (the local network)
    bool wifi = true;           // "Use my Wi-Fi": off keeps them off the owner's saved Wi-Fi
    bool installs = true;       // apps they install (into their own space only)
    bool tests = false;         // Others: the Doctor's hardware tests
    bool addons = false;        // Others: Zirah-signed driver add-ons
    bool firmware = false;      // Others: firmware updates
};

struct Plan
{
    QString kind;      // friend | child | partner | others
    QString preset;    // others: "repair" or ""
    QString name;      // as the owner typed it ("Alex")
    qint64 until = 0;  // unix seconds; 0: until the owner takes it back
    Switches sw;
    QStringList sites; // child: the only sites
    QString share;     // partner: an absolute path, a folder of the owner's to look at
    bool keep = false; // partner: keep their desktop for next time
    QString keptId;    // partner: the kept desktop to lend again
    QString note;      // others: a note shown to them

    // Start's a{sv}, checked; @why says what's wrong when the result is empty (kind "")
    static Plan from(const QVariantMap &m, qint64 now, QString *why);
    QJsonObject toJson() const;
    static Plan fromJson(const QJsonObject &o);
    bool valid() const { return !kind.isEmpty(); }
};

// A name for the account's GECOS field and the faces: trimmed, 1–40 characters,
// no control characters, colons or commas; "" when it isn't one
QString cleanName(const QString &name);
// The first word of a full name ("Sam Lee" → "Sam"), for "Sam’s Photos"
QString firstName(const QString &full);

// A child's sites as host names (lower case, no scheme, path or port; with the
// helpers a well-known site needs, youtube.com's video servers)
QStringList siteHosts(const QStringList &sites);
// The hosts as one OpenSnitch regexp on dest.host: the host or any name under it
QString sitesRegexp(const QStringList &hosts);

// The firewall's table for the lent accounts (nft -f input)
struct WallSpec
{
    bool internet = true, homeDevices = false, wifi = true;
    QStringList wifiIfaces;   // the Wi-Fi's interfaces (for "Use my Wi-Fi" off)
    // The networks this computer is on (routes without a gateway): home
    // networks with public addresses, IPv6's global /64 above all
    QStringList onLink4, onLink6;
};
QByteArray nftScript(const WallSpec &w);
// A network as nft writes it ("192.168.1.0/24", "2a01:db8:1:2::/64"), or "" when it isn't one
QString cleanPrefix(const QString &prefix, bool v6);
constexpr const char *kTable = "zirah_lend";
constexpr quint32 kConnMark = 0x4c454e44;   // "LEND"

// A 4–8 digit PIN, or "" for none; false for anything else
bool validPin(const QByteArray &pin);
}
