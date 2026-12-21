// SPDX-License-Identifier: GPL-3.0-or-later
#include "scanargs.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

namespace scanargs {

bool inside(const QString &path, const QString &dir)
{
    if (path.isEmpty() || dir.isEmpty() || path.contains(QChar(0))) return false;
    const QString root = QDir::cleanPath(dir);
    const QString full = QDir::cleanPath(QDir::isAbsolutePath(path) ? path : root + u'/' + path);
    if (!full.startsWith(root + u'/')) return false;
    // The folder it lands in must still be inside once links are followed,
    // and the file itself mustn't be a link that scanimage would write through
    const QString realRoot = QFileInfo(root).canonicalFilePath();
    const QString realParent = QFileInfo(QFileInfo(full).absolutePath()).canonicalFilePath();
    if (realRoot.isEmpty() || realParent.isEmpty()) return false;
    if (realParent != realRoot && !realParent.startsWith(realRoot + u'/')) return false;
    return !QFileInfo(full).isSymLink();
}

QString check(const QStringList &argv, const QString &dir)
{
    if (argv.isEmpty()) return QStringLiteral("Nothing to run.");
    if (argv.first() != QLatin1String("scanimage") && argv.first() != QLatin1String("/usr/bin/scanimage"))
        return QStringLiteral("Only scanimage can be run.");
    const QString outside = QStringLiteral("scanimage may only write in %1.").arg(dir);
    // scanimage's short options, as its getopt reads them: these take a value
    // (-l -t -x -y are the scan area, which scanimage adds for every scanner),
    // -B and -b may have one stuck on, and these are plain switches. Anything
    // else is refused rather than guessed at.
    static const QString withValue = QStringLiteral("difltxy"), flags = QStringLiteral("hLvVTAnp");
    for (int i = 1; i < argv.size(); ++i) {
        const QString a = argv.at(i);
        if (a.contains(QChar(0))) return QStringLiteral("That argument can’t be used.");
        if (a.startsWith(QLatin1String("--"))) {
            const qsizetype eq = a.indexOf(u'=');
            const QString name = a.mid(2, eq < 0 ? -1 : eq - 2);
            // getopt takes any start of a long name that fits only one option,
            // so every start of "output-file" counts as it (and of "batch",
            // whose file names follow '=')
            if (eq < 0 && name.isEmpty()) continue;   // "--": the rest is still checked as below
            if (QStringLiteral("output-file").startsWith(name)) {
                const QString path = eq >= 0 ? a.mid(eq + 1) : (i + 1 < argv.size() ? argv.at(++i) : QString());
                if (!inside(path, dir)) return outside;
            } else if (eq >= 0 && QStringLiteral("batch").startsWith(name)) {
                if (!inside(a.mid(eq + 1), dir)) return outside;
            }
            continue;
        }
        if (a.size() < 2 || !a.startsWith(u'-')) continue;   // a value, or a word scanimage ignores
        for (qsizetype j = 1; j < a.size(); ++j) {
            const QChar c = a.at(j);
            const QString rest = a.mid(j + 1);
            if (c == u'o') {
                const QString path = !rest.isEmpty() ? rest : (i + 1 < argv.size() ? argv.at(++i) : QString());
                if (!inside(path, dir)) return outside;
                break;
            }
            if (withValue.contains(c)) {
                if (rest.isEmpty()) ++i;   // the value is the next argument
                break;
            }
            if (c == u'b') {   // batch, with an optional file name pattern stuck on
                if (!rest.isEmpty() && !inside(rest, dir)) return outside;
                break;
            }
            if (c == u'B') break;   // buffer size, an optional number stuck on
            if (!flags.contains(c)) return QStringLiteral("scanimage can’t be given -%1 here.").arg(c);
        }
    }
    return {};
}

QString checkEnv(const QJsonObject &vars, const QString &dir, QProcessEnvironment *env)
{
    static const QRegularExpression locale(QStringLiteral("^[A-Za-z0-9_.@:-]{1,64}$"));
    for (auto it = vars.constBegin(); it != vars.constEnd(); ++it) {
        const QString name = it.key();
        if (!it.value().isString()) return QStringLiteral("%1 must be text.").arg(name);
        const QString value = it.value().toString();
        if (name == QLatin1String("SANE_CONFIG_DIR")) {
            // Zirah Reader's own scanner list (scanners on USB, which ipp-usb
            // serves on this computer but can't announce), then SANE's own
            for (const QString &part : value.split(u':', Qt::SkipEmptyParts))
                if (QDir::cleanPath(part) != QLatin1String("/etc/sane.d") && !inside(part, dir))
                    return QStringLiteral("SANE_CONFIG_DIR may only name /etc/sane.d and folders in %1.").arg(dir);
        } else if (name == QLatin1String("LC_ALL") || name == QLatin1String("LANG") || name == QLatin1String("LANGUAGE")) {
            if (!locale.match(value).hasMatch()) return QStringLiteral("%1 isn’t a language.").arg(name);
        } else {
            return QStringLiteral("scanimage can’t be given %1.").arg(name);
        }
        env->insert(name, value);
    }
    return {};
}

}   // namespace scanargs
