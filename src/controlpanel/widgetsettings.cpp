#include "widgetsettings.h"

#include <algorithm>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDBusUnixFileDescriptor>
#include <QJsonArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QLocale>
#include <QPointer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QUrl>

#include <fcntl.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace
{
const QString kService = QStringLiteral("org.zirah.Widgets");
const QString kPath = QStringLiteral("/org/zirah/Widgets");
const QString kIface = QStringLiteral("org.zirah.Widgets");
constexpr qint64 kMaxZwidget = 4 * 1024 * 1024;   // a .zwidget file, at most
constexpr int kMaxFiles = 32;

QString home() { return QDir::homePath(); }
QString dataHome() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation); }
QString configFile() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/widgets.json"); }

// "~/…" for a path in the home folder
QString shown(const QString &path)
{
    const QString h = home();
    if (path == h) return QStringLiteral("~");
    if (path.startsWith(h + u'/')) return QStringLiteral("~") + path.mid(h.size());
    return path;
}

bool validName(const QString &name)
{
    static const QRegularExpression re(QStringLiteral("^[a-z0-9-]{1,40}$"));
    return re.match(name).hasMatch();
}
bool validFileName(const QString &name)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9._-]{1,64}$"));
    return re.match(name).hasMatch() && name != u"." && name != u"..";
}

// The root object's part of a widget.qml: from "Widget {" on (a person's
// comments above it don't count)
QString rootPart(const QString &code)
{
    static const QRegularExpression rootRe(QStringLiteral("\\bWidget\\s*\\{"));
    const auto m = rootRe.match(code);
    return m.hasMatch() ? code.mid(m.capturedStart()) : code;
}

// Zirah's own widgets, as the host names them, for when it isn't running
// (the host's List() says it itself: readsWords, in the person's language)
struct Own { const char *id; const char *title; const char *reads; const char *readsWords; const char *symbol; };
const Own kZirah[] = {
    { "zirah/clock", QT_TRANSLATE_NOOP("WidgetSettings", "Clock"), "", "", "clock" },
    { "zirah/weather", QT_TRANSLATE_NOOP("WidgetSettings", "Weather"), "weather", QT_TRANSLATE_NOOP("WidgetSettings", "Zirah’s weather"), "sun" },
    { "zirah/events", QT_TRANSLATE_NOOP("WidgetSettings", "Next events"), "calendar", QT_TRANSLATE_NOOP("WidgetSettings", "Reads your calendar"), "events" },
    { "zirah/computer", QT_TRANSLATE_NOOP("WidgetSettings", "This computer"), "computer", QT_TRANSLATE_NOOP("WidgetSettings", "Reads processor and memory use"), "chart" },
    { "zirah/battery", QT_TRANSLATE_NOOP("WidgetSettings", "Battery"), "battery", QT_TRANSLATE_NOOP("WidgetSettings", "Reads the battery"), "bolt" },
    { "zirah/notes", QT_TRANSLATE_NOOP("WidgetSettings", "Notes"), "", "", "book" },
    { "zirah/worldclocks", QT_TRANSLATE_NOOP("WidgetSettings", "World clocks"), "", "", "globe" },
    { "zirah/photo", QT_TRANSLATE_NOOP("WidgetSettings", "Photo frame"), "", "", "photo" },
};

// A new widget: a Pomodoro clock that counts down 25 minutes, on the desktop
// and on the bar (the board's example, every part of it working)
QString widgetTemplate(const QString &title)
{
    QString quoted = title;
    quoted.replace(u'\\', QStringLiteral("\\\\")).replace(u'"', QStringLiteral("\\\""));
    QString code = QStringLiteral(
        "import Zirah.Widgets\n"
        "\n"
        "Widget {\n"
        "    title: qsTr(\"%1\")\n"
        "    size: Widget.Small\n"
        "    reads: []        // nothing on this computer\n"
        "    online: []       // never goes online\n"
        "\n"
        "    Ring {\n"
        "        anchors.horizontalCenter: parent.horizontalCenter\n"
        "        value: timer.left / timer.length\n"
        "        Label { text: timer.text; big: true }\n"
        "    }\n"
        "    Countdown { id: timer; length: 25 * 60 }\n"
        "    onClicked: timer.toggle()\n"
        "\n"
        "    // On the top bar too: the time left, and a menu\n"
        "    BarItem {\n"
        "        symbol: \"tomato\"\n"
        "        text: timer.text\n"
        "        head: qsTr(\"%1\")\n"
        "        sub: timer.running ? qsTr(\"Focus\") : qsTr(\"Paused\")\n"
        "        rows: [\n"
        "            MenuRow { name: \"toggle\"; label: timer.running ? qsTr(\"Pause\") : qsTr(\"Start\"); symbol: timer.running ? \"pause\" : \"play\" },\n"
        "            MenuRow { line: true },\n"
        "            MenuRow { name: \"again\"; label: qsTr(\"Start again\"); symbol: \"skip\" }\n"
        "        ]\n"
        "        onPicked: (name) => name === \"toggle\" ? timer.toggle() : timer.reset()\n"
        "    }\n"
        "}\n");
    return code.arg(quoted);
}

QString slugOf(const QString &title)
{
    QString out;
    bool dash = false;
    for (const QChar ch : title.normalized(QString::NormalizationForm_KD)) {
        if (ch.isMark()) continue;   // é → e
        const QChar l = ch.toLower();
        if ((l >= u'a' && l <= u'z') || (l >= u'0' && l <= u'9')) {
            if (dash && !out.isEmpty()) out += u'-';
            out += l;
            dash = false;
        } else {
            dash = true;
        }
        if (out.size() >= 34) break;
    }
    return out.isEmpty() ? QStringLiteral("widget") : out;
}
}

// ---- What a widget.qml says ---------------------------------------------------

QStringList WidgetSettings::scanList(const QString &code, const QString &key)
{
    // `reads:` / `online:` followed by [ "…", … ]; anything else counts as nothing
    const QRegularExpression re(QStringLiteral("\\b%1\\s*:\\s*\\[([^\\]]*)\\]").arg(QRegularExpression::escape(key)));
    const auto m = re.match(rootPart(code));
    QStringList out;
    if (!m.hasMatch()) return out;
    static const QRegularExpression item(QStringLiteral("\"([^\"\\\\\\n]{1,253})\"|'([^'\\\\\\n]{1,253})'"));
    auto it = item.globalMatch(m.captured(1));
    while (it.hasNext()) {
        const auto one = it.next();
        const QString s = one.captured(1).isEmpty() ? one.captured(2) : one.captured(1);
        if (!out.contains(s)) out << s;
    }
    return out;
}

QString WidgetSettings::scanTitle(const QString &code)
{
    static const QRegularExpression re(QStringLiteral("\\btitle\\s*:\\s*(?:qsTr\\s*\\(\\s*)?\"((?:[^\"\\\\\\n]|\\\\.){1,80})\""));
    const auto m = re.match(rootPart(code));
    if (!m.hasMatch()) return {};
    QString t = m.captured(1);
    t.replace(QStringLiteral("\\\""), QStringLiteral("\"")).replace(QStringLiteral("\\\\"), QStringLiteral("\\"));
    return t;
}

QString WidgetSettings::scanSymbol(const QString &code)
{
    static const QRegularExpression re(QStringLiteral("\\bsymbol\\s*:\\s*\"([a-z-]{1,20})\""));
    const auto m = re.match(code);
    return m.hasMatch() ? m.captured(1) : QString();
}

QString WidgetSettings::ownRoot() { return dataHome() + QStringLiteral("/zirah/widgets/own"); }
QString WidgetSettings::sharedRoot() { return dataHome() + QStringLiteral("/zirah/widgets/shared"); }

// ---- The list -------------------------------------------------------------------

WidgetSettings::WidgetSettings(QObject *parent) : QObject(parent)
{
    // Pictures of the page (ZIRAH_WIDGETS_SAMPLE: { "list": […], "scripts": false }), as the host would answer
    const QString sample = qEnvironmentVariable("ZIRAH_WIDGETS_SAMPLE");
    if (!sample.isEmpty()) {
        m_sample = true;
        QFile f(sample);
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
            m_hostRunning = true;
            setList(o.value(QLatin1String("list")).toArray(), o.value(QLatin1String("scripts")).toBool());
        }
        return;
    }
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(kService, kPath, kIface, QStringLiteral("Changed"), this, SLOT(hostChanged()));
    auto *watcher = new QDBusServiceWatcher(kService, bus, QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration, this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, &WidgetSettings::refresh);
    connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, &WidgetSettings::refresh);
    // Own widgets made or removed meanwhile, and widgets.json while the host is away
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &WidgetSettings::refresh);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &WidgetSettings::refresh);
    m_soon.setSingleShot(true);
    m_soon.setInterval(150);
    connect(&m_soon, &QTimer::timeout, this, [this] {
        QDBusMessage call = QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("List"));
        auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 3000), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
            w->deleteLater();
            const QDBusPendingReply<QString> reply = *w;
            if (reply.isError()) {
                // Not running (or not answering): what the files say, and nothing can change
                m_hostRunning = false;
                readFiles();
                return;
            }
            m_hostRunning = true;
            // The scripts switch isn't in List(): widgets.json has it (the host writes it before Changed)
            QFile f(configFile());
            bool scriptsOn = false;
            if (f.open(QIODevice::ReadOnly)) scriptsOn = QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("scripts")).toBool();
            setList(QJsonDocument::fromJson(reply.value().toUtf8()).array(), scriptsOn);
        });
    });
    refresh();
}

void WidgetSettings::refresh()
{
    if (m_sample) return;
    // Watch what exists now (folders made later are picked up at the next refresh)
    const QStringList paths = { ownRoot(), QFileInfo(configFile()).absolutePath(), configFile() };
    for (const QString &p : paths)
        if (QFileInfo::exists(p) && !m_watcher.files().contains(p) && !m_watcher.directories().contains(p)) m_watcher.addPath(p);
    if (!m_soon.isActive()) m_soon.start();
}

void WidgetSettings::fillFromFolder(QVariantMap &row) const
{
    const QString widget = row.value(QStringLiteral("widget")).toString();
    const QString kind = widget.section(u'/', 0, 0), name = widget.section(u'/', 1);
    if ((kind != u"own" && kind != u"shared") || !validName(name)) return;
    row[QStringLiteral("name")] = name;
    QFile f((kind == u"own" ? ownRoot() : sharedRoot()) + u'/' + name + QStringLiteral("/widget.qml"));
    if (f.size() > kMaxZwidget || !f.open(QIODevice::ReadOnly)) return;
    const QString code = QString::fromUtf8(f.readAll());
    if (row.value(QStringLiteral("title")).toString().isEmpty()) row[QStringLiteral("title")] = scanTitle(code).isEmpty() ? name : scanTitle(code);
    if (!row.contains(QStringLiteral("symbol"))) row[QStringLiteral("symbol")] = scanSymbol(code);
    if (!row.contains(QStringLiteral("bar"))) row[QStringLiteral("bar")] = code.contains(QRegularExpression(QStringLiteral("\\bBarItem\\s*\\{")));
    if (kind == u"own") {
        // An own widget's lists are what its file says each time it starts
        if (!row.contains(QStringLiteral("reads"))) row[QStringLiteral("reads")] = scanList(code, QStringLiteral("reads"));
        if (!row.contains(QStringLiteral("online"))) row[QStringLiteral("online")] = scanList(code, QStringLiteral("online"));
    }
}

void WidgetSettings::setList(const QJsonArray &list, bool scriptsOn)
{
    QVariantList rows;
    QStringList seen;
    for (const QJsonValue &v : list) {
        QVariantMap row = v.toObject().toVariantMap();
        const QString widget = row.value(QStringLiteral("widget")).toString();
        if (widget.isEmpty() || seen.contains(widget)) continue;
        seen << widget;
        if (row.value(QStringLiteral("kind")).toString().isEmpty()) row[QStringLiteral("kind")] = widget.section(u'/', 0, 0);
        fillFromFolder(row);
        for (const Own &z : kZirah)
            if (widget == QLatin1String(z.id) && !row.contains(QStringLiteral("symbol"))) row[QStringLiteral("symbol")] = QString::fromLatin1(z.symbol);
        rows << row;
    }
    // Own widgets the host didn't list (made a moment ago, never placed)
    if (!m_sample) {
        const QStringList names = QDir(ownRoot()).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QString &name : names) {
            const QString widget = QStringLiteral("own/") + name;
            if (!validName(name) || seen.contains(widget) || !QFileInfo::exists(ownRoot() + u'/' + name + QStringLiteral("/widget.qml"))) continue;
            QVariantMap row{ { QStringLiteral("widget"), widget }, { QStringLiteral("kind"), QStringLiteral("own") }, { QStringLiteral("placed"), 0 } };
            fillFromFolder(row);
            rows << row;
        }
    }
    // Yours first, then shared ones, then Zirah's, each in the order given
    const auto rank = [](const QVariant &r) { const QString k = r.toMap().value(QStringLiteral("kind")).toString(); return k == u"own" ? 0 : k == u"shared" ? 1 : 2; };
    std::stable_sort(rows.begin(), rows.end(), [&](const QVariant &a, const QVariant &b) { return rank(a) < rank(b); });
    m_added = rows;
    m_scripts = scriptsOn;
    m_loaded = true;
    emit changed();
}

void WidgetSettings::readFiles()
{
    QFile f(configFile());
    QJsonObject o;
    if (f.open(QIODevice::ReadOnly)) o = QJsonDocument::fromJson(f.readAll()).object();
    QHash<QString, int> placed;
    const QJsonArray placements = o.value(QLatin1String("placed")).toArray();
    for (const QJsonValue &p : placements) ++placed[p.toObject().value(QLatin1String("widget")).toString()];

    QJsonArray list;
    // Zirah's, where they're placed
    for (const Own &z : kZirah) {
        const QString id = QString::fromLatin1(z.id);
        if (!placed.value(id)) continue;
        const QString reads = QString::fromLatin1(z.reads);
        list.append(QJsonObject{ { QStringLiteral("widget"), id }, { QStringLiteral("title"), tr(z.title) }, { QStringLiteral("kind"), QStringLiteral("zirah") },
                                 { QStringLiteral("reads"), reads.isEmpty() ? QJsonArray() : QJsonArray{ reads } }, { QStringLiteral("online"), QJsonArray() },
                                 { QStringLiteral("readsWords"), *z.readsWords ? tr(z.readsWords) : QString() },
                                 { QStringLiteral("bar"), false }, { QStringLiteral("placed"), placed.value(id) } });
    }
    // Shared ones, with what was agreed when they were added
    const QJsonObject addedObj = o.value(QLatin1String("added")).toObject();
    for (auto it = addedObj.begin(); it != addedObj.end(); ++it) {
        const QJsonObject a = it.value().toObject();
        list.append(QJsonObject{ { QStringLiteral("widget"), it.key() }, { QStringLiteral("title"), a.value(QLatin1String("title")).toString() },
                                 { QStringLiteral("kind"), it.key().section(u'/', 0, 0) }, { QStringLiteral("reads"), a.value(QLatin1String("reads")).toArray() },
                                 { QStringLiteral("online"), a.value(QLatin1String("online")).toArray() }, { QStringLiteral("placed"), placed.value(it.key()) } });
    }
    // Own ones: setList adds every folder
    for (auto it = placed.begin(); it != placed.end(); ++it)
        if (it.key().startsWith(QLatin1String("own/")))
            list.append(QJsonObject{ { QStringLiteral("widget"), it.key() }, { QStringLiteral("kind"), QStringLiteral("own") }, { QStringLiteral("placed"), it.value() } });
    setList(list, o.value(QLatin1String("scripts")).toBool());
}

// ---- Asking the host ----------------------------------------------------------------

// ---- Keys (0.9.7) ---------------------------------------------------------------------------

void WidgetSettings::loadKeys(const QString &widget)
{
    static const QRegularExpression id(QStringLiteral("^(own|shared)/[a-z0-9][a-z0-9-]{0,39}$"));
    if (!id.match(widget).hasMatch()) return;
    QDBusMessage call = QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("Keys"));
    call.setArguments({ widget });
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, widget](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QString> reply = *w;
        const QVariantList list = reply.isError() ? QVariantList()
                                                  : QJsonDocument::fromJson(reply.value().left(65536).toUtf8()).array().toVariantList();
        if (m_keys.value(widget).toList() == list && m_keys.contains(widget)) return;
        m_keys.insert(widget, list);
        emit keysChanged();
    });
}

QString WidgetSettings::askKey(const QString &widget, const QString &host)
{
    if (!m_hostRunning) return tr("The widget host isn’t running. It starts with the desktop.");
    callHost(QStringLiteral("AskKey"), { widget, host }, false);
    return {};
}

QString WidgetSettings::removeKey(const QString &widget, const QString &host)
{
    if (!m_hostRunning) return tr("The widget host isn’t running. It starts with the desktop.");
    callHost(QStringLiteral("RemoveKey"), { widget, host }, false);
    return {};
}

void WidgetSettings::callHost(const QString &method, const QVariantList &args, bool refreshAfter)
{
    QDBusMessage call = QDBusMessage::createMethodCall(kService, kPath, kIface, method);
    call.setArguments(args);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, refreshAfter](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<> reply = *w;
        if (reply.isError()) {
            const QString name = reply.error().name();
            if (name == u"org.freedesktop.DBus.Error.ServiceUnknown" || name == u"org.freedesktop.DBus.Error.NoReply")
                emit failed(tr("The widget host isn’t answering. It starts with the desktop."));
            else
                emit failed(reply.error().message().isEmpty() ? tr("That didn’t work.") : reply.error().message());
        }
        if (refreshAfter) refresh();
    });
}

QString WidgetSettings::setScripts(bool on)
{
    if (m_sample) { m_scripts = on; emit changed(); return {}; }
    if (!m_hostRunning) return tr("The widget host isn’t running, so this can’t change now. It starts with the desktop.");
    callHost(QStringLiteral("SetScripts"), { on }, true);
    return {};
}

QString WidgetSettings::remove(const QString &widget)
{
    if (m_sample) return {};
    if (!m_hostRunning) return tr("The widget host isn’t running, so this can’t change now. It starts with the desktop.");
    callHost(QStringLiteral("Remove"), { widget }, true);
    return {};
}

QString WidgetSettings::addFile(const QString &pathOrUrl)
{
    const QUrl url(pathOrUrl);
    const QString path = url.isLocalFile() ? url.toLocalFile() : pathOrUrl;
    const QFileInfo fi(path);
    if (!fi.isFile() || fi.suffix().compare(QLatin1String("zwidget"), Qt::CaseInsensitive) != 0) return tr("That isn’t a .zwidget file.");
    if (fi.size() > kMaxZwidget) return tr("That file is too big for a widget (more than 4 MB).");
    if (m_sample) return {};
    if (!m_hostRunning) return tr("The widget host isn’t running, so nothing can be added now. It starts with the desktop.");
    // The host shows the card first: what it reads, where it goes online
    callHost(QStringLiteral("AddFile"), { fi.absoluteFilePath() }, false);
    return {};
}

QVariantList WidgetSettings::widgetFiles() const
{
    struct Found { QFileInfo fi; QString where; };
    QList<Found> found;
    const QList<QStandardPaths::StandardLocation> places = { QStandardPaths::DownloadLocation, QStandardPaths::DocumentsLocation, QStandardPaths::DesktopLocation };
    QStringList done;
    for (const auto place : places) {
        const QString dir = QStandardPaths::writableLocation(place);
        if (dir.isEmpty() || dir == home() || done.contains(dir)) continue;
        done << dir;
        const QFileInfoList files = QDir(dir).entryInfoList({ QStringLiteral("*.zwidget") }, QDir::Files | QDir::Readable);   // (any case)
        for (const QFileInfo &fi : files) found.append({ fi, QDir(dir).dirName() });
    }
    std::sort(found.begin(), found.end(), [](const Found &a, const Found &b) { return a.fi.lastModified() > b.fi.lastModified(); });
    QVariantList out;
    const QLocale locale;
    for (const Found &f : found) {
        out << QVariantMap{ { QStringLiteral("value"), f.fi.absoluteFilePath() }, { QStringLiteral("label"), f.fi.fileName() },
                            { QStringLiteral("sub"), f.where + QStringLiteral(" · ") + locale.toString(f.fi.lastModified().date(), QLocale::ShortFormat) } };
    }
    return out;
}

// ---- Own widgets ------------------------------------------------------------------------

QString WidgetSettings::folderPath(const QString &name) const { return validName(name) ? ownRoot() + u'/' + name : QString(); }
QString WidgetSettings::folderText(const QString &name) const { return shown(folderPath(name)); }

QVariantMap WidgetSettings::make(const QString &titleIn)
{
    const QString title = titleIn.simplified();
    if (title.isEmpty()) return { { QStringLiteral("why"), tr("Give it a name first.") } };
    if (title.size() > 40) return { { QStringLiteral("why"), tr("That name is too long (40 letters at most).") } };
    const QString base = slugOf(title);
    QString name = base;
    for (int n = 2; QFileInfo::exists(ownRoot() + u'/' + name); ++n) name = base + u'-' + QString::number(n);
    const QString dir = ownRoot() + u'/' + name;
    if (!QDir().mkpath(dir)) return { { QStringLiteral("why"), tr("Couldn’t make the folder %1.").arg(shown(dir)) } };
    const QString why = save(name, widgetTemplate(title));
    if (!why.isEmpty()) return { { QStringLiteral("why"), why } };
    refresh();
    return { { QStringLiteral("name"), name }, { QStringLiteral("widget"), QStringLiteral("own/") + name } };
}

QString WidgetSettings::read(const QString &name) const
{
    if (!validName(name)) return {};
    QFile f(folderPath(name) + QStringLiteral("/widget.qml"));
    if (f.size() > kMaxZwidget || !f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.readAll());
}

QString WidgetSettings::save(const QString &name, const QString &code)
{
    if (!validName(name)) return tr("That isn’t one of your widgets.");
    const QByteArray bytes = code.toUtf8();
    if (bytes.size() > kMaxZwidget) return tr("That is too long for a widget (more than 4 MB).");
    // Never makes the folder again (it was removed meanwhile): make() makes it
    if (!QFileInfo(folderPath(name)).isDir()) return tr("That widget isn’t there anymore.");
    QSaveFile f(folderPath(name) + QStringLiteral("/widget.qml"));
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) return tr("Couldn’t save %1.").arg(shown(f.fileName()));
    return {};
}

QVariantMap WidgetSettings::share(const QString &name)
{
    const auto why = [](const QString &w) { return QVariantMap{ { QStringLiteral("why"), w } }; };
    if (!validName(name)) return why(tr("That isn’t one of your widgets."));
    const QDir dir(folderPath(name));
    const QFileInfoList files = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden, QDir::Name);
    const QString code = read(name);
    if (code.isEmpty()) return why(tr("It has no widget.qml to share."));

    QJsonObject out;
    qint64 total = 0;
    int count = 0;
    QStringList left;
    for (const QFileInfo &fi : files) {
        if (!validFileName(fi.fileName()) || fi.isSymLink()) { left << fi.fileName(); continue; }
        if (++count > kMaxFiles) return why(tr("It has more than %1 files; a .zwidget holds %1 at most.").arg(kMaxFiles));
        QFile f(fi.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly)) return why(tr("Couldn’t read %1.").arg(fi.fileName()));
        const QByteArray bytes = f.read(kMaxZwidget + 1);
        total += bytes.size();
        if (total > kMaxZwidget * 3 / 4) return why(tr("It is too big to share: a .zwidget is 4 MB at most."));
        // Text as it is, anything else (and text that itself starts "base64:") as base64
        QStringDecoder utf8(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
        const QString text = utf8(bytes);
        const bool isText = !utf8.hasError() && !bytes.contains('\0') && !text.startsWith(QLatin1String("base64:"));
        out.insert(fi.fileName(), isText ? text : QStringLiteral("base64:") + QString::fromLatin1(bytes.toBase64()));
    }
    const QString title = scanTitle(code).isEmpty() ? name : scanTitle(code);
    const QJsonObject doc{ { QStringLiteral("zwidget"), 1 }, { QStringLiteral("title"), title },
                           { QStringLiteral("reads"), QJsonArray::fromStringList(scanList(code, QStringLiteral("reads"))) },
                           { QStringLiteral("online"), QJsonArray::fromStringList(scanList(code, QStringLiteral("online"))) },
                           { QStringLiteral("files"), out } };
    const QByteArray bytes = QJsonDocument(doc).toJson(QJsonDocument::Indented);
    if (bytes.size() > kMaxZwidget) return why(tr("It is too big to share: a .zwidget is 4 MB at most."));

    QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (docs.isEmpty() || docs == home()) docs = home() + QStringLiteral("/Documents");
    QDir().mkpath(docs);
    QSaveFile f(docs + u'/' + name + QStringLiteral(".zwidget"));
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) return why(tr("Couldn’t save %1.").arg(shown(f.fileName())));
    return { { QStringLiteral("path"), f.fileName() }, { QStringLiteral("shown"), QDir(docs).dirName() + QStringLiteral(" › ") + name + QStringLiteral(".zwidget") },
             { QStringLiteral("left"), left } };
}

// ---- Live pictures ---------------------------------------------------------------------

namespace
{
int s_serial = 0;   // every picture's number, never reused (QML keeps pictures by address)
}

WidgetPreview::WidgetPreview(QObject *parent) : QObject(parent)
{
    m_again.setSingleShot(true);
    connect(&m_again, &QTimer::timeout, this, &WidgetPreview::restart);
}

WidgetPreview::~WidgetPreview()
{
    if (m_process) {
        m_process->disconnect(this);
        m_process->closeWriteChannel();   // it ends when its input does
        if (!m_process->waitForFinished(300)) { m_process->kill(); m_process->waitForFinished(300); }
    }
}

QString WidgetPreview::program()
{
#ifdef ZIRAH_WIDGETS_DEV_PROGRAMS
    const QString env = qEnvironmentVariable("ZIRAH_WIDGET_WALLED");   // a build that isn't installed yet
    if (!env.isEmpty() && QFileInfo(env).isExecutable()) return env;
#endif
    const QString installed = QStringLiteral("/usr/libexec/zirah/zirah-widget-walled");
#ifdef ZIRAH_WIDGETS_DEV_PROGRAMS
    if (!QFileInfo(installed).isExecutable()) return QStandardPaths::findExecutable(QStringLiteral("zirah-widget-walled"));
#endif
    return installed;
}

QString WidgetPreview::outDir() const
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/zirah/widget-previews/") + m_name;
}

QString WidgetPreview::folder() const
{
    return m_name.isEmpty() ? QString() : QUrl::fromLocalFile(outDir() + u'/').toString();
}

void WidgetPreview::setName(const QString &name)
{
    const QString n = validName(name) ? name : QString();
    if (n == m_name) return;
    m_name = n;
    m_ends = 0;
    emit nameChanged();
    restart();
}

void WidgetPreview::setActive(bool on)
{
    if (on == m_active) return;
    m_active = on;
    m_ends = 0;
    emit activeChanged();
    restart();
}

void WidgetPreview::setProblem(const QString &why)
{
    if (why == m_problem) return;
    m_problem = why;
    emit problemChanged();
}

void WidgetPreview::stop()
{
    m_again.stop();
    if (!m_process) return;
    QPointer<QProcess> p = m_process;
    m_process = nullptr;
    p->disconnect(this);
    p->closeWriteChannel();
    connect(p, &QProcess::finished, p, &QObject::deleteLater);
    QTimer::singleShot(2000, p, [p] { if (p && p->state() != QProcess::NotRunning) p->kill(); });
}

void WidgetPreview::restart()
{
    stop();
    if (m_drawn) { m_drawn = 0; emit drawnChanged(); }
    if (!m_error.isEmpty()) { m_error.clear(); emit errorChanged(); }
    if (!m_active || m_name.isEmpty()) { setProblem({}); return; }
    const QString exe = program();
    if (exe.isEmpty()) {
        setProblem(tr("The live pictures need zirah-widget-walled, which isn’t on this computer."));
        return;
    }
    QDir().mkpath(outDir());
    auto *p = new QProcess(this);
    m_process = p;
    p->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    connect(p, &QProcess::readyReadStandardOutput, this, &WidgetPreview::readLines);
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (p != m_process || e != QProcess::FailedToStart) return;
        setProblem(tr("The live pictures couldn’t start."));
    });
    connect(p, &QProcess::finished, this, [this, p] {
        if (p != m_process) return;
        m_process = nullptr;
        p->deleteLater();
        // It ends only when told to: start it again a few times, then say so
        if (++m_ends < 4) m_again.start(2000);
        else setProblem(tr("The live pictures stopped."));
    });
    setProblem({});
    QStringList args{ QStringLiteral("--preview"), WidgetSettings::ownRoot() + u'/' + m_name, QStringLiteral("--out"), outDir() };
    // Keys: a courier from the host, its socket as the preview's descriptor 3
    int courier = -1;
    QFile f(WidgetSettings::ownRoot() + u'/' + m_name + QStringLiteral("/widget.qml"));
    const QString code = f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.read(256 * 1024)) : QString();
    const QStringList keys = WidgetSettings::scanList(code, QStringLiteral("keys"));
    const QStringList online = WidgetSettings::scanList(code, QStringLiteral("online"));
    if (!keys.isEmpty() && !online.isEmpty()) {
        QDBusMessage call = QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("PreviewCourier"));
        call.setArguments({ QStringLiteral("own/") + m_name });
        const QDBusReply<QDBusUnixFileDescriptor> reply = QDBusConnection::sessionBus().call(call, QDBus::Block, 5000);
        if (reply.isValid() && reply.value().isValid()) courier = ::fcntl(reply.value().fileDescriptor(), F_DUPFD_CLOEXEC, 10);
    }
    if (courier >= 0) {
        args << QStringLiteral("--online") << online.mid(0, 16).join(u',') << QStringLiteral("--courier");
        QProcess::UnixProcessParameters params;
        params.flags = QProcess::UnixProcessFlag::ResetSignalHandlers | QProcess::UnixProcessFlag::IgnoreSigPipe;
        p->setUnixProcessParameters(params);
        p->setChildProcessModifier([courier] {
            if (::dup2(courier, 3) != 3) ::_exit(127);
            // Nothing else of Control Panel's goes along
            if (::syscall(SYS_close_range, 4U, ~0U, 1U << 2) != 0) ::_exit(127);   // CLOSE_RANGE_CLOEXEC
        });
    }
    p->start(exe, args);
    if (courier >= 0) ::close(courier);
}

void WidgetPreview::readLines()
{
    if (!m_process) return;
    while (m_process->canReadLine()) {
        const QByteArray line = m_process->readLine(8192).trimmed();
        const QJsonObject o = QJsonDocument::fromJson(line).object();
        const QString t = o.value(QLatin1String("t")).toString();
        if (t == u"drawn") {
            m_ends = 0;
            m_drawn = ++s_serial;
            emit drawnChanged();
            if (!m_error.isEmpty()) { m_error.clear(); emit errorChanged(); }
        } else if (t == u"error") {
            m_error = QVariantMap{ { QStringLiteral("line"), o.value(QLatin1String("line")).toInt() },
                                   { QStringLiteral("message"), o.value(QLatin1String("message")).toString().left(400) } };
            emit errorChanged();
        }
    }
}
