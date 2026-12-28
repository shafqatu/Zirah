#pragma once
// What a maker's printer or scanner driver (.deb) holds, read without running
// anything in it: its control fields, and in one pass through its files the
// CUPS and SANE parts it brings, the services it would start, and the chips
// its programs are made for (fits.h decides whether that suits this computer).
#include <QProcess>
#include <QString>
#include <QStringList>
#include <functional>

namespace printbox
{
struct DebFacts
{
    bool ok = false;
    QString error;                 // why it couldn't be read
    QString package, version, arch, maintainer, summary, homepage, depends;
    qint64 installedKB = 0;
    QStringList ppds;              // printer descriptions (PPD files, .drv, driver programs under cups/driver)
    QStringList filters, backends; // CUPS filters and backends
    QStringList sane;              // SANE drivers (libsane-*.so*) and their /etc/sane.d files
    QStringList services;          // init scripts it brings (/etc/init.d/NAME): started in the box
    QStringList kernel;            // kernel modules or DKMS: no box can take these
    QStringList elf;               // chips of its programs and libraries (amd64, i386, arm64, armhf, unknown)
    bool printer() const { return !ppds.isEmpty() || !filters.isEmpty() || !backends.isEmpty(); }
    bool scanner() const { return !sane.isEmpty(); }
};

/** Reads the package with dpkg-deb. prepare (when given) sets up each dpkg-deb
 *  before it starts, so the caller chooses who runs it: the printer box's
 *  service runs it as its own account, never as root. */
DebFacts readDeb(const QString &path, const std::function<void(QProcess &)> &prepare = {});

/** The maker, as people know it ("Canon", "Brother", "Epson", "HP"…), from the
 *  package's name, maintainer and summary (makers.h); "" when it can't be told */
QString makerOf(const DebFacts &d);
}
