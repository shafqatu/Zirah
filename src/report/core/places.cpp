// SPDX-License-Identifier: GPL-3.0-or-later
#include "places.h"

#include "../../netmonitor/lookup.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QSet>

namespace weekly
{
namespace
{
// Browsers by the names they go by, for those without a desktop file here:
// "Firefox", "Google Chrome" from Windows, a browser's own program
bool browserName(const QString &text)
{
    static const QStringList names{"firefox", "librewolf", "waterfox", "floorp", "zen browser", "zen_browser", "chromium", "google chrome", "google-chrome", "com.google.chrome",
                                   "microsoft edge", "microsoft-edge", "com.microsoft.edge", "msedge", "brave", "vivaldi", "opera", "epiphany", "gnome web",
                                   "falkon", "qutebrowser", "tor browser", "torbrowser", "mullvad browser", "konqueror", "midori"};
    const QString t = text.toLower();
    for (const QString &n : names) {
        const qsizetype at = t.indexOf(n);
        if (at < 0) continue;
        // A whole word: "opera" isn't in "operations"
        const qsizetype end = at + n.size();
        if ((at == 0 || !t.at(at - 1).isLetter()) && (end == t.size() || !t.at(end).isLetter())) return true;
    }
    return false;
}

QString bare(const QString &text)
{
    QString out;
    for (const QChar c : text.toLower()) if (c.isLetterOrNumber()) out += c;
    return out;
}
}

QString classOf(const QString &key, const QString &kind, const QString &name, const QStringList &categories)
{
    const QString id = key.section(u':', 1);
    if (key == QLatin1String("zirah:clouds")) return QStringLiteral("cloud");
    if (kind == QLatin1String("site")) return QStringLiteral("web");
    if (kind == QLatin1String("container") || kind == QLatin1String("once") || key.startsWith(QLatin1String("script:")) || key.startsWith(QLatin1String("tool:")))
        return QStringLiteral("chosen");
    if (browserName(name) || browserName(id) || categories.contains(QLatin1String("WebBrowser"))) return QStringLiteral("browser");
    // Where these go is what the person reads, plays or fetches with them
    if (id == QLatin1String("org.zirah.Mail") || id == QLatin1String("org.zirah.Calendar") || id.endsWith(QLatin1String("/zirah-pim")) || categories.contains(QLatin1String("Email")))
        return QStringLiteral("mail");
    // Zirah itself, and those of its apps that only ever go to one place of their own.
    // The others (Downloads, Notes' web pictures, Video…) go where the person sends them
    static const QSet<QString> own{"system", "zirah:weather", "zirah:dictionary", "zirah:viruses", "zirah:wallpapers", "app:org.zirah.Weather", "app:org.zirah.Dictionary"};
    if (own.contains(key)) return QStringLiteral("zirah");
    if (kind == QLatin1String("system") || key.startsWith(QLatin1String("zirah:")) || id.startsWith(QLatin1String("org.zirah."))
        || id.startsWith(QLatin1String("/usr/bin/zirah-")) || id.startsWith(QLatin1String("/usr/libexec/zirah/")))
        return QStringLiteral("chosen");
    static const QSet<QString> chosen{"News", "Feed", "FileTransfer", "P2P", "Player", "AudioVideoPlayer", "TV", "RemoteAccess", "TerminalEmulator", "Audio", "Video"};
    for (const QString &c : categories) if (chosen.contains(c)) return QStringLiteral("chosen");
    return QStringLiteral("app");
}

bool namesKept(const QString &cls) { return cls == QLatin1String("app") || cls == QLatin1String("zirah"); }
bool watched(const QString &cls) { return cls == QLatin1String("app"); }

QString siteOf(const QString &rawHost)
{
    QString host = rawHost.trimmed().toLower();
    while (host.endsWith(u'.')) host.chop(1);
    if (host.isEmpty() || !QHostAddress(host).isNull()) return host;
    const QStringList parts = host.split(u'.', Qt::SkipEmptyParts);
    if (parts.size() <= 2) return host;
    // Where many different people's places share one name, the name before it counts too
    static const QSet<QString> shared{"github.io", "gitlab.io", "pages.dev", "workers.dev", "web.app", "netlify.app", "vercel.app", "herokuapp.com", "cloudfront.net",
                                      "amazonaws.com", "azurewebsites.net", "cloudapp.net", "appspot.com", "firebaseio.com", "blogspot.com", "duckdns.org", "ngrok.io",
                                      "digitaloceanspaces.com", "fly.dev", "onrender.com", "r2.dev", "trycloudflare.com"};
    static const QSet<QString> second{"co", "com", "net", "org", "gov", "ac", "edu", "or", "ne", "go", "gob", "gouv", "nom", "ltd", "plc", "sch", "id", "web", "info", "biz"};
    int take = 2;
    const QString last2 = parts.mid(parts.size() - 2).join(u'.');
    if (shared.contains(last2) || (parts.last().size() == 2 && second.contains(parts.at(parts.size() - 2)))) take = 3;
    return parts.mid(parts.size() - take).join(u'.');
}

bool isMaker(const QString &host, const QString &key, const QString &name)
{
    const QString site = siteOf(host);
    if (site.isEmpty() || !QHostAddress(site).isNull()) return false;
    const QString label = bare(site.section(u'.', 0, 0));
    if (label.size() < 3) return false;
    const QString wanted = bare(name);
    if (wanted.size() >= 4 && (label.contains(wanted) || (label.size() >= 4 && wanted.startsWith(label)))) return true;
    // com.slack.Slack → slack.com; io.github.someone.App says nothing about its maker's site
    const QStringList id = key.section(u':', 1).split(u'.', Qt::SkipEmptyParts);
    static const QSet<QString> hosts{"github", "gitlab", "codeberg", "sourceforge", "flathub", "sr", "gnome", "kde", "freedesktop"};
    if (id.size() >= 3 && !id.at(1).contains(u'/') && !hosts.contains(id.at(1).toLower()))
        return site == id.at(1).toLower() + u'.' + id.at(0).toLower();
    return false;
}

Whose lookUp(const QString &host, const QString &ip)
{
    Whose w;
    w.country = netmon::countryOf(ip);
    if (const netmon::Service s = netmon::serviceOf(host); s.known) w.who = s.service.isEmpty() ? s.company : s.service;
    return w;
}

QStringList categoriesOf(const QString &key)
{
    const QString prefix = key.section(u':', 0, 0), id = key.section(u':', 1);
    if ((prefix != QLatin1String("app") && prefix != QLatin1String("flatpak")) || id.isEmpty() || id.contains(u'/') || id.startsWith(u'.')) return {};
    const QStringList dirs{QDir::homePath() + QStringLiteral("/.local/share/applications"), QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/applications"),
                           QStringLiteral("/var/lib/flatpak/exports/share/applications"), QStringLiteral("/usr/local/share/applications"), QStringLiteral("/usr/share/applications")};
    for (const QString &dir : dirs) {
        QFile f(dir + u'/' + id + QStringLiteral(".desktop"));
        if (!f.open(QIODevice::ReadOnly)) continue;
        bool entry = false;
        for (const QByteArray &line : f.read(256 * 1024).split('\n')) {
            if (line.startsWith('[')) entry = line.startsWith("[Desktop Entry]");
            else if (entry && line.startsWith("Categories=")) return QString::fromUtf8(line.mid(11)).trimmed().split(u';', Qt::SkipEmptyParts);
        }
    }
    return {};
}
}
