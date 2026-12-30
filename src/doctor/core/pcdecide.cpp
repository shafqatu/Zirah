// SPDX-License-Identifier: GPL-3.0-or-later
#include "pcdecide.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonDocument>
#include <QLocale>
#include <QSet>
#include <QTimeZone>

namespace pc {

namespace {

struct Words
{
    Q_DECLARE_TR_FUNCTIONS(DoctorPc)
};

const QString kWorks = QStringLiteral("works"), kStep = QStringLiteral("step"), kNotYet = QStringLiteral("notyet"),
              kNotHere = QStringLiteral("nothere"), kUntried = QStringLiteral("untried");

QString vendorShort(const QString &vendorId)
{
    static const QHash<QString, QString> names{
        {QStringLiteral("8086"), QStringLiteral("Intel")},    {QStringLiteral("10de"), QStringLiteral("NVIDIA")},
        {QStringLiteral("1002"), QStringLiteral("AMD")},      {QStringLiteral("1022"), QStringLiteral("AMD")},
        {QStringLiteral("10ec"), QStringLiteral("Realtek")},  {QStringLiteral("14c3"), QStringLiteral("MediaTek")},
        {QStringLiteral("17cb"), QStringLiteral("Qualcomm")}, {QStringLiteral("168c"), QStringLiteral("Qualcomm")},
        {QStringLiteral("14e4"), QStringLiteral("Broadcom")}, {QStringLiteral("1b36"), QStringLiteral("QEMU")},
        {QStringLiteral("1af4"), QStringLiteral("Virtio")},   {QStringLiteral("15ad"), QStringLiteral("VMware")},
        {QStringLiteral("80ee"), QStringLiteral("VirtualBox")}, {QStringLiteral("1234"), QStringLiteral("QEMU")},
        {QStringLiteral("106b"), QStringLiteral("Apple")},    {QStringLiteral("5143"), QStringLiteral("Qualcomm")},
    };
    return names.value(vendorId);
}

// "Intel Corporation / Wi-Fi 6 AX200" + 8086 → "Intel Wi-Fi 6 AX200"
QString cardName(const Pci &p)
{
    QString name = p.name.section(QStringLiteral(" / "), 1);
    const int open = name.indexOf(QLatin1Char('[')), close = name.lastIndexOf(QLatin1Char(']'));
    if (open >= 0 && close > open) name = name.mid(open + 1, close - open - 1);
    name = name.section(QLatin1Char('/'), 0, 0).trimmed();
    const QString v = vendorShort(p.vendor);
    if (name.isEmpty()) return v.isEmpty() ? p.id() : v + QLatin1Char(' ') + p.id();
    if (!v.isEmpty() && !name.startsWith(v, Qt::CaseInsensitive)) name = v + QLatin1Char(' ') + name;
    return name;
}

QVariantMap step(const QString &id, const QString &title, const QString &text, const QString &button = {}, const QString &when = QStringLiteral("now"),
                 bool done = false)
{
    return {{QStringLiteral("id"), id}, {QStringLiteral("title"), title}, {QStringLiteral("text"), text},
            {QStringLiteral("button"), button}, {QStringLiteral("when"), when}, {QStringLiteral("done"), done}};
}

QVariantMap part(const QString &key, const QString &verdict, const QString &value, const QString &text = {}, const QString &detail = {},
                 const QVariantMap &st = {})
{
    return {{QStringLiteral("key"), key}, {QStringLiteral("verdict"), verdict}, {QStringLiteral("value"), value},
            {QStringLiteral("text"), text}, {QStringLiteral("detail"), detail}, {QStringLiteral("step"), st}};
}

bool laptopLike(const Facts &f)
{
    return f.chassis == QLatin1String("laptop") || f.chassis == QLatin1String("tablet") || f.battery;
}

QString gb(qint64 bytes)
{
    // Disks the way their makers count them (500 GB), rounded
    const double g = double(bytes) / 1e9;
    if (g >= 1000) return Words::tr("%1 TB").arg(QLocale().toString(g / 1000, 'f', g >= 10000 ? 0 : 1));
    return Words::tr("%1 GB").arg(QLocale().toString(qRound(g)));
}

QString radioOff(const Facts &f, const QString &type, bool &hard)
{
    hard = false;
    bool soft = false;
    for (const Facts::Radio &r : f.radios)
        if (r.type == type) {
            hard = hard || r.hard;
            soft = soft || r.soft;
        }
    return hard || soft ? QStringLiteral("off") : QString();
}

// ---- each part ----

QVariantMap wifi(const Facts &f, const Live &l)
{
    QStringList ids;
    Pci card;
    for (const Pci &p : f.pci)
        if (isWifiCard(p)) { card = p; break; }
    const QString name = card.vendor.isEmpty() ? QString() : cardName(card);
    const QString detail = card.vendor.isEmpty() ? f.wifiDriver
                                                 : name + QStringLiteral(" (") + card.id() + QStringLiteral(")") + (card.driver.isEmpty() ? QString() : QStringLiteral(" · ") + card.driver);
    bool hard = false;
    if (f.wifiInterfaces.isEmpty()) {
        if (!card.vendor.isEmpty() && card.driver.isEmpty())
            return part(QStringLiteral("wifi"), kNotYet, Words::tr("no driver yet"),
                        Words::tr("The Wi-Fi card (%1) is there, but no Linux driver knows it yet. A cable, or a USB Wi-Fi stick, works meanwhile.").arg(name), detail);
        if (!card.vendor.isEmpty())
            return part(QStringLiteral("wifi"), kNotYet, Words::tr("card doesn’t start"),
                        Words::tr("The Wi-Fi card (%1) has a driver, but it didn’t start. Its firmware may be missing: the report tells us which.").arg(name), detail);
        return part(QStringLiteral("wifi"), kNotHere, l.wired ? Words::tr("no Wi-Fi card; the cable works") : Words::tr("no Wi-Fi card"),
                    Words::tr("This computer has no Wi-Fi card. A cable, or a USB Wi-Fi stick, works."), detail);
    }
    if (!radioOff(f, QStringLiteral("wlan"), hard).isEmpty() && !l.joined) {
        if (hard)
            return part(QStringLiteral("wifi"), kStep, Words::tr("switched off"), {}, detail,
                        step(QStringLiteral("radio-wifi"), Words::tr("Turn Wi-Fi on with the computer’s own switch"),
                             Words::tr("A switch on the side, or a key with an aerial on it, holds the Wi-Fi off. Zirah can’t turn that one on for you.")));
        return part(QStringLiteral("wifi"), kStep, Words::tr("turned off"), {}, detail,
                    step(QStringLiteral("radio-wifi"), Words::tr("Turn Wi-Fi on"), Words::tr("The Wi-Fi card is fine, but it’s turned off."), Words::tr("Turn it on")));
    }
    QString value;
    if (l.networks < 0) value = Words::tr("looking for networks…");
    else if (l.networks == 0) value = Words::tr("the card answers; no networks nearby");
    else value = Words::tr("%n network(s)", nullptr, l.networks) + (l.joined ? Words::tr(", joined one") : QString());
    QString text;
    if (l.watchedMinutes > 0) {
        if (l.drops == 0)
            value += QStringLiteral(" · ") + Words::tr("steady for %n min", nullptr, l.watchedMinutes);
        else {
            value += QStringLiteral(" · ") + (l.drops == 1 ? Words::tr("fell over once in %1 min, came back by itself").arg(l.watchedMinutes)
                                                           : Words::tr("fell over %n times in %1 min, came back by itself", nullptr, l.drops).arg(l.watchedMinutes));
            text = l.drops >= 3 ? Words::tr("The Wi-Fi card fell over %n times and Zirah started it again each time. A cable or a USB Wi-Fi stick is steadier.", nullptr, l.drops)
                                : Words::tr("The Wi-Fi card fell over and Zirah started it again by itself in %n second(s). If it happens often, a cable or a USB Wi-Fi stick is steadier.", nullptr, qMax(1, l.longestDrop));
        }
    }
    return part(QStringLiteral("wifi"), kWorks, value, text, detail);
}

QVariantMap bluetooth(const Facts &f, const Live &l)
{
    const bool present = f.bluetoothAdapter || l.btPresent;
    QString detail;
    for (const Usb &u : f.usb)
        if (u.hasInterface(QStringLiteral("e0/01/01"))) { detail = u.id() + (u.drivers.isEmpty() || u.drivers.first().isEmpty() ? QString() : QStringLiteral(" · ") + u.drivers.first()); break; }
    if (!present) {
        if (!detail.isEmpty())
            return part(QStringLiteral("bluetooth"), kNotYet, Words::tr("no driver yet"),
                        Words::tr("The Bluetooth chip is there, but it didn’t start. Its firmware may be missing: the report tells us which."), detail);
        return part(QStringLiteral("bluetooth"), kNotHere, Words::tr("none in this computer"), Words::tr("This computer has no Bluetooth. A small USB Bluetooth stick works."), detail);
    }
    bool hard = false;
    if (!radioOff(f, QStringLiteral("bluetooth"), hard).isEmpty() || (l.btPresent && !l.btPowered && l.btNearby < 0)) {
        if (hard)
            return part(QStringLiteral("bluetooth"), kStep, Words::tr("switched off"), {}, detail,
                        step(QStringLiteral("radio-bluetooth"), Words::tr("Turn Bluetooth on with the computer’s own switch"),
                             Words::tr("A switch or a key holds the radios off. Zirah can’t turn that one on for you.")));
        return part(QStringLiteral("bluetooth"), kStep, Words::tr("turned off"), {}, detail,
                    step(QStringLiteral("radio-bluetooth"), Words::tr("Turn Bluetooth on"), Words::tr("Bluetooth is fine, but it’s turned off."), Words::tr("Turn it on")));
    }
    const QString value = l.btNearby < 0 ? Words::tr("looking for devices…")
                        : l.btNearby == 0 ? Words::tr("on; no devices nearby")
                                          : Words::tr("%n device(s) nearby", nullptr, l.btNearby);
    return part(QStringLiteral("bluetooth"), kWorks, value, {}, detail);
}

QString audioChip(const Facts &f)
{
    for (const Pci &p : f.pci)
        if (isAudio(p)) return cardName(p) + QStringLiteral(" (") + p.id() + (p.driver.isEmpty() ? QString() : QStringLiteral(" · ") + p.driver) + QLatin1Char(')');
    return f.soundCards.value(0);
}

QVariantMap speakers(const Facts &f, const Live &l)
{
    const QString detail = audioChip(f);
    const QString t = l.tried.value(QStringLiteral("speakers"));
    if (l.outputs == 0) {
        bool chip = !f.soundCards.isEmpty();
        for (const Pci &p : f.pci) chip = chip || isAudio(p);
        if (!chip && !laptopLike(f))
            return part(QStringLiteral("speakers"), kNotHere, Words::tr("no sound out"), Words::tr("Nothing here plays sound. A screen’s speakers over HDMI, or USB ones, work."), detail);
        return part(QStringLiteral("speakers"), kNotYet, Words::tr("no sound out"),
                    Words::tr("The sound chip is there, but nothing plays through it yet. Many new laptops need its firmware: the report tells us which."), detail);
    }
    if (t == QLatin1String("both")) return part(QStringLiteral("speakers"), kWorks, Words::tr("left and right"), {}, detail);
    if (t == QLatin1String("left") || t == QLatin1String("right"))
        return part(QStringLiteral("speakers"), kNotYet, t == QLatin1String("left") ? Words::tr("only the left one") : Words::tr("only the right one"),
                    Words::tr("Only one speaker played. Some laptops need a setting of their own for the other one: the report helps us find it."), detail);
    if (t == QLatin1String("none"))
        return part(QStringLiteral("speakers"), kNotYet, Words::tr("you heard nothing"),
                    Words::tr("Zirah sent the tone, but you heard nothing. Headphones may still work: the report helps us find it."), detail);
    return part(QStringLiteral("speakers"), kUntried, Words::tr("a tone on each side"), {}, detail);
}

QVariantMap mic(const Facts &f, const Live &l)
{
    const QString detail = audioChip(f);
    const QString t = l.tried.value(QStringLiteral("mic"));
    if (l.inputs == 0) {
        if (!laptopLike(f))
            return part(QStringLiteral("mic"), kNotHere, Words::tr("no microphone"), Words::tr("No microphone is plugged in. A headset or a USB one works."), detail);
        return part(QStringLiteral("mic"), kNotYet, Words::tr("no microphone answers"),
                    Words::tr("The built-in microphone doesn’t answer yet. On many new laptops it needs the sound chip’s firmware: the report tells us which."), detail);
    }
    if (t == QLatin1String("yes")) return part(QStringLiteral("mic"), kWorks, Words::tr("heard you back"), {}, detail);
    if (t == QLatin1String("no"))
        return part(QStringLiteral("mic"), kNotYet, Words::tr("played back nothing"),
                    Words::tr("The microphone is found, but it heard nothing. A headset may still work: the report helps us find it."), detail);
    return part(QStringLiteral("mic"), kUntried, Words::tr("3 seconds of you, played back"), {}, detail);
}

QVariantMap camera(const Facts &f, const Live &l)
{
    const QString t = l.tried.value(QStringLiteral("camera"));
    QString detail = f.cameras.join(QStringLiteral(", "));
    bool ipu = false, usbCam = false;
    for (const Pci &p : f.pci)
        if (isCameraController(p)) { ipu = true; if (detail.isEmpty()) detail = cardName(p) + QStringLiteral(" (") + p.id() + QLatin1Char(')'); }
    for (const Usb &u : f.usb)
        if (u.hasInterface(QStringLiteral("0e/"))) usbCam = true;
    const bool found = !f.cameras.isEmpty() || l.pwCameras > 0;
    if (!found) {
        if (ipu)
            return part(QStringLiteral("camera"), kNotYet, Words::tr("behind Intel’s image chip"),
                        Words::tr("The camera sits behind Intel’s image chip (IPU), which Linux doesn’t fully drive yet. A USB camera works meanwhile."), detail);
        if (usbCam)
            return part(QStringLiteral("camera"), kNotYet, Words::tr("no picture yet"), Words::tr("A camera is there, but it didn’t start. The report tells us which one."), detail);
        return part(QStringLiteral("camera"), kNotHere, Words::tr("no camera"), Words::tr("No camera found. A USB one works."), detail);
    }
    if (t == QLatin1String("yes")) return part(QStringLiteral("camera"), kWorks, Words::tr("you saw the picture"), {}, detail);
    if (t == QLatin1String("no"))
        return part(QStringLiteral("camera"), kNotYet, Words::tr("no picture showed"),
                    Words::tr("The camera is found, but no picture showed. Some have a switch or a cover: look for one, then try again."), detail);
    return part(QStringLiteral("camera"), kUntried, Words::tr("see yourself in Camera"), {}, detail);
}

QVariantMap graphics(const Facts &f, const Live &l)
{
    QList<Pci> chips;
    for (const Pci &p : f.pci)
        if (isGraphics(p)) chips << p;
    QStringList parts;
    for (const Pci &p : chips) parts << cardName(p) + QStringLiteral(" (") + p.id() + (p.driver.isEmpty() ? QString() : QStringLiteral(" · ") + p.driver) + QLatin1Char(')');
    const QString detail = parts.join(QStringLiteral(" + "));
    if (f.virtualMachine && !chips.isEmpty() && chips.first().vendor != QLatin1String("10de"))
        return part(QStringLiteral("graphics"), kWorks, Words::tr("virtual graphics"), {}, detail);

    QString drawing;   // the chip that draws the screen now
    Pci nvidia;
    bool noDriver = false;
    for (const Pci &p : chips) {
        if (p.vendor == QLatin1String("10de")) { nvidia = p; continue; }
        if (p.driver.isEmpty()) noDriver = true;
        else if (drawing.isEmpty()) drawing = cardName(p);
    }
    if (nvidia.vendor.isEmpty()) {
        if (chips.isEmpty()) {
            // ARM boards: the display is a device-tree device, not PCI
            for (const Facts::Card &c : f.cards)
                if (!c.driver.isEmpty() && c.driver != QLatin1String("simple-framebuffer") && c.driver != QLatin1String("simpledrm"))
                    return part(QStringLiteral("graphics"), kWorks, c.driver, {}, c.driver);
            return part(QStringLiteral("graphics"), kNotYet, Words::tr("drawn the slow way"),
                        Words::tr("No graphics driver started, so the screen is drawn the slow way, without the chip’s help. The report tells us which chip it is."), detail);
        }
        if (noDriver && drawing.isEmpty())
            return part(QStringLiteral("graphics"), kNotYet, Words::tr("drawn the slow way"),
                        Words::tr("The graphics chip has no driver yet, so the screen is drawn the slow way. The report tells us which chip it is."), detail);
        return part(QStringLiteral("graphics"), kWorks, drawing, {}, detail);
    }

    // An NVIDIA card: Zirah's add-on (open or closed, by the card)
    const QString nv = cardName(nvidia);
    const QString addon = l.gpuAddon.isEmpty() ? QStringLiteral("nvidia") : l.gpuAddon;
    if (f.nvidiaLoaded || nvidia.driver == QLatin1String("nvidia")) {
        QVariantMap s = step(QStringLiteral("addon:") + addon, Words::tr("The NVIDIA add-on works"),
                             l.stick ? Words::tr("It came onto the stick and %1 drew with it. Install Zirah takes it along.").arg(nv)
                                     : Words::tr("%1 draws with Zirah’s NVIDIA add-on.").arg(nv),
                             {}, QStringLiteral("install"), true);
        if (!l.stick) return part(QStringLiteral("graphics"), kWorks, Words::tr("%1, with the add-on").arg(nv), {}, detail);
        return part(QStringLiteral("graphics"), kStep, Words::tr("%1, with the add-on from the stick").arg(nv), {}, detail, s);
    }
    if (l.gpuAddonState == QLatin1String("failed") || l.gpuAddonState == QLatin1String("held"))
        return part(QStringLiteral("graphics"), kNotYet, Words::tr("the add-on didn’t load"),
                    Words::tr("Zirah’s NVIDIA add-on came in, but the card didn’t start with it, so Zirah went back to %1. The report says what the driver said.")
                        .arg(drawing.isEmpty() ? Words::tr("the slow way") : drawing),
                    detail + (l.gpuAddonError.isEmpty() ? QString() : QStringLiteral(" · ") + l.gpuAddonError.left(200)));
    if (l.gpuAddon.isEmpty() && l.gpuAddonState == QLatin1String("unsupported"))
        return part(QStringLiteral("graphics"), kNotYet, Words::tr("card too old for the add-on"),
                    Words::tr("%1 is older than the NVIDIA drivers Zirah has. %2 draws the screen, and the NVIDIA card stays asleep.")
                        .arg(nv, drawing.isEmpty() ? Words::tr("The slow way") : drawing),
                    detail);
    const QString mb = l.gpuAddonBytes > 0 ? QLocale().toString(qRound(double(l.gpuAddonBytes) / 1e6)) : QStringLiteral("180");
    QString now = drawing.isEmpty() ? Words::tr("The screen is drawn the slow way now.") : Words::tr("%1 draws the screen now.").arg(drawing);
    const QString text = now + QLatin1Char(' ') + Words::tr("%1 works once the add-on is in, about %2 MB. Until then it stays asleep.").arg(nv, mb);
    QString button, when = QStringLiteral("install");
    if (l.stick && l.online) { button = Words::tr("Try it from the stick…"); when = QStringLiteral("now"); }
    else if (!l.stick) { button = Words::tr("Add it…"); when = QStringLiteral("now"); }
    return part(QStringLiteral("graphics"), kStep, Words::tr("%1 needs an add-on").arg(nv), {}, detail,
                step(QStringLiteral("addon:") + addon, Words::tr("Add Zirah’s NVIDIA add-on"), text, button, when));
}

QVariantMap touchpad(const Facts &f, const Live &l)
{
    const QString t = l.tried.value(QStringLiteral("touchpad"));
    if (!f.touchpad) {
        if (f.chassis == QLatin1String("laptop"))
            return part(QStringLiteral("touchpad"), kNotYet, Words::tr("doesn’t answer"),
                        Words::tr("No touchpad answers. Some new ones need a newer Linux kernel; a USB mouse works meanwhile."), {});
        return part(QStringLiteral("touchpad"), kNotHere, Words::tr("no touchpad"), {}, {});
    }
    if (t == QLatin1String("yes")) return part(QStringLiteral("touchpad"), kWorks, Words::tr("scroll, tap, click"), {}, f.touchpadName);
    if (t == QLatin1String("no"))
        return part(QStringLiteral("touchpad"), kNotYet, Words::tr("not everything answered"),
                    Words::tr("The touchpad is found, but scrolling, tapping or clicking didn’t answer. The report helps us find out why."), f.touchpadName);
    return part(QStringLiteral("touchpad"), kUntried, Words::tr("scroll, tap and click"), {}, f.touchpadName);
}

QVariantMap keys(const Facts &f, const Live &l)
{
    const QString t = l.tried.value(QStringLiteral("keys"));
    if (!laptopLike(f))
        return part(QStringLiteral("keys"), kWorks, Words::tr("the keyboard answers"), {}, {});
    if (t.isEmpty()) return part(QStringLiteral("keys"), kUntried, Words::tr("the keys on top"), {}, {});
    const int done = t.section(QLatin1Char('/'), 0, 0).toInt(), all = t.section(QLatin1Char('/'), 1, 1).toInt();
    if (all <= 0) return part(QStringLiteral("keys"), kWorks, Words::tr("you skipped them"), {}, {});
    if (done == 0)
        return part(QStringLiteral("keys"), kNotYet, Words::tr("none of the keys answered"),
                    Words::tr("The keys for sound, light and the radios didn’t answer. Typing works; the report helps us find the rest."), t);
    return part(QStringLiteral("keys"), kWorks, Words::tr("%1 of %2 answered").arg(done).arg(all),
                done < all ? Words::tr("Some keys didn’t answer. Everything they do is also in the top bar.") : QString(), t);
}

QVariantMap sleep(const Facts &f, const Live &l)
{
    const QString t = l.tried.value(QStringLiteral("sleep"));
    const QString detail = f.memSleep.isEmpty() ? f.sleepStates : f.sleepStates + QStringLiteral(" · ") + f.memSleep;
    if (!f.sleepStates.contains(QLatin1String("mem")) && !f.sleepStates.contains(QLatin1String("freeze")))
        return part(QStringLiteral("sleep"), kNotYet, Words::tr("can’t sleep"), Words::tr("This computer doesn’t offer Linux a way to sleep. Shutting down works."), detail);
    if (t == QLatin1String("woke")) return part(QStringLiteral("sleep"), kWorks, Words::tr("woke by itself after 20 s"), {}, detail);
    if (t == QLatin1String("late"))
        return part(QStringLiteral("sleep"), kWorks, Words::tr("woke, but late"), Words::tr("It slept and woke, but later than asked. Fine for sleeping; alarms may come late."), detail);
    if (t == QLatin1String("nosleep"))
        return part(QStringLiteral("sleep"), kNotYet, Words::tr("didn’t go to sleep"),
                    Words::tr("It was asked to sleep, but stayed awake. The report helps us find out why."), detail);
    if (t == QLatin1String("nowake"))
        return part(QStringLiteral("sleep"), kNotYet, Words::tr("didn’t wake by itself"),
                    Words::tr("It slept, but didn’t wake by itself. Waking with the power button may still work."), detail);
    if (f.virtualMachine) return part(QStringLiteral("sleep"), kNotHere, Words::tr("not in a virtual machine"), {}, detail);
    return part(QStringLiteral("sleep"), kUntried, Words::tr("sleeps 20 seconds, wakes by itself"), {}, detail);
}

QVariantMap battery(const Facts &f, const Live &l)
{
    if (!f.battery) return part(QStringLiteral("battery"), kNotHere, Words::tr("no battery"), {}, {});
    QString value = l.batteryPercent >= 0 ? Words::tr("%1%").arg(l.batteryPercent) : Words::tr("found");
    if (l.batteryHealth > 0) value += QStringLiteral(", ") + Words::tr("%1% of new").arg(l.batteryHealth);
    const QString text = l.batteryHealth > 0 && l.batteryHealth < 50
                             ? Words::tr("It holds less than half of what it did when new: that’s the battery’s age, not Zirah.") : QString();
    return part(QStringLiteral("battery"), kWorks, value, text, {});
}

QVariantMap fingerprint(const Facts &f, const Live &l)
{
    if (l.fpPresent) return part(QStringLiteral("fingerprint"), kWorks, l.fpName.isEmpty() ? Words::tr("a reader that works") : l.fpName, {}, l.fpName);
    static const QSet<QString> makers{QStringLiteral("27c6"), QStringLiteral("06cb"), QStringLiteral("10a5"), QStringLiteral("2808"), QStringLiteral("1c7a")};
    for (const Usb &u : f.usb) {
        const bool listed = l.fpUnsupportedIds.contains(u.id());
        const bool looks = makers.contains(u.vendor) || u.name.contains(QLatin1String("finger"), Qt::CaseInsensitive)
                           || u.name.contains(QLatin1String("FPC"), Qt::CaseInsensitive);
        if (listed || (looks && u.drivers.join(QString()).isEmpty()))
            return part(QStringLiteral("fingerprint"), kNotYet, Words::tr("no driver yet"),
                        Words::tr("The reader (%1) is there, but no Linux driver knows it yet. You’d sign in with your password instead. Sending the report counts this computer, so we know who waits for it.")
                            .arg(u.id()),
                        u.id());
    }
    return part(QStringLiteral("fingerprint"), kNotHere, Words::tr("no reader"), {}, {});
}

// "500 GB SSD": a disk of Install Zirah's list
QString diskWhat(const QJsonObject &d)
{
    const qint64 size = qint64(d.value(QStringLiteral("size")).toDouble());
    return gb(size) + QLatin1Char(' ') + (d.value(QStringLiteral("transport")).toString() == QLatin1String("nvme") ? Words::tr("SSD") : Words::tr("disk"));
}

// Disks the firmware hides from Linux: Intel RST's RAID mode remaps NVMe SSDs
// behind the SATA controller, where Linux's ahci only counts them; a controller
// with no driver hides every disk behind it. A VMD that Linux drives (vmd)
// hides nothing.
struct Hidden
{
    int count = 0;                    // SSDs, as Linux counted them
    bool someRst = false, someVmd = false;   // some, not counted: no driver, or no count and no disk seen
    QStringList detail;
    bool any() const { return count > 0 || someRst || someVmd; }
};
Hidden hiddenDisks(const Facts &f, bool noneSeen)
{
    Hidden h;
    for (const Storage &s : f.storage) {
        const bool vmd = s.kind == QLatin1String("vmd");
        QString d = (vmd ? QStringLiteral("Intel VMD ") : QStringLiteral("Intel RST ")) + s.id + QStringLiteral(" (")
                    + (s.driver.isEmpty() ? QStringLiteral("no driver") : s.driver) + QLatin1Char(')');
        if (!vmd && s.hiddenNvme >= 0) d += QStringLiteral(": %1 NVMe hidden").arg(s.hiddenNvme);
        h.detail << d;
        if (s.driver.isEmpty())
            (vmd ? h.someVmd : h.someRst) = true;
        else if (!vmd && s.hiddenNvme > 0)
            h.count += s.hiddenNvme;
        else if (!vmd && s.hiddenNvme < 0 && noneSeen)
            h.someRst = true;   // a Linux that doesn't count them, and no disk found: likely behind it
    }
    return h;
}

// The disk Zirah sees on the stick, as it is: too small, BitLocker, Windows asleep, or fine
QVariantMap seenDisk(const QJsonObject &best)
{
    if (best.isEmpty())
        return part(QStringLiteral("disk"), kNotYet, Words::tr("no disk found"), Words::tr("No disk Zirah could install on was found: only the stick."), {});
    const qint64 size = qint64(best.value(QStringLiteral("size")).toDouble());
    const QString model = best.value(QStringLiteral("model")).toString().simplified().left(40);
    const QString transport = best.value(QStringLiteral("transport")).toString();
    const QString what = diskWhat(best);
    const QJsonObject win = best.value(QStringLiteral("windows")).toObject();
    QString value = what;
    if (win.value(QStringLiteral("found")).toBool()) {
        const QString version = win.value(QStringLiteral("version")).toString();
        value += QStringLiteral(" · ") + (version.isEmpty() ? Words::tr("Windows") : version) + QStringLiteral(", ")
                 + Words::tr("%1 free").arg(gb(qint64(best.value(QStringLiteral("freeBytes")).toDouble())));
    } else if (best.value(QStringLiteral("partitions")).toArray().isEmpty())
        value += QStringLiteral(" · ") + Words::tr("empty");
    const QString detail = model.isEmpty() ? transport : model + QStringLiteral(" · ") + transport;
    if (!best.value(QStringLiteral("canInstall")).toBool())
        return part(QStringLiteral("disk"), kNotYet, value,
                    Words::tr("The biggest disk is %1, and Zirah needs %2.").arg(gb(size), gb(qint64(best.value(QStringLiteral("minBytes")).toDouble(40e9)))), detail);
    if (win.value(QStringLiteral("bitlocker")).toBool())
        return part(QStringLiteral("disk"), kStep, value + QStringLiteral(" · ") + Words::tr("BitLocker on"), {}, detail,
                    step(QStringLiteral("bitlocker"), Words::tr("Turn BitLocker off in Windows first"),
                         Words::tr("Windows locks its disk with BitLocker, so Zirah can’t make room beside it. Or put Zirah on the whole disk."), Words::tr("Show me how")));
    if (win.value(QStringLiteral("hibernated")).toBool() || win.value(QStringLiteral("fastStartup")).toBool())
        return part(QStringLiteral("disk"), kStep, value + QStringLiteral(" · ") + Words::tr("Windows is asleep"), {}, detail,
                    step(QStringLiteral("windows-off"), Words::tr("Shut Windows down fully first"),
                         Words::tr("Windows is asleep (Fast Startup), not off, so Zirah won’t touch its disk. In Windows, hold Shift while you choose Shut down."), Words::tr("Show me how")));
    return part(QStringLiteral("disk"), kWorks, value, {}, detail);
}

QVariantMap disk(const Facts &f, const Live &l)
{
    if (l.stick && !l.disksRead) return part(QStringLiteral("disk"), kWorks, Words::tr("looking…"), {}, {});
    // On the stick: the disk Zirah would install on, from Install Zirah's own list
    QJsonObject best;
    qint64 biggest = 0;
    for (const QJsonValue &v : l.stick ? l.disks : QJsonArray()) {
        const QJsonObject d = v.toObject();
        if (d.value(QStringLiteral("isBootDisk")).toBool() || d.value(QStringLiteral("removable")).toBool()) continue;
        const qint64 size = qint64(d.value(QStringLiteral("size")).toDouble());
        if (d.value(QStringLiteral("canInstall")).toBool() && (best.isEmpty() || !best.value(QStringLiteral("canInstall")).toBool() || size > biggest)) {
            best = d;
            biggest = size;
        } else if (best.isEmpty() || (!best.value(QStringLiteral("canInstall")).toBool() && size > biggest)) {
            best = d;
            biggest = size;
        }
    }
    const Hidden hidden = hiddenDisks(f, l.stick && best.isEmpty());
    QVariantMap seen = l.stick ? seenDisk(best) : part(QStringLiteral("disk"), kWorks, Words::tr("Zirah runs from it"), {}, {});
    const QString seenDetail = seen.value(QStringLiteral("detail")).toString();
    const QString detail = (seenDetail.isEmpty() || hidden.detail.isEmpty() ? seenDetail : seenDetail + QStringLiteral(" · ")) + hidden.detail.join(QStringLiteral(", "));
    if (!hidden.any()) {
        seen.insert(QStringLiteral("detail"), detail);   // the report still says which controller (a VMD Linux drives…)
        return seen;
    }

    // A disk is hidden: the step comes first (after it, the check shows the disks as they are)
    QString value = hidden.count > 0 ? Words::tr("%n SSD(s) hidden by Intel RST", nullptr, hidden.count)
                    : hidden.someRst ? Words::tr("disks hidden by Intel RST")
                                     : Words::tr("disks hidden behind Intel VMD");
    if (!l.stick) value = seen.value(QStringLiteral("value")).toString() + QStringLiteral(" · ") + value;
    else if (!best.isEmpty()) value = diskWhat(best) + QStringLiteral(" · ") + value;
    QStringList text;
    if (hidden.count == 1)   // RST hides up to three
        text << Words::tr("One SSD in this computer is hidden from Linux by the firmware’s RAID mode (Intel RST), so Zirah can’t see it or install on it.");
    else if (hidden.count > 1)
        text << Words::tr("%n SSD(s) in this computer are hidden from Linux by the firmware’s RAID mode (Intel RST), so Zirah can’t see them or install on them.",
                          nullptr, hidden.count);
    else if (hidden.someRst)
        text << Words::tr("This computer’s firmware has its disks in RAID mode (Intel RST), and Linux can’t reach the disks behind it in that mode, so Zirah may not see all of them.");
    else
        text << Words::tr("This computer’s disks are behind Intel VMD, and Linux couldn’t start its driver for it, so Zirah may not see them.");
    if (l.stick && best.value(QStringLiteral("canInstall")).toBool())
        text << Words::tr("Zirah can still install on the disk it sees (%1).").arg(gb(qint64(best.value(QStringLiteral("size")).toDouble())));
    text << Words::tr("Setting the storage mode to AHCI in the computer’s start-up settings lets Linux see every disk.");
    text << Words::tr("If Windows is on this computer, prepare Windows for the change first, or it won’t start afterwards.");
    return part(QStringLiteral("disk"), kStep, value, {}, detail,
                step(QStringLiteral("raid-ahci"), Words::tr("Switch the disk mode to AHCI"), text.join(QLatin1Char(' ')), Words::tr("Show me how")));
}

QVariantMap secureBoot(const Facts &f, const Live &l)
{
    const QString tpm = f.tpm.isEmpty() ? QString() : QStringLiteral(" · ") + Words::tr("chip TPM %1 found").arg(f.tpm == QLatin1String("2") ? QStringLiteral("2.0") : f.tpm);
    const QString detail = QStringLiteral("uefi=%1 sb=%2 setup=%3 tpm=%4 mok=%5")
                               .arg(f.uefi).arg(f.secureBoot).arg(f.setupMode).arg(f.tpm.isEmpty() ? QStringLiteral("-") : f.tpm).arg(l.mokEnrolled);
    if (!f.uefi)
        return part(QStringLiteral("secureboot"), kNotYet, Words::tr("started the old way"),
                    Words::tr("This computer started the old way (BIOS or CSM). Zirah needs UEFI: turn CSM or Legacy off in the start-up settings."), detail);
    if (f.secureBoot == 1)
        return part(QStringLiteral("secureboot"), kWorks, Words::tr("on") + (l.mokEnrolled == 1 ? Words::tr("; Zirah’s key is in") : QString()) + tpm, {}, detail);
    return part(QStringLiteral("secureboot"), kWorks, Words::tr("off; on works too") + tpm, {}, detail);
}

QVariantMap printers(const Facts &f, const Live &l)
{
    QStringList usbPrinters, needDrivers, needBox;
    bool usbScanner = false;
    for (const Usb &u : f.usb) {
        if (!u.hasInterface(QStringLiteral("07/"))) {
            // a scanner: vendor class with SANE's own drivers; can't tell well, so only all-in-ones count
            continue;
        }
        const QString name = (u.maker + QLatin1Char(' ') + u.name).simplified();
        usbPrinters << name;
        if (u.hasInterface(QStringLiteral("07/01/04"))) { usbScanner = true; continue; }   // IPP over USB: driverless, prints and scans
        const QString key = name.toLower();
        bool free = false;
        for (const QString &m : l.freeDriverModels)
            if (!m.isEmpty() && key.contains(m)) { free = true; break; }
        (free ? needDrivers : needBox) << name;
    }
    const int net = qMax(0, l.netPrinters), netScan = qMax(0, l.netScanners);
    const int found = net + usbPrinters.size();
    const QString detail = QStringLiteral("net=%1 scan=%2 usb=%3").arg(l.netPrinters).arg(l.netScanners).arg(usbPrinters.join(QStringLiteral("; ")));
    if (found == 0 && netScan == 0) {
        if (l.netPrinters < 0) return part(QStringLiteral("printers"), kWorks, Words::tr("looking nearby…"), {}, detail);
        return part(QStringLiteral("printers"), kNotHere, Words::tr("none nearby"), Words::tr("No printer or scanner is near this computer now. Most new ones work without a driver."), detail);
    }
    const QString value = Words::tr("%n found", nullptr, found + (found == 0 ? netScan : 0));
    if (!needDrivers.isEmpty())
        return part(QStringLiteral("printers"), kStep, value + QStringLiteral(" · ") + Words::tr("one needs the drivers add-on"), {}, detail,
                    step(QStringLiteral("addon:printer-drivers"), Words::tr("Add the Printer drivers add-on"),
                         Words::tr("%1 needs its maker’s driver: the Printer drivers add-on has it. Control Panel › Printers offers it after installing.").arg(needDrivers.first()),
                         Words::tr("After installing"), QStringLiteral("install")));
    if (!needBox.isEmpty())
        return part(QStringLiteral("printers"), kStep, value + QStringLiteral(" · ") + Words::tr("one needs its maker’s driver"), {}, detail,
                    step(QStringLiteral("printbox"), Words::tr("Add its maker’s driver"),
                         Words::tr("%1 needs a driver from its maker. After installing, Control Panel › Printers puts it in a walled box of its own.").arg(needBox.first()),
                         Words::tr("After installing"), QStringLiteral("install")));
    Q_UNUSED(usbScanner)
    return part(QStringLiteral("printers"), kWorks, value + QStringLiteral(" · ") + Words::tr("print without a driver"), {}, detail);
}

}   // namespace

const QStringList &partKeys()
{
    static const QStringList keys{QStringLiteral("wifi"), QStringLiteral("bluetooth"), QStringLiteral("speakers"), QStringLiteral("mic"),
                                  QStringLiteral("camera"), QStringLiteral("graphics"), QStringLiteral("touchpad"), QStringLiteral("keys"),
                                  QStringLiteral("sleep"), QStringLiteral("battery"), QStringLiteral("fingerprint"), QStringLiteral("disk"),
                                  QStringLiteral("secureboot"), QStringLiteral("printers")};
    return keys;
}

QString groupOf(const QString &key)
{
    if (key == QLatin1String("wifi") || key == QLatin1String("bluetooth")) return QStringLiteral("connections");
    if (key == QLatin1String("speakers") || key == QLatin1String("mic") || key == QLatin1String("camera") || key == QLatin1String("graphics"))
        return QStringLiteral("sound");
    if (key == QLatin1String("touchpad") || key == QLatin1String("keys")) return QStringLiteral("hands");
    if (key == QLatin1String("sleep") || key == QLatin1String("battery")) return QStringLiteral("power");
    if (key == QLatin1String("printers")) return QStringLiteral("around");
    return QStringLiteral("safety");
}

QVariantMap decidePart(const QString &key, const Facts &f, const Live &l)
{
    QVariantMap p;
    if (key == QLatin1String("wifi")) p = wifi(f, l);
    else if (key == QLatin1String("bluetooth")) p = bluetooth(f, l);
    else if (key == QLatin1String("speakers")) p = speakers(f, l);
    else if (key == QLatin1String("mic")) p = mic(f, l);
    else if (key == QLatin1String("camera")) p = camera(f, l);
    else if (key == QLatin1String("graphics")) p = graphics(f, l);
    else if (key == QLatin1String("touchpad")) p = touchpad(f, l);
    else if (key == QLatin1String("keys")) p = keys(f, l);
    else if (key == QLatin1String("sleep")) p = sleep(f, l);
    else if (key == QLatin1String("battery")) p = battery(f, l);
    else if (key == QLatin1String("fingerprint")) p = fingerprint(f, l);
    else if (key == QLatin1String("disk")) p = disk(f, l);
    else if (key == QLatin1String("secureboot")) p = secureBoot(f, l);
    else if (key == QLatin1String("printers")) p = printers(f, l);
    else return {};
    static const QSet<QString> tries{QStringLiteral("speakers"), QStringLiteral("mic"), QStringLiteral("camera"),
                                     QStringLiteral("touchpad"), QStringLiteral("keys"), QStringLiteral("sleep")};
    p.insert(QStringLiteral("group"), groupOf(key));
    // A try is the person's: offered only where the part is there to try
    const QString v = p.value(QStringLiteral("verdict")).toString();
    p.insert(QStringLiteral("needsTry"), tries.contains(key) && (v == kUntried || !l.tried.value(key).isEmpty()));
    return p;
}

QVariantList decide(const Facts &f, const Live &l)
{
    QVariantList out;
    for (const QString &k : partKeys()) out << decidePart(k, f, l);
    return out;
}

QVariantMap counts(const QVariantList &parts)
{
    int works = 0, steps = 0, notyet = 0, nothere = 0, untried = 0;
    for (const QVariant &v : parts) {
        const QString x = v.toMap().value(QStringLiteral("verdict")).toString();
        if (x == kWorks) ++works;
        else if (x == kStep) ++steps;
        else if (x == kNotYet) ++notyet;
        else if (x == kNotHere) ++nothere;
        else ++untried;
    }
    return {{QStringLiteral("works"), works}, {QStringLiteral("step"), steps}, {QStringLiteral("notyet"), notyet},
            {QStringLiteral("nothere"), nothere}, {QStringLiteral("untried"), untried}};
}

QVariantMap headline(const QVariantList &parts)
{
    const QVariantMap c = counts(parts);
    const int steps = c.value(QStringLiteral("step")).toInt(), notyet = c.value(QStringLiteral("notyet")).toInt();
    QStringList missing;
    bool serious = false, noInstall = false;
    for (const QVariant &v : parts) {
        const QVariantMap p = v.toMap();
        if (p.value(QStringLiteral("verdict")).toString() != kNotYet) continue;
        const QString k = p.value(QStringLiteral("key")).toString();
        if (k == QLatin1String("disk") || k == QLatin1String("secureboot")) noInstall = true;
        if (k == QLatin1String("graphics") || k == QLatin1String("wifi") || k == QLatin1String("touchpad")) serious = true;
        missing << k;
    }
    QString title, text, tone = QStringLiteral("ok");
    if (noInstall) {
        tone = QStringLiteral("bad");
        title = Words::tr("Not yet: Zirah can’t be installed on this computer as it is");
        text = Words::tr("Try Zirah from the stick still works. What stands in the way is below, with what it needs.");
    } else if (serious) {
        tone = QStringLiteral("warn");
        title = Words::tr("Zirah works on this computer, but not all of it yet");
        text = Words::tr("Something you’d use every day doesn’t work yet. Below is what, and what helps meanwhile.");
    } else {
        title = steps == 0 ? Words::tr("Yes, Zirah works on this computer") : Words::tr("Yes, Zirah works on this computer, after %n step(s)", nullptr, steps);
        if (notyet == 1 && missing.first() == QLatin1String("fingerprint"))
            text = Words::tr("One part doesn’t work yet: the fingerprint reader. You’d sign in with your password instead.");
        else if (notyet > 0)
            text = Words::tr("Not working yet: %n part(s). Below is what, and what helps meanwhile.", nullptr, notyet);
        else if (steps > 0)
            text = Words::tr("Each step is below, in plain words, with what it needs.");
        else
            text = Words::tr("Everything we looked at works as it is.");
    }
    if (c.value(QStringLiteral("untried")).toInt() > 0 && !noInstall)
        text += QLatin1Char(' ') + Words::tr("%n thing(s) left for you to try.", nullptr, c.value(QStringLiteral("untried")).toInt());
    return {{QStringLiteral("title"), title}, {QStringLiteral("text"), text}, {QStringLiteral("tone"), tone}};
}

QString shortName(const QString &pciName)
{
    Pci p;
    p.name = pciName;
    return cardName(p);
}

QJsonObject computerOf(const Facts &f)
{
    QJsonArray gpus;
    QString wifiName;
    for (const Pci &p : f.pci) {
        if (isGraphics(p)) gpus.append(cardName(p));
        if (isWifiCard(p) && wifiName.isEmpty()) wifiName = cardName(p);
    }
    const double memGb = double(f.memoryBytes) / (1024.0 * 1024 * 1024);
    // Sold as 8, 16, 32: the kernel keeps a little for itself
    int sold = 1;
    while (sold < 4096 && sold < memGb * 0.94) sold *= 2;
    if (sold > memGb * 1.25) sold = sold * 3 / 4;   // 6, 12, 24 GB
    return {{QStringLiteral("maker"), f.maker.left(60)}, {QStringLiteral("model"), f.model.left(80)}, {QStringLiteral("cpu"), f.cpu.left(80)},
            {QStringLiteral("memory"), f.memoryBytes > 0 ? QStringLiteral("%1 GB").arg(sold) : QString()}, {QStringLiteral("gpu"), gpus},
            {QStringLiteral("wifi"), wifiName.left(60)}, {QStringLiteral("chassis"), f.chassis}};
}

QJsonObject report(const QString &id, const Facts &f, const QVariantList &parts, const QString &zirah, const QString &arch, bool fromStick,
                   qint64 madeSecs, int tookSecs, const QString &text)
{
    QJsonArray list;
    for (const QVariant &v : parts) {
        const QVariantMap p = v.toMap();
        QJsonObject o{{QStringLiteral("key"), p.value(QStringLiteral("key")).toString()},
                      {QStringLiteral("verdict"), p.value(QStringLiteral("verdict")).toString()},
                      {QStringLiteral("value"), p.value(QStringLiteral("value")).toString().left(200)},
                      {QStringLiteral("detail"), p.value(QStringLiteral("detail")).toString().left(300)}};
        const QString step = p.value(QStringLiteral("step")).toMap().value(QStringLiteral("id")).toString();
        if (!step.isEmpty()) o.insert(QStringLiteral("step"), step);
        if (p.value(QStringLiteral("step")).toMap().value(QStringLiteral("done")).toBool()) o.insert(QStringLiteral("stepDone"), true);
        list.append(o);
    }
    return {{QStringLiteral("format"), 1},
            {QStringLiteral("id"), id},
            {QStringLiteral("made"), QDateTime::fromSecsSinceEpoch(madeSecs, QTimeZone::UTC).toString(Qt::ISODate)},
            {QStringLiteral("zirah"), zirah},
            {QStringLiteral("arch"), arch},
            {QStringLiteral("fromStick"), fromStick},
            {QStringLiteral("took"), tookSecs},
            {QStringLiteral("computer"), computerOf(f)},
            {QStringLiteral("parts"), list},
            {QStringLiteral("text"), text}};
}

QString reportText(const Facts &f, const QVariantList &parts, const QString &zirah, const QString &arch, qint64 madeSecs, int tookSecs, bool fromStick)
{
    static const QHash<QString, const char *> names{
        {QStringLiteral("wifi"), QT_TRANSLATE_NOOP("DoctorPc", "Wi-Fi")},          {QStringLiteral("bluetooth"), QT_TRANSLATE_NOOP("DoctorPc", "Bluetooth")},
        {QStringLiteral("speakers"), QT_TRANSLATE_NOOP("DoctorPc", "Speakers")},   {QStringLiteral("mic"), QT_TRANSLATE_NOOP("DoctorPc", "Microphone")},
        {QStringLiteral("camera"), QT_TRANSLATE_NOOP("DoctorPc", "Camera")},       {QStringLiteral("graphics"), QT_TRANSLATE_NOOP("DoctorPc", "Graphics")},
        {QStringLiteral("touchpad"), QT_TRANSLATE_NOOP("DoctorPc", "Touchpad")},   {QStringLiteral("keys"), QT_TRANSLATE_NOOP("DoctorPc", "Keyboard keys")},
        {QStringLiteral("sleep"), QT_TRANSLATE_NOOP("DoctorPc", "Sleep and wake")}, {QStringLiteral("battery"), QT_TRANSLATE_NOOP("DoctorPc", "Battery")},
        {QStringLiteral("fingerprint"), QT_TRANSLATE_NOOP("DoctorPc", "Fingerprint")}, {QStringLiteral("disk"), QT_TRANSLATE_NOOP("DoctorPc", "Disk")},
        {QStringLiteral("secureboot"), QT_TRANSLATE_NOOP("DoctorPc", "Secure Boot")}, {QStringLiteral("printers"), QT_TRANSLATE_NOOP("DoctorPc", "Printers and scanners")},
    };
    const QHash<QString, QString> verdicts{{kWorks, Words::tr("works")}, {kStep, Words::tr("after a step")}, {kNotYet, Words::tr("not yet")},
                                           {kNotHere, Words::tr("not here")}, {kUntried, Words::tr("not tried")}};
    const QJsonObject c = computerOf(f);
    QStringList out;
    out << Words::tr("Zirah check · format 1");
    const QString who = (c.value(QStringLiteral("maker")).toString() + QLatin1Char(' ') + c.value(QStringLiteral("model")).toString()).simplified();
    out << (who.isEmpty() ? Words::tr("A computer") : who) + QStringLiteral(" · ")
               + QLocale().toString(QDateTime::fromSecsSinceEpoch(madeSecs), QLocale::ShortFormat);
    QStringList facts{QStringLiteral("Zirah ") + zirah + QLatin1Char(' ') + arch + (fromStick ? Words::tr(", from the stick") : QString())};
    if (!f.cpu.isEmpty()) facts << f.cpu;
    if (!c.value(QStringLiteral("memory")).toString().isEmpty()) facts << c.value(QStringLiteral("memory")).toString();
    out << facts.join(QStringLiteral(" · "));
    out << Words::tr("Took %1 min %2 s").arg(tookSecs / 60).arg(tookSecs % 60);
    out << QString();
    for (const QVariant &v : parts) {
        const QVariantMap p = v.toMap();
        const QString key = p.value(QStringLiteral("key")).toString();
        QStringList bits;
        const QString detail = p.value(QStringLiteral("detail")).toString(), value = p.value(QStringLiteral("value")).toString();
        if (!value.isEmpty()) bits << value;
        if (!detail.isEmpty() && key != QLatin1String("secureboot") && key != QLatin1String("printers")) bits << detail;
        const QVariantMap st = p.value(QStringLiteral("step")).toMap();
        if (!st.isEmpty()) bits << st.value(QStringLiteral("title")).toString();
        out << QStringLiteral("%1: %2 · %3").arg(QCoreApplication::translate("DoctorPc", names.value(key)), verdicts.value(p.value(QStringLiteral("verdict")).toString()),
                                                bits.join(QStringLiteral(" · ")));
    }
    out << QString() << Words::tr("Taken out on this computer: networks, names, addresses, serial numbers.");
    return out.join(QLatin1Char('\n'));
}

}   // namespace pc
