// SPDX-License-Identifier: GPL-3.0-or-later
#include "detect.h"

#include <QRegularExpression>

namespace zirah::games
{
namespace
{
QString base(const QString &path) { return path.section(u'/', -1); }

// The words after a program's own name (python's "lutris-wrapper" is argv[1])
QStringList afterProgram(const QStringList &argv, const QString &program)
{
    for (int i = 0; i < argv.size() && i < 3; ++i)
        if (base(argv.at(i)) == program) return argv.mid(i + 1);
    return {};
}
} // namespace

QString appOfCgroup(const QString &dirName)
{
    static const QRegularExpression flatpak(QStringLiteral("^app-flatpak-(.+)-[0-9]+\\.scope$"));
    static const QRegularExpression zirah(QStringLiteral("^app-zirah-(.+)-[0-9]+\\.service$"));
    QRegularExpressionMatch m = flatpak.match(dirName);
    if (m.hasMatch()) return m.captured(1);
    m = zirah.match(dirName);
    if (m.hasMatch()) return m.captured(1);
    return {};
}

bool steamTool(const QString &appId)
{
    static const QStringList tools{
        QStringLiteral("228980"),                            // Steamworks Common Redistributables
        QStringLiteral("1070560"), QStringLiteral("1391110"), QStringLiteral("1628350"),   // Steam Linux Runtime 1, 2, 3
        QStringLiteral("1493710"), QStringLiteral("2180100"),   // Proton Experimental, Proton Hotfix
        QStringLiteral("1887720"), QStringLiteral("2348590"), QStringLiteral("2805730"), QStringLiteral("3658110"),   // Proton 7, 8, 9, 10
        QStringLiteral("1420170"), QStringLiteral("1580130"), QStringLiteral("1245040"),   // Proton 6.3, 6.3 again, 5.13
    };
    return tools.contains(appId);
}

Playing gameAmong(const QString &launcherAppId, const QList<Proc> &procs)
{
    Playing p;
    for (const Proc &proc : procs) {
        if (proc.argv.isEmpty()) continue;
        if (launcherAppId == QLatin1String("com.valvesoftware.Steam")) {
            const QStringList rest = afterProgram(proc.argv, QStringLiteral("reaper"));
            if (!rest.contains(QLatin1String("SteamLaunch"))) continue;
            for (const QString &a : rest) {
                if (a == QLatin1String("--")) break;
                if (!a.startsWith(QLatin1String("AppId="))) continue;
                const QString id = a.mid(6);
                bool ok = false;
                if (id.toULongLong(&ok) == 0 || !ok || steamTool(id)) break;
                p.launcher = QStringLiteral("steam");
                p.key = QStringLiteral("steam:") + id;
                p.steamAppId = id;
                p.pid = proc.pid;
                return p;
            }
        } else if (launcherAppId == QLatin1String("com.heroicgameslauncher.hgl")) {
            for (const QString &tool : {QStringLiteral("legendary"), QStringLiteral("gogdl"), QStringLiteral("nile")}) {
                const QStringList rest = afterProgram(proc.argv, tool);
                const int at = rest.indexOf(QStringLiteral("launch"));
                if (at < 0 || at + 1 >= rest.size()) continue;
                // gogdl launch PATH ID; the others launch ID
                const QString id = tool == QLatin1String("gogdl") ? rest.value(at + 2) : rest.value(at + 1);
                if (id.isEmpty() || id.startsWith(u'-')) continue;
                p.launcher = QStringLiteral("heroic");
                p.key = QStringLiteral("heroic:") + tool + u':' + id;
                if (tool == QLatin1String("legendary")) p.epicId = id;
                if (tool == QLatin1String("gogdl")) p.name = base(rest.value(at + 1));   // the game's folder
                p.pid = proc.pid;
                return p;
            }
        } else if (launcherAppId == QLatin1String("net.lutris.Lutris")) {
            const QStringList rest = afterProgram(proc.argv, QStringLiteral("lutris-wrapper"));
            if (rest.isEmpty() || rest.first().startsWith(u'-')) continue;
            p.launcher = QStringLiteral("lutris");
            p.key = QStringLiteral("lutris:") + rest.first();
            p.name = rest.first();
            p.pid = proc.pid;
            return p;
        }
    }
    return p;
}

QString steamManifestName(const QByteArray &acf)
{
    static const QRegularExpression re(QStringLiteral("^\\s*\"name\"\\s+\"((?:[^\"\\\\]|\\\\.)*)\""), QRegularExpression::MultilineOption);
    const QRegularExpressionMatch m = re.match(QString::fromUtf8(acf.left(256 * 1024)));
    if (!m.hasMatch()) return {};
    QString name = m.captured(1);
    name.replace(QLatin1String("\\\""), QLatin1String("\"")).replace(QLatin1String("\\\\"), QLatin1String("\\"));
    return name.left(120);
}
} // namespace zirah::games
