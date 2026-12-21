#pragma once
// Virtual machines in Lockers: what a VM is on disk, and how QEMU is started
// for it. Shared by Lockers (the window, which makes and changes VMs) and
// zirah-vm (which starts one, as the person, in the user unit
// zirah-vm@NAME.service).
//
// A VM is a folder, ~/Virtual machines/NAME/:
//   vm.json        what it is (below)
//   disk.qcow2     its disk, growing as it fills (snapshots live inside it)
//   vars.qcow2     its firmware's settings (UEFI variables: boot order,
//                  Secure Boot keys), from the firmware's own template
//   tpm/           its virtual security chip (swtpm's state), when it has one
//   snapshots/     a picture of the screen for each snapshot, and the chip's
//                  state for snapshots taken while it was stopped
//   screen.png     its screen when it last ran (Lockers' card)
//   qemu.log       what QEMU said the last time it started
// While it runs, $XDG_RUNTIME_DIR/zirah-vm/NAME/ holds QEMU's control
// sockets (qmp-app.sock for Lockers, qmp-win.sock for its window,
// qmp-copy.sock for its copies), the guest agent's (qga.sock), the helpers'
// sockets (swtpm, virtiofsd per shared folder) and its pid. While a copy is
// made as it runs, .copy-fleece.qcow2 in its folder holds what the disk had
// before it changed (src/lockers/copy).
//
// No libvirt: QEMU runs as the person, under the AppArmor profile
// zirah-qemu (/etc/apparmor.d/zirah.qemu), with its own seccomp sandbox
// (-sandbox), and opens only its own folder; the disc image is handed to it
// as an open file (-add-fd), so it never needs the rest of the home folder.
//
// vm.json: { name, os, kind (linux|windows|zirah|other), arch (aarch64|x86_64),
//   cores, memoryMB, diskGB, secureBoot, tpm, network (online|none),
//   disc (an .iso's path, or ""), shares: [{ path, tag, readOnly }],
//   sound, clipboard, created, snapshots: [{ tag, label, when, memory }],
//   loadOnStart (a snapshot to start from, once), lastError }
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <optional>

namespace vm
{
// ~/Virtual machines (the folder people see in Files)
QString homeDir();
QString dirOf(const QString &name);
// $XDG_RUNTIME_DIR/zirah-vm/NAME
QString runDir(const QString &name);
// Where passt's socket goes: the VM's folder (passt's own AppArmor profile
// lets it write sockets in the home folder, not in /run/user)
QString passtSocket(const QString &name);
// Names as for containers: a-z, 0-9 and dashes, starting with a letter or digit
bool validName(const QString &name);

QJsonObject load(const QString &name);
bool save(const QString &name, const QJsonObject &cfg);
QStringList names();

// This computer's chip, as QEMU names it: aarch64 or x86_64
QString hostArch();
QString qemuBinary(const QString &arch);
bool qemuPresent(const QString &arch = QString());
QString qemuImg();
// /dev/kvm can be opened (full speed for a VM with this computer's chip)
bool kvmUsable();
// QEMU's version (from the add-on), "" when it isn't here
QString qemuVersion();

// UEFI firmware, from QEMU's firmware descriptions (/usr/share/qemu/firmware)
struct Firmware {
    QString code, vars;            // the code (read-only) and the settings template
    QString codeFormat = QStringLiteral("raw"), varsFormat = QStringLiteral("raw");
    bool secureBoot = false;       // has Secure Boot
    bool enrolled = false;         // Microsoft's keys are in its template
    bool smm = false;              // needs SMM (x86-64 Secure Boot)
    QString descriptor;
};
std::optional<Firmware> firmware(const QString &arch, bool secureBoot);

// The disc image's facts: { name, size, label, os, kind, arch, found }.
// Reads the ISO 9660 volume name and looks for the UEFI start file
// (EFI/BOOT/BOOTAA64.EFI or BOOTX64.EFI), then the name's words (arm64,
// amd64, A64FRE, X64FRE).
QJsonObject probeDisc(const QString &path);

// QEMU's command line for a VM. isoFd: the disc image, opened read-only
// (-1: none). kvm: this computer's chip, with KVM. error: why it can't start.
QStringList qemuArgs(const QString &name, const QJsonObject &cfg, const Firmware &fw, bool kvm, int isoFd, QString *error);

// Human words
QString archWords(const QString &arch);   // "arm64", "x86-64"
}
