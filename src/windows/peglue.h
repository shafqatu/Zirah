// What zirah-windows reads from Windows program files: the shortcuts an
// installer made, the programs' icons and names. A thin layer over
// src/common/peinfo.h, so the rest doesn't depend on its exact names.
#pragma once

#include <QImage>
#include <QJsonObject>
#include <QString>

namespace zirahwindows
{
struct LinkFacts
{
    QString target;      // Windows form: C:\Program Files\X\x.exe
    QString args;
    QString workdir;     // Windows form, may be empty
    QString iconPath;    // Windows form, may be empty
    int iconIndex = 0;
    QString description;
};

struct VersionFacts
{
    QString product, company, description, version;
};

bool readLink(const QString &path, LinkFacts *out);
// A program's icon (index as in "file.exe,-101": negative = the resource id), or a null image
QImage programIcon(const QString &path, int index = 0);
VersionFacts versionOf(const QString &path);
// Everything the Installer shows, as `zirah-windows info` prints it
QJsonObject facts(const QString &path);
}
