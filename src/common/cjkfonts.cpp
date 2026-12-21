#include "cjkfonts.h"

#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QGuiApplication>

namespace zirah::cjk {

QString fontDir() { return QStringLiteral("/usr/share/fonts/opentype/noto"); }

bool present() { return QFile::exists(fontDir() + QStringLiteral("/NotoSansCJK-Regular.ttc")); }

QStringList files()
{
    QStringList out;
    for (const QString &name : QDir(fontDir()).entryList({QStringLiteral("NotoSansCJK-*.ttc"), QStringLiteral("NotoSerifCJK-*.ttc")}, QDir::Files, QDir::Name))
        out << fontDir() + u'/' + name;
    return out;
}

bool registerInProcess()
{
    static bool done = false;
    if (done || !present() || !qGuiApp) return false;
    done = true;
    // Qt found them at start (they were here then): nothing to do
    if (QFontDatabase::families().contains(QStringLiteral("Noto Sans CJK SC"))) return false;
    bool added = false;
    for (const QString &f : files()) added = QFontDatabase::addApplicationFont(f) >= 0 || added;
    return added;
}

}   // namespace zirah::cjk
