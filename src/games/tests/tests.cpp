// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-games' parts on their own: AreWeAntiCheatYet's list as shipped, the
// controllers on a made-up /sys, which game plays among a launcher's
// processes, and how a game starts (its X screen, the NVIDIA card).
#include "anticheat.h"
#include "detect.h"
#include "gamelaunch.h"
#include "pads.h"
#include "xscreen.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace zirah::games;

class GamesTests : public QObject
{
    Q_OBJECT

    static void put(const QString &path, const QByteArray &text)
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(text);
    }
    static void link(const QString &target, const QString &at)
    {
        QDir().mkpath(QFileInfo(at).absolutePath());
        QVERIFY(QFile::link(target, at));
    }

    // A pad: /sys/devices/…/inputN with its buttons and sticks, its eventN,
    // and (maybe) the pad's own battery beside it
    static void pad(const QString &root, const QString &device, int n, const QByteArray &name, const QByteArray &vendor,
                    const QByteArray &bus, int battery, const QByteArray &status, bool rumble = true)
    {
        const QString input = root + device + QStringLiteral("/input/input%1").arg(n);
        put(input + "/name", name + "\n");
        put(input + "/id/vendor", vendor + "\n");
        put(input + "/id/bustype", bus + "\n");
        put(input + "/uniq", "aa:bb:cc:dd:ee:ff\n");
        // BTN_SOUTH (0x130) is bit 304: in word 4 of the 64-bit words (listed highest first), bit 48
        put(input + "/capabilities/key", "7fff000000000000 0 0 0 0\n");
        put(input + "/capabilities/abs", "3003f\n");
        put(input + "/capabilities/ev", "20001b\n");   // EV_SYN, EV_KEY, EV_ABS, EV_MSC, EV_FF
        put(input + "/capabilities/ff", rumble ? "107030000 0\n" : "0\n");
        put(input + QStringLiteral("/event%1/dev").arg(n), "13:64\n");
        link(input, root + QStringLiteral("/sys/class/input/input%1").arg(n));
        if (battery >= 0) {
            const QString ps = root + device + QStringLiteral("/power_supply/pad_battery_%1").arg(n);
            put(ps + "/scope", "Device\n");
            put(ps + "/capacity", QByteArray::number(battery) + "\n");
            put(ps + "/status", status + "\n");
            link(ps, root + QStringLiteral("/sys/class/power_supply/pad_battery_%1").arg(n));
        }
    }

  private slots:
    void listAsShipped()
    {
        AntiCheatList list(QStringLiteral(ZIRAH_GAMES_DATA "/anticheat.json"));
        QVERIFY(list.loaded());
        QVERIFY(list.size() > 1000);
        QCOMPARE(list.date(), QStringLiteral("2026-12-18"));
        // Each of the list's words, from a game of each
        const AntiCheatGame *denied = list.bySteam(QStringLiteral("1172470"));
        QVERIFY(denied);
        QCOMPARE(denied->name, QStringLiteral("Apex Legends"));
        QCOMPARE(AntiCheatList::verdict(denied), Verdict::Refused);
        QVERIFY(AntiCheatList::warnAtStart(denied));
        QCOMPARE(AntiCheatList::verdict(list.bySteam(QStringLiteral("624910"))), Verdict::Blocked);
        QCOMPARE(AntiCheatList::verdict(list.bySteam(QStringLiteral("282800"))), Verdict::Plays);
        QVERIFY(!AntiCheatList::warnAtStart(list.bySteam(QStringLiteral("282800"))));
        QCOMPARE(AntiCheatList::verdict(list.bySteam(QStringLiteral("714010"))), Verdict::PlaysThroughProton);
        QCOMPARE(AntiCheatList::verdict(list.bySteam(QStringLiteral("753650"))), Verdict::NotYet);
        QVERIFY(!list.bySteam(QStringLiteral("1")));
        QCOMPARE(AntiCheatList::verdict(nullptr), Verdict::Unknown);
        // Names, folded; the closest first
        QCOMPARE(AntiCheatList::fold(QStringLiteral("Halo: The Master Chief Collection™")), QStringLiteral("halo the master chief collection"));
        QVERIFY(list.byName(QStringLiteral("apex   LEGENDS")));
        const auto found = list.search(QStringLiteral("apex"));
        QVERIFY(!found.isEmpty());
        QCOMPARE(found.first()->name, QStringLiteral("Apex Legends"));
        QVERIFY(list.search(QString()).isEmpty());
        const QVariantMap m = AntiCheatList::toMap(denied);
        QCOMPARE(m.value("verdict").toString(), QStringLiteral("refused"));
        QVERIFY(m.value("warn").toBool());
        // Playing, but only as a note says; and a note asking for a newer Linux than this one
        const AntiCheatGame *fortnite = list.byName(QStringLiteral("Fortnite"));
        QVERIFY(fortnite);
        QCOMPARE(fortnite->status, QStringLiteral("Running"));
        QCOMPARE(AntiCheatList::kernelNumber(QStringLiteral("6.12.57+deb13-arm64")), 6012);
        QCOMPARE(AntiCheatList::kernelNeeded(fortnite->note), 7003);
        QCOMPARE(AntiCheatList::verdict(fortnite, QStringLiteral("6.12.57+deb13-arm64")), Verdict::Blocked);
        QVERIFY(AntiCheatList::warnAtStart(fortnite, QStringLiteral("6.12.57+deb13-arm64")));
        QCOMPARE(AntiCheatList::verdict(fortnite, QStringLiteral("7.4.1")), Verdict::Depends);
        QCOMPARE(AntiCheatList::toMap(fortnite, QStringLiteral("7.4.1")).value("verdict").toString(), QStringLiteral("depends"));
        QVERIFY(!AntiCheatList::warnAtStart(fortnite, QStringLiteral("7.4.1")));
        QCOMPARE(AntiCheatList::verdict(list.byName(QStringLiteral("Dauntless"))), Verdict::Depends);            // "Requires workaround"
        QCOMPARE(AntiCheatList::verdict(list.byName(QStringLiteral("Killing Floor 3"))), Verdict::Depends);      // "Unreleased, Speculative"
        QCOMPARE(AntiCheatList::verdict(list.byName(QStringLiteral("Halo Infinite"))), Verdict::Depends);        // Supported, "Requires Patched Mesa"
        QCOMPARE(AntiCheatList::verdict(list.byName(QStringLiteral("Genshin Impact"))), Verdict::PlaysThroughProton);   // "Needed … prior to 3.5"
        QCOMPARE(AntiCheatList::verdict(list.byName(QStringLiteral("Blazing Sails"))), Verdict::PlaysThroughProton);    // "Required EAC files exist"
        QCOMPARE(AntiCheatList::verdict(list.byName(QStringLiteral("Dead By Daylight"))), Verdict::Plays);
        // Epic's games by their slug, in any case (Heroic's legendary launches Fortnite as "Fortnite")
        QCOMPARE(list.byEpic(QStringLiteral("Fortnite")), fortnite);
        QVERIFY(!list.byEpic(QStringLiteral("{'namespace': 'fn', 'slug': 'fortnite'}")));
    }

    void listRefusesWhatIsntOne()
    {
        QTemporaryDir dir;
        put(dir.filePath("bad.json"), "not json");
        QVERIFY(!AntiCheatList(dir.filePath("bad.json")).loaded());
        QVERIFY(!AntiCheatList(dir.filePath("none.json")).loaded());
    }

    void padsOnAMadeUpSys()
    {
        QTemporaryDir dir;
        const QString root = dir.path();
        pad(root, "/sys/devices/pci0000:00/usb1/1-2/1-2:1.0", 3, "Microsoft X-Box One pad", "045e", "0003", -1, "");
        pad(root, "/sys/devices/pci0000:00/bluetooth/hci0/0005:054C:0CE6.0001", 7, "DualSense Wireless Controller", "054c", "0005", 12, "Discharging");
        pad(root, "/sys/devices/virtual/input", 9, "Steam Virtual Gamepad", "28de", "0006", -1, "", false);
        // A keyboard: no gamepad buttons
        const QString kb = root + "/sys/devices/platform/i8042/serio0/input/input1";
        put(kb + "/name", "AT Translated Set 2 keyboard\n");
        put(kb + "/capabilities/key", "402000000 3803078f800d001 feffffdfffefffff fffffffffffffffe\n");
        put(kb + "/capabilities/abs", "0\n");
        put(kb + "/capabilities/ev", "120013\n");
        link(kb, root + "/sys/class/input/input1");

        const QList<Pad> pads = listPads(root);
        QCOMPARE(pads.size(), 3);
        const auto byName = [&](const QString &n) -> const Pad * {
            for (const Pad &p : pads) if (p.name == n) return &p;
            return nullptr;
        };
        const Pad *xbox = byName(QStringLiteral("Microsoft X-Box One pad"));
        QVERIFY(xbox);
        QCOMPARE(xbox->kind, QStringLiteral("xbox"));
        QCOMPARE(xbox->bus, QStringLiteral("usb"));
        QCOMPARE(xbox->battery, -1);
        QVERIFY(xbox->rumble);
        QVERIFY(!xbox->made);
        QCOMPARE(xbox->event, QStringLiteral("/dev/input/event3"));
        const Pad *ds = byName(QStringLiteral("DualSense Wireless Controller"));
        QVERIFY(ds);
        QCOMPARE(ds->kind, QStringLiteral("playstation"));
        QCOMPARE(ds->bus, QStringLiteral("bluetooth"));
        QCOMPARE(ds->battery, 12);
        QCOMPARE(ds->charge, QStringLiteral("discharging"));
        const Pad *steam = byName(QStringLiteral("Steam Virtual Gamepad"));
        QVERIFY(steam);
        QVERIFY(steam->made);
        QCOMPARE(steam->battery, -1);
        QCOMPARE(padsToList(pads).size(), 3);
    }

    void gamesAmongTheirLaunchers()
    {
        // Steam: the reaper of the game, not Steam's own tools
        QList<Proc> steam{{10, {QStringLiteral("/app/bin/steam")}},
                          {11, {QStringLiteral("/home/u/.local/share/Steam/ubuntu12_32/reaper"), QStringLiteral("SteamLaunch"), QStringLiteral("AppId=1493710"), QStringLiteral("--")}},
                          {12, {QStringLiteral("/home/u/.local/share/Steam/ubuntu12_32/reaper"), QStringLiteral("SteamLaunch"), QStringLiteral("AppId=282800"), QStringLiteral("--"),
                                QStringLiteral("/home/u/game/run.sh"), QStringLiteral("AppId=1")}}};
        Playing p = gameAmong(QStringLiteral("com.valvesoftware.Steam"), steam);
        QVERIFY(p.valid());
        QCOMPARE(p.steamAppId, QStringLiteral("282800"));
        QCOMPARE(p.key, QStringLiteral("steam:282800"));
        QCOMPARE(p.pid, 12);
        QVERIFY(!gameAmong(QStringLiteral("com.valvesoftware.Steam"), {{1, {QStringLiteral("steam")}}}).valid());
        QVERIFY(!gameAmong(QStringLiteral("com.valvesoftware.Steam"), {{1, {QStringLiteral("reaper"), QStringLiteral("AppId=5")}}}).valid());
        // Heroic: Epic's, GOG's, Amazon's
        p = gameAmong(QStringLiteral("com.heroicgameslauncher.hgl"),
                      {{20, {QStringLiteral("/app/bin/heroic/resources/app.asar.unpacked/build/bin/x64/linux/legendary"), QStringLiteral("launch"), QStringLiteral("Fortnite"), QStringLiteral("--language")}}});
        QCOMPARE(p.key, QStringLiteral("heroic:legendary:Fortnite"));
        QCOMPARE(p.epicId, QStringLiteral("Fortnite"));
        p = gameAmong(QStringLiteral("com.heroicgameslauncher.hgl"),
                      {{21, {QStringLiteral("gogdl"), QStringLiteral("launch"), QStringLiteral("/home/u/Games/Heroic/Lantern Moss"), QStringLiteral("1234567")}}});
        QCOMPARE(p.key, QStringLiteral("heroic:gogdl:1234567"));
        QCOMPARE(p.name, QStringLiteral("Lantern Moss"));
        // Lutris: its wrapper names the game (python runs it)
        p = gameAmong(QStringLiteral("net.lutris.Lutris"),
                      {{30, {QStringLiteral("/usr/bin/python3"), QStringLiteral("/app/bin/lutris-wrapper"), QStringLiteral("Tiny Tracks"), QStringLiteral("0"), QStringLiteral("0")}}});
        QCOMPARE(p.key, QStringLiteral("lutris:Tiny Tracks"));
        QCOMPARE(p.name, QStringLiteral("Tiny Tracks"));
        // Another app's processes are nobody's game
        QVERIFY(!gameAmong(QStringLiteral("org.example.Editor"), steam).valid());
    }

    void cgroupsAndManifests()
    {
        QCOMPARE(appOfCgroup(QStringLiteral("app-flatpak-com.valvesoftware.Steam-123456.scope")), QStringLiteral("com.valvesoftware.Steam"));
        QCOMPARE(appOfCgroup(QStringLiteral("app-zirah-net.lutris.Lutris-482913.service")), QStringLiteral("net.lutris.Lutris"));
        QVERIFY(appOfCgroup(QStringLiteral("zirah-games.service")).isEmpty());
        QCOMPARE(steamManifestName("\"AppState\"\n{\n\t\"appid\"\t\t\"282800\"\n\t\"name\"\t\t\"100% \\\"Orange\\\" Juice\"\n}\n"),
                 QStringLiteral("100% \"Orange\" Juice"));
        QVERIFY(steamManifestName("nothing").isEmpty());
        QVERIFY(steamTool(QStringLiteral("1628350")));
        QVERIFY(!steamTool(QStringLiteral("282800")));
    }

    void howGamesStart()
    {
        // Which app a command starts
        QCOMPARE(zirah::xscreen::flatpakApp({QStringLiteral("/usr/bin/flatpak"), QStringLiteral("run"), QStringLiteral("--branch=stable"), QStringLiteral("com.valvesoftware.Steam"), QStringLiteral("-silent")}),
                 QStringLiteral("com.valvesoftware.Steam"));
        QCOMPARE(zirah::xscreen::flatpakApp({QStringLiteral("flatpak"), QStringLiteral("run"), QStringLiteral("net.lutris.Lutris")}), QStringLiteral("net.lutris.Lutris"));
        QVERIFY(zirah::xscreen::flatpakApp({QStringLiteral("/usr/bin/zirah-notes")}).isEmpty());
        QVERIFY(zirah::xscreen::flatpakApp({QStringLiteral("flatpak"), QStringLiteral("install"), QStringLiteral("x")}).isEmpty());
        QVERIFY(zirah::xscreen::launcher(QStringLiteral("com.valvesoftware.Steam")));
        QVERIFY(!zirah::xscreen::launcher(QStringLiteral("org.mozilla.firefox")));
        // A plain app's command is left alone
        const QStringList notes{QStringLiteral("/usr/bin/zirah-notes")};
        QCOMPARE(zirah::xscreen::wrap(notes), notes);
        // Zirah's own apps are never games; the Store's say so in their entry
        QVERIFY(!zirah::gamelaunch::isGame(QStringLiteral("org.zirah.Ludo"), {QStringLiteral("Game")}));
        QVERIFY(zirah::gamelaunch::isGame(QStringLiteral("io.example.Puzzle"), {QStringLiteral("Game"), QStringLiteral("LogicGame")}));
        QVERIFY(!zirah::gamelaunch::isGame(QStringLiteral("io.example.Editor"), {QStringLiteral("Office")}));
        // The NVIDIA card only beside another chip, with its driver
        QTemporaryDir dir;
        const QString root = dir.path();
        put(root + "/sys/class/drm/card0/device/vendor", "0x8086\n");
        QVERIFY(!zirah::gamelaunch::nvidiaOffload(root));
        put(root + "/sys/class/drm/card1/device/vendor", "0x10de\n");
        QVERIFY(!zirah::gamelaunch::nvidiaOffload(root));   // (no driver)
        QDir().mkpath(root + "/sys/module/nvidia_drm");
        QVERIFY(zirah::gamelaunch::nvidiaOffload(root));
        QFile::remove(root + "/sys/class/drm/card0/device/vendor");
        QVERIFY(!zirah::gamelaunch::nvidiaOffload(root));   // (the only chip: nothing to choose)
    }
};

QTEST_GUILESS_MAIN(GamesTests)
#include "tests.moc"
