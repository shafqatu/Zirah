#pragma once
// Software packages you installed, remembered so that (as the InstallDrag
// board designs) the package in Downloads shows as installed and faded in
// Files, and a day later Zirah offers to move it to the Trash, since it's no
// longer needed. ~/.local/state/zirah/installed-packages.json, yours alone.
#include <QList>
#include <QString>

namespace zirah
{
struct InstalledPackage {
    QString path, name, appId;
    qint64 size = 0, mtime = 0, installedAt = 0;
    bool offered = false, kept = false;
};

// The Installer, after installing it
void rememberInstalled(const QString &path, const QString &name, const QString &appId);
// The same file (same size and time) was installed
bool wasInstalled(const QString &path);
// Installed at least a day ago, still there and unchanged, not offered yet
QList<InstalledPackage> packagesToOffer(qint64 now);
void markOffered(const QString &path);
// "Keep": never offer again; Trash or gone: forget it
void markKept(const QString &path);
void forgetInstalled(const QString &path);
}
