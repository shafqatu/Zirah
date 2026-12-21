#include "filechooser.h"
#include "appinfo.h"
#include "dbustypes.h"
#include "requests.h"
#include "../../common/diarytell.h"

#include <QDBusArgument>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QQuickWindow>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

namespace portal
{
namespace
{
// a{sv} values: plain ones come as themselves, structures as a QDBusArgument
template <typename T>
T fromArg(const QVariant &v)
{
    if (v.canConvert<QDBusArgument>()) return qdbus_cast<T>(v.value<QDBusArgument>());
    return v.value<T>();
}

// Paths come as nul-terminated bytes (ay)
QString pathFromBytes(QByteArray bytes)
{
    while (bytes.endsWith('\0')) bytes.chop(1);
    return bytes.isEmpty() ? QString() : QFile::decodeName(bytes);
}

bool sameFilter(const FileFilter &a, const FileFilter &b)
{
    if (a.name != b.name || a.rules.size() != b.rules.size()) return false;
    for (int i = 0; i < a.rules.size(); ++i)
        if (a.rules[i].kind != b.rules[i].kind || a.rules[i].pattern != b.rules[i].pattern) return false;
    return true;
}

QSettings &memory()
{
    static QSettings s(QStringLiteral("Zirah"), QStringLiteral("file-picker"));
    return s;
}

// The Store app behind a call, as its own walls say it ("" for any other program)
QString flatpakId(int pid)
{
    const QString info = QStringLiteral("/proc/%1/root/.flatpak-info").arg(pid);
    return pid > 0 && QFileInfo::exists(info) ? QSettings(info, QSettings::IniFormat).value(QStringLiteral("Application/name")).toString() : QString();
}

QString memoryKey(const QString &appId)
{
    QString key = appId.isEmpty() ? QStringLiteral("unknown") : appId;
    key.replace(QLatin1Char('/'), QLatin1Char('_'));
    return QStringLiteral("folders/") + key;
}

QString defaultFolder(FileChooserPortal::Mode mode)
{
    if (mode != FileChooserPortal::Open) {
        const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        if (!docs.isEmpty() && QFileInfo(docs).isDir()) return docs;
    }
    return QDir::homePath();
}
}

FileChooserPortal::FileChooserPortal(AppsContext *ctx, QObject *parent) : QObject(parent), m_ctx(ctx) {}

QQuickWindow *FileChooserPortal::show(const QVariantMap &properties)
{
    return makeWindow(m_ctx, QStringLiteral("Picker"), properties);
}

void FileChooserPortal::request(Mode mode, const QDBusMessage &call, const QString &handle, const QString &appId, const QString &title,
                                const QVariantMap &options)
{
    if (!acceptCall(m_ctx->portal, call)) return;
    auto *request = new Request(m_ctx->portal.bus, handle, call, this);
    if (!m_ctx->canShow) {
        request->reply(Failed);
        return;
    }

    // ---- what the app asks for ----
    const bool directory = mode == Open && options.value(QStringLiteral("directory")).toBool();
    const bool multiple = mode == Open && options.value(QStringLiteral("multiple")).toBool();
    FileFilters filters;
    if (options.contains(QStringLiteral("filters"))) filters = fromArg<FileFilters>(options.value(QStringLiteral("filters")));
    int filterIndex = filters.isEmpty() ? -1 : 0;
    if (options.contains(QStringLiteral("current_filter"))) {
        const FileFilter current = fromArg<FileFilter>(options.value(QStringLiteral("current_filter")));
        filterIndex = -1;
        for (int i = 0; i < filters.size(); ++i)
            if (sameFilter(filters[i], current)) filterIndex = i;
        // A filter of its own, not in the list: it is the list
        if (filterIndex < 0 && !current.rules.isEmpty()) {
            filters.prepend(current);
            filterIndex = 0;
        }
    }
    Choices choices;
    if (options.contains(QStringLiteral("choices"))) choices = fromArg<Choices>(options.value(QStringLiteral("choices")));

    QString folder = pathFromBytes(options.value(QStringLiteral("current_folder")).toByteArray());
    const QString currentFile = pathFromBytes(options.value(QStringLiteral("current_file")).toByteArray());
    QString name = options.value(QStringLiteral("current_name")).toString();
    if (!currentFile.isEmpty()) {
        if (folder.isEmpty()) folder = QFileInfo(currentFile).absolutePath();
        if (name.isEmpty()) name = QFileInfo(currentFile).fileName();
    }
    // Names the app suggests are names, not paths: "../.bashrc" or ".." would
    // point a save outside the folder the person chose ("Save Here" on ".."
    // hands the app the folder above), and control characters hide what's there
    const auto plainName = [](const QString &n) {
        QString out = n.section(u'/', -1);
        out.removeIf([](QChar c) { return c.category() == QChar::Other_Control; });
        return out == QLatin1String(".") || out == QLatin1String("..") ? QString() : out;
    };
    name = plainName(name);
    QStringList files;
    if (mode == SaveMany && options.contains(QStringLiteral("files")))
        for (const QByteArray &f : fromArg<QList<QByteArray>>(options.value(QStringLiteral("files"))))
            if (const QString n = plainName(QFileInfo(pathFromBytes(f)).fileName()); !n.isEmpty()) files << n;

    const AppInfo app = identifyApp(appId, handle, m_ctx->portal.bus);
    const QString key = memoryKey(app.id.isEmpty() ? appId : app.id);
    if (folder.isEmpty() || !QFileInfo(folder).isDir()) {
        const QString remembered = memory().value(key).toString();
        folder = !remembered.isEmpty() && QFileInfo(remembered).isDir() ? remembered : defaultFolder(mode);
    }

    QVariantList qmlFilters;
    for (const FileFilter &f : filters) qmlFilters << filterToQml(f);
    QVariantList qmlChoices;
    for (const Choice &c : choices) {
        QVariantList opts;
        for (const StringPair &o : c.options) opts << QVariantMap{{QStringLiteral("value"), o.first}, {QStringLiteral("label"), o.second}};
        qmlChoices << QVariantMap{{QStringLiteral("id"), c.id}, {QStringLiteral("label"), c.label},
                                  {QStringLiteral("options"), opts}, {QStringLiteral("initial"), c.initial}};
    }

    auto *answer = new WindowAnswer(request);
    const QVariantMap props{
        {QStringLiteral("mode"), mode == Open ? (directory ? QStringLiteral("folder") : QStringLiteral("open"))
                                              : (mode == Save ? QStringLiteral("save") : QStringLiteral("savefiles"))},
        {QStringLiteral("askTitle"), title},
        {QStringLiteral("acceptLabel"), options.value(QStringLiteral("accept_label")).toString()},
        {QStringLiteral("multiple"), multiple},
        {QStringLiteral("filters"), qmlFilters},
        {QStringLiteral("filterIndex"), filterIndex},
        {QStringLiteral("choices"), qmlChoices},
        {QStringLiteral("startFolder"), folder},
        {QStringLiteral("startName"), name},
        {QStringLiteral("files"), files},
        {QStringLiteral("appName"), app.name.isEmpty() ? appName(appId) : app.name},
        {QStringLiteral("appId"), app.id.isEmpty() ? appId : app.id},
        {QStringLiteral("appIcon"), app.icon},
        {QStringLiteral("answer"), QVariant::fromValue<QObject *>(answer)},
    };
    QPointer<QQuickWindow> window = show(props);
    if (!window) {
        request->reply(Failed);
        return;
    }

    QPointer<Request> req(request);
    const QString store = flatpakId(app.pid);
    connect(answer, &WindowAnswer::given, this, [req, window, filters, choices, mode, key, store](const QVariant &value) {
        if (window) {
            window->hide();
            window->deleteLater();
        }
        if (!req || req->answered()) return;
        const QVariantMap r = value.toMap();
        const QStringList paths = r.value(QStringLiteral("paths")).toStringList();
        if (!r.value(QStringLiteral("ok")).toBool() || paths.isEmpty()) {
            req->reply(Cancelled);
            return;
        }
        QStringList uris;
        for (const QString &p : paths) uris << QUrl::fromLocalFile(p).toString(QUrl::FullyEncoded);
        QVariantMap results{{QStringLiteral("uris"), uris}};
        // Every choice is answered, with what was picked or what it started as
        if (!choices.isEmpty()) {
            const QVariantMap picked = r.value(QStringLiteral("choices")).toMap();
            StringPairs out;
            for (const Choice &c : choices) out.append({c.id, picked.value(c.id, c.initial).toString()});
            results.insert(QStringLiteral("choices"), QVariant::fromValue(out));
        }
        const int f = r.value(QStringLiteral("filterIndex"), -1).toInt();
        if (f >= 0 && f < filters.size()) results.insert(QStringLiteral("current_filter"), QVariant::fromValue(filters.at(f)));
        if (mode == Open) results.insert(QStringLiteral("writable"), true);
        const QString folder = r.value(QStringLiteral("folder")).toString();
        if (!folder.isEmpty()) {
            memory().setValue(key, folder);
            memory().sync();
        }
        req->reply(Success, results);
        zirah::diaryTell(zirah::diaryWord(store, paths));   // (what a Store app was given is in its diary)
    });
    // The app gave up: the window goes
    connect(request, &Request::closed, this, [window] {
        if (window) {
            window->hide();
            window->deleteLater();
        }
    });
}
}
