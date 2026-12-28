#pragma once
// Whether a maker's printer or scanner driver (a .deb) can go into the
// printer box on this computer, by the chip it was made for (docs/design.md,
// "The printer box"; the board's pick P6: a driver made only for Intel and
// AMD PCs, on an ARM computer, is said so before anything goes in, and FEX
// is not tried). Header only: the Installer (src/common/packageinfo.cpp) and
// the printer box's own service (src/printbox) decide the same way.
//
// debArch is the package's Architecture field; elf the chips of the programs
// and libraries inside it (amd64, i386, arm64, armhf, unknown), as read from
// their ELF headers; host this computer's, in dpkg's words (amd64, arm64).
#include <QString>
#include <QStringList>

namespace printbox
{
/** "" when it fits; "intel": made only for Intel and AMD PCs (this computer is
 *  ARM); "arm": made only for ARM computers (this one is Intel or AMD);
 *  "arm32": made only for 32-bit ARM boards; "other": another kind */
inline QString chipBlock(const QString &debArch, const QStringList &elf, const QString &host)
{
    const bool x86 = elf.contains(QStringLiteral("amd64")) || elf.contains(QStringLiteral("i386"));
    const bool a64 = elf.contains(QStringLiteral("arm64")), a32 = elf.contains(QStringLiteral("armhf"));
    if (host == QStringLiteral("arm64")) {
        if (debArch == QStringLiteral("amd64") || debArch == QStringLiteral("i386")) return QStringLiteral("intel");
        if (debArch == QStringLiteral("armhf")) return QStringLiteral("arm32");
        if (debArch == QStringLiteral("arm64")) return {};
        if (debArch != QStringLiteral("all")) return QStringLiteral("other");
        // "all", with programs inside: what they are decides
        if (a64) return {};
        if (x86) return QStringLiteral("intel");
        if (a32) return QStringLiteral("arm32");
        return {};
    }
    if (host == QStringLiteral("amd64")) {
        if (debArch == QStringLiteral("arm64") || debArch == QStringLiteral("armhf")) return QStringLiteral("arm");
        if (debArch == QStringLiteral("amd64") || debArch == QStringLiteral("i386")) return {};
        if (debArch != QStringLiteral("all")) return QStringLiteral("other");
        if (x86) return {};
        if (a64 || a32) return QStringLiteral("arm");
        return {};
    }
    return debArch == QStringLiteral("all") || debArch == host ? QString() : QStringLiteral("other");
}

/** On an Intel or AMD PC: the driver has 32-bit programs (Canon's CAPT, Brother's
 *  older drivers), so the box takes Debian's 32-bit libraries too */
inline bool needs32bit(const QString &debArch, const QStringList &elf, const QString &host)
{
    return host == QStringLiteral("amd64") && (debArch == QStringLiteral("i386") || elf.contains(QStringLiteral("i386")));
}

/** The chip an ELF header (its first 20 bytes) is for, in dpkg's words; "" when it isn't one */
inline QString elfChip(const char *h, qsizetype n)
{
    if (n < 20 || h[0] != 0x7f || h[1] != 'E' || h[2] != 'L' || h[3] != 'F') return {};
    const bool little = h[5] == 1;
    const unsigned char *u = reinterpret_cast<const unsigned char *>(h);
    const unsigned machine = little ? unsigned(u[18] | (u[19] << 8)) : unsigned((u[18] << 8) | u[19]);
    switch (machine) {
    case 0x3E: return QStringLiteral("amd64");
    case 0xB7: return QStringLiteral("arm64");
    case 0x03: return QStringLiteral("i386");
    case 0x28: return QStringLiteral("armhf");
    default: return QStringLiteral("unknown");
    }
}
}
