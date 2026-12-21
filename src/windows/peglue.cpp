#include "peglue.h"

#include "peinfo.h"

namespace zirahwindows
{
bool readLink(const QString &path, LinkFacts *out)
{
    const peinfo::Shortcut s = peinfo::readShortcut(path);
    if (!s.ok || s.target.isEmpty()) return false;
    out->target = s.target;
    out->args = s.arguments;
    out->workdir = s.workingDir;
    out->iconPath = s.iconLocation;
    out->iconIndex = s.iconIndex;
    out->description = s.description;
    // "%SystemRoot%\…" icons are Windows' own: the program's icon reads better
    if (out->iconPath.startsWith(u'%')) out->iconPath.clear();
    return true;
}

QImage programIcon(const QString &path, int index) { return peinfo::icon(path, index, 256); }

VersionFacts versionOf(const QString &path)
{
    const peinfo::VersionInfo v = peinfo::readVersion(path);
    return {v.product, v.company, v.description, v.productVersion};
}

QJsonObject facts(const QString &path)
{
    const peinfo::Facts f = peinfo::read(path, peinfo::Check::Signature);
    QJsonObject o = f.toJson();
    // The names zirah-windows' own code reads
    if (!o.contains("company")) o.insert("company", f.publisher);
    if (!o.contains("product")) o.insert("product", f.name);
    if (!o.contains("version")) o.insert("version", f.versionText);
    if (!o.contains("description")) o.insert("description", f.version.description);
    return o;
}
}
