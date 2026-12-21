#include "storematch.h"

#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QSysInfo>
#include <QUrl>
#include <QXmlStreamReader>

#include <functional>

#include <zlib.h>

namespace storematch
{
namespace
{
QString flatpakArch()
{
    const QString cpu = QSysInfo::currentCpuArchitecture();
    if (cpu == QStringLiteral("arm64")) return QStringLiteral("aarch64");
    return cpu;   // x86_64
}

QString dataFolder() { return QStringLiteral("/var/lib/flatpak/appstream/flathub/%1/active").arg(flatpakArch()); }

// "Orbit Browser" and "orbit-browser" are the same name
QString plain(const QString &s)
{
    QString out;
    for (const QChar c : s.toLower())
        if (c.isLetterOrNumber()) out += c;
    return out;
}

// www.orbit.example.com -> example.com (good enough for "the same site")
QString site(const QString &url)
{
    const QStringList parts = QUrl(url.trimmed()).host().toLower().split(u'.', Qt::SkipEmptyParts);
    if (parts.size() < 2) return {};
    // Two-part public suffixes like co.uk keep three labels
    const bool shortSecond = parts.size() >= 3 && parts.at(parts.size() - 2).size() <= 3 && parts.last().size() == 2;
    return parts.mid(parts.size() - (shortSecond ? 3 : 2)).join(u'.');
}

// "Firefox Setup 133.0 (x64)" -> "firefox"; "VLC media player" -> "vlcmediaplayer"
QString windowsName(const QString &s)
{
    QString n = s.toLower();
    static const QRegularExpression noise(QStringLiteral("\\((64|32)[- ]?bit\\)|\\b(x64|x86|amd64|arm64|win32|win64|64[- ]?bit|32[- ]?bit|setup|installer|install|portable|for windows|windows)\\b|\\bv?\\d+(\\.\\d+)*\\b"));
    n.replace(noise, QStringLiteral(" "));
    return plain(n);
}

// The words that name a maker ("Mozilla Corporation" -> mozilla)
QSet<QString> makerWords(const QString &s)
{
    static const QSet<QString> common{QStringLiteral("inc"), QStringLiteral("corporation"), QStringLiteral("corp"), QStringLiteral("ltd"),
                                      QStringLiteral("llc"), QStringLiteral("gmbh"), QStringLiteral("foundation"), QStringLiteral("software"),
                                      QStringLiteral("team"), QStringLiteral("the"), QStringLiteral("and"), QStringLiteral("project"),
                                      QStringLiteral("development"), QStringLiteral("contributors"), QStringLiteral("limited"), QStringLiteral("company")};
    QSet<QString> out;
    for (const QString &w : s.toLower().split(QRegularExpression(QStringLiteral("[^a-z0-9]+")), Qt::SkipEmptyParts))
        if (w.size() >= 3 && !common.contains(w)) out.insert(w);
    return out;
}

// Well-known Windows programs and their Flathub ids (offered only when the store has them)
QString knownWindowsApp(const QString &name)
{
    static const QHash<QString, QString> known{
        {QStringLiteral("firefox"), QStringLiteral("org.mozilla.firefox")}, {QStringLiteral("mozillafirefox"), QStringLiteral("org.mozilla.firefox")},
        {QStringLiteral("thunderbird"), QStringLiteral("org.mozilla.Thunderbird")}, {QStringLiteral("mozillathunderbird"), QStringLiteral("org.mozilla.Thunderbird")},
        {QStringLiteral("googlechrome"), QStringLiteral("com.google.Chrome")}, {QStringLiteral("chrome"), QStringLiteral("com.google.Chrome")},
        {QStringLiteral("vlcmediaplayer"), QStringLiteral("org.videolan.VLC")}, {QStringLiteral("vlc"), QStringLiteral("org.videolan.VLC")},
        {QStringLiteral("gimp"), QStringLiteral("org.gimp.GIMP")}, {QStringLiteral("inkscape"), QStringLiteral("org.inkscape.Inkscape")},
        {QStringLiteral("libreoffice"), QStringLiteral("org.libreoffice.LibreOffice")}, {QStringLiteral("audacity"), QStringLiteral("org.audacityteam.Audacity")},
        {QStringLiteral("blender"), QStringLiteral("org.blender.Blender")}, {QStringLiteral("obsstudio"), QStringLiteral("com.obsproject.Studio")},
        {QStringLiteral("discord"), QStringLiteral("com.discordapp.Discord")}, {QStringLiteral("spotify"), QStringLiteral("com.spotify.Client")},
        {QStringLiteral("telegramdesktop"), QStringLiteral("org.telegram.desktop")}, {QStringLiteral("telegram"), QStringLiteral("org.telegram.desktop")},
        {QStringLiteral("signal"), QStringLiteral("org.signal.Signal")}, {QStringLiteral("slack"), QStringLiteral("com.slack.Slack")},
        {QStringLiteral("zoom"), QStringLiteral("us.zoom.Zoom")}, {QStringLiteral("zoomworkplace"), QStringLiteral("us.zoom.Zoom")},
        {QStringLiteral("steam"), QStringLiteral("com.valvesoftware.Steam")}, {QStringLiteral("visualstudiocode"), QStringLiteral("com.visualstudio.code")},
        {QStringLiteral("microsoftvisualstudiocode"), QStringLiteral("com.visualstudio.code")}, {QStringLiteral("vscodium"), QStringLiteral("com.vscodium.codium")},
        {QStringLiteral("krita"), QStringLiteral("org.kde.krita")}, {QStringLiteral("kdenlive"), QStringLiteral("org.kde.kdenlive")},
        {QStringLiteral("handbrake"), QStringLiteral("fr.handbrake.ghb")}, {QStringLiteral("brave"), QStringLiteral("com.brave.Browser")},
        {QStringLiteral("bravebrowser"), QStringLiteral("com.brave.Browser")}, {QStringLiteral("bitwarden"), QStringLiteral("com.bitwarden.desktop")},
        {QStringLiteral("keepassxc"), QStringLiteral("org.keepassxc.KeePassXC")}, {QStringLiteral("shotcut"), QStringLiteral("org.shotcut.Shotcut")},
        {QStringLiteral("qbittorrent"), QStringLiteral("org.qbittorrent.qBittorrent")}, {QStringLiteral("filezilla"), QStringLiteral("org.filezillaproject.Filezilla")},
        {QStringLiteral("obsidian"), QStringLiteral("md.obsidian.Obsidian")}, {QStringLiteral("postman"), QStringLiteral("com.getpostman.Postman")},
        {QStringLiteral("dropbox"), QStringLiteral("com.dropbox.Client")}, {QStringLiteral("heroicgameslauncher"), QStringLiteral("com.heroicgameslauncher.hgl")},
        {QStringLiteral("darktable"), QStringLiteral("org.darktable.Darktable")}, {QStringLiteral("element"), QStringLiteral("im.riot.Riot")}};
    return known.value(name);
}

struct Component
{
    QString id, name, developer, summary, homepage, icon;
    QStringList launchables;
};

// Reads the gzip'd (or plain) XML a chunk at a time and hands each desktop app to `take`; stops when it returns true
void readComponents(const QString &path, const std::function<bool(const Component &)> &take)
{
    gzFile gz = gzopen(QFile::encodeName(path).constData(), "rb");
    if (!gz) return;
    QXmlStreamReader xml;
    char buf[1 << 16];
    Component c;
    bool inComponent = false, wanted = false, inDeveloper = false;
    int depth = 0;
    bool done = false, eof = false;
    while (!done) {
        if (!eof) {
            const int n = gzread(gz, buf, sizeof buf);
            if (n <= 0) eof = true;
            else xml.addData(QByteArray(buf, n));
        }
        while (!xml.atEnd() && !done) {
            const auto token = xml.readNext();
            if (token == QXmlStreamReader::Invalid) {
                if (xml.error() == QXmlStreamReader::PrematureEndOfDocumentError && !eof) break;   // more data
                done = true;
                break;
            }
            if (token == QXmlStreamReader::StartElement) {
                const auto name = xml.name();
                if (name == QLatin1String("component")) {
                    const QString type = xml.attributes().value(QLatin1String("type")).toString();
                    inComponent = true;
                    wanted = type == QLatin1String("desktop-application") || type == QLatin1String("desktop");
                    depth = 0;
                    c = Component();
                    continue;
                }
                if (!inComponent) continue;
                ++depth;
                const bool translated = xml.attributes().hasAttribute(QLatin1String("xml:lang"));
                if (name == QLatin1String("developer")) { inDeveloper = true; continue; }
                if (!wanted) continue;
                if (name == QLatin1String("id") && depth == 1) c.id = xml.readElementText().trimmed(), --depth;
                else if (name == QLatin1String("name") && inDeveloper && !translated && c.developer.isEmpty()) c.developer = xml.readElementText().trimmed(), --depth;
                else if (name == QLatin1String("name") && depth == 1 && !translated) c.name = xml.readElementText().trimmed(), --depth;
                else if (name == QLatin1String("developer_name") && !translated && c.developer.isEmpty()) c.developer = xml.readElementText().trimmed(), --depth;
                else if (name == QLatin1String("summary") && depth == 1 && !translated) c.summary = xml.readElementText().trimmed(), --depth;
                else if (name == QLatin1String("url") && xml.attributes().value(QLatin1String("type")) == QLatin1String("homepage")) c.homepage = xml.readElementText().trimmed(), --depth;
                else if (name == QLatin1String("launchable")) c.launchables << xml.readElementText().trimmed(), --depth;
                else if (name == QLatin1String("icon") && xml.attributes().value(QLatin1String("type")) == QLatin1String("cached")) {
                    const QString height = xml.attributes().value(QLatin1String("height")).toString();
                    const QString file = xml.readElementText().trimmed();
                    --depth;
                    if (c.icon.isEmpty() || height == QLatin1String("128")) c.icon = QStringLiteral("%1x%1/%2").arg(height.isEmpty() ? QStringLiteral("64") : height, file);
                }
            } else if (token == QXmlStreamReader::EndElement) {
                const auto name = xml.name();
                if (name == QLatin1String("component")) {
                    if (inComponent && wanted && !c.id.isEmpty() && take(c)) done = true;
                    inComponent = false;
                    continue;
                }
                if (name == QLatin1String("developer")) inDeveloper = false;
                if (inComponent) --depth;
            }
        }
        if (eof && (xml.atEnd() || xml.hasError())) break;
    }
    gzclose(gz);
}
}   // namespace

QVariantMap find(const zirah::PackageInfo &info)
{
    QString path = qEnvironmentVariable("ZIRAH_STORE_APPSTREAM");
    // Flatpak 1.16 keeps it plain (appstream.xml), sometimes also gzip'd; gzread reads both
    if (path.isEmpty()) path = dataFolder() + QStringLiteral("/appstream.xml");
    if (!QFileInfo(path).isFile()) path = dataFolder() + QStringLiteral("/appstream.xml.gz");
    if (!QFileInfo(path).isFile()) return {};

    QSet<QString> ids;
    // A Windows program: its name without the installer's words, and its maker
    const bool windows = info.kind == QStringLiteral("windows");
    const QString winName = windows ? windowsName(info.name) : QString();
    const QSet<QString> maker = windows ? makerWords(info.publisher) : QSet<QString>();
    if (windows) {
        if (const QString known = knownWindowsApp(winName); !known.isEmpty()) ids << known.toLower();
    }
    for (QString id : info.metainfoIds + info.desktopIds) {
        if (id.endsWith(QStringLiteral(".desktop"))) id.chop(8);
        if (!id.isEmpty()) ids << id.toLower();
    }
    const QString name = plain(info.name);
    const QString home = site(info.homepage);
    Component byId, byName;
    int nameMatches = 0;
    readComponents(path, [&](const Component &c) {
        QString cid = c.id.toLower();
        if (cid.endsWith(QStringLiteral(".desktop"))) cid.chop(8);
        bool idMatch = ids.contains(cid);
        for (QString l : c.launchables) {
            if (l.endsWith(QStringLiteral(".desktop"))) l.chop(8);
            idMatch = idMatch || ids.contains(l.toLower());
        }
        if (idMatch) { byId = c; return true; }
        if (windows) {
            if (winName.size() >= 3 && plain(c.name) == winName && !maker.isEmpty() && makerWords(c.developer).intersects(maker)) {
                ++nameMatches;
                byName = c;
            }
            return false;
        }
        if (!name.isEmpty() && name.size() >= 3 && plain(c.name) == name && !home.isEmpty() && site(c.homepage) == home) {
            ++nameMatches;
            byName = c;
        }
        return false;
    });
    const Component &c = !byId.id.isEmpty() ? byId : (nameMatches == 1 ? byName : Component());
    if (c.id.isEmpty()) return {};
    QString icon;
    if (!c.icon.isEmpty()) {
        const QString file = QFileInfo(path).absolutePath() + QStringLiteral("/icons/") + c.icon;
        if (QFileInfo(file).isFile()) icon = QStringLiteral("file://") + file;
    }
    return {{QStringLiteral("id"), c.id}, {QStringLiteral("name"), c.name}, {QStringLiteral("developer"), c.developer},
            {QStringLiteral("summary"), c.summary}, {QStringLiteral("icon"), icon},
            {QStringLiteral("how"), !byId.id.isEmpty() ? QStringLiteral("id") : QStringLiteral("name")}};
}
}   // namespace storematch
