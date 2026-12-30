// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// "Will Zirah work on this computer?" (board PcCheck): what /sys and /proc
// say about this computer's parts, read as anyone may read them (Try Zirah's
// guest has no administrator). Qt Core only; `root` is a made-up / for the
// tests. What needs a running service (iwd, BlueZ, PipeWire, fprintd, Avahi,
// zirah-updated, Install Zirah's disk list) is asked in app/thiscomputer.cpp,
// and core/pcdecide.h turns both into a verdict for each part.
#include <QList>
#include <QString>
#include <QStringList>

namespace pc {

struct Pci
{
    QString slot;       // 0000:01:00.0
    QString cls;        // six hex digits: 030000
    QString vendor;     // 10de
    QString device;     // 1f91
    QString driver;     // nvidia, i915, "" without one
    QString name;       // from pci.ids, "" when it isn't listed
    bool bootVga = false;
    QString id() const { return vendor + QLatin1Char(':') + device; }
};

struct Usb
{
    QString vendor, product;          // 27c6, 538c
    QString maker, name;              // the device's own words (manufacturer, product)
    QStringList interfaces;           // "07/01/02": class/subclass/protocol of each interface
    QStringList drivers;              // the interfaces' drivers
    QString id() const { return vendor + QLatin1Char(':') + product; }
    bool hasInterface(const QString &prefix) const;
};

// A storage controller that can hide disks from Linux: Intel's SATA controller
// in RAID mode (Rapid Storage Technology, RST), or Intel's Volume Management
// Device (VMD, newer Intel laptops). Linux drives VMD (its vmd driver), and the
// disks behind it are seen; RST's RAID mode can "remap" NVMe SSDs behind the
// SATA controller, where no Linux driver reaches them.
struct Storage
{
    QString slot;                     // 0000:00:17.0
    QString id;                       // 8086:282a
    QString kind;                     // rst | vmd
    QString driver;                   // ahci, vmd; "" without one: every disk behind it is hidden
    int hiddenNvme = -1;              // rst: the NVMe SSDs it hides, as Linux's ahci counts them
                                      // (remapped_nvme, readable by anyone); -1 not known
};

struct Facts
{
    // DMI: who made it and what it is
    QString maker, model, family;
    QString chassis;                  // laptop desktop tablet server other
    bool virtualMachine = false;
    QString cpu;                      // /proc/cpuinfo's model name, or the SoC's
    qint64 memoryBytes = 0;

    QList<Pci> pci;
    QList<Usb> usb;

    // Graphics: each card the kernel draws with
    struct Card { QString name, driver, vendor, device; bool bootVga = false; };
    QList<Card> cards;
    bool nvidiaLoaded = false;        // /sys/module/nvidia

    // Wi-Fi and Bluetooth
    QStringList wifiInterfaces;       // wlan0…
    QString wifiDriver;
    bool bluetoothAdapter = false;    // /sys/class/bluetooth/hci*
    struct Radio { QString type; bool soft = false, hard = false; };
    QList<Radio> radios;              // only blocked ones (common/radioswitch.h)

    // Sound: the kernel's sound cards (PipeWire's are asked apart)
    QStringList soundCards;           // /proc/asound/cards' names

    // Hands
    bool touchpad = false;
    QString touchpadName;
    bool keyboardLight = false;       // /sys/class/leds/*kbd_backlight*
    bool backlight = false;           // /sys/class/backlight

    // Camera: /sys/class/video4linux names
    QStringList cameras;

    // Power
    bool battery = false;
    QString sleepStates;              // /sys/power/state: "freeze mem disk"
    QString memSleep;                 // /sys/power/mem_sleep: "s2idle [deep]"

    // Disks: controllers that may hide some (Intel RST and VMD)
    QList<Storage> storage;

    // Start-up
    bool uefi = false;
    int secureBoot = -1;              // 1 on, 0 off, -1 none
    bool setupMode = false;
    QString tpm;                      // "2", "1.2", ""
};

/** Everything above, from `root` (empty: the real /). A few hundred small reads. */
Facts read(const QString &root = {});

/** "NVIDIA Corporation" / "TU116M [GeForce GTX 1660 Ti Mobile]" from pci.ids (vendor + device) */
QString pciName(const QString &vendor, const QString &device, const QString &root = {});

/** The class of a PCI device as people know it: 0300/0302/0380 → graphics … */
bool isGraphics(const Pci &p);
bool isWifiCard(const Pci &p);        // 0280 network controller
bool isAudio(const Pci &p);           // 0403 audio device, 0401 multimedia audio
bool isRaid(const Pci &p);            // Intel's: 0104 RAID (RST), and its VMD
bool isVmd(const Pci &p);             // Intel's VMD, by Linux's own list (drivers/pci/controller/vmd.c)
bool isCameraController(const Pci &p);// Intel IPU (0480) that wants a camera driver of its own

}   // namespace pc
