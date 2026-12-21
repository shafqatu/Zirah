#include "appsportal.h"
#include "appchooser.h"
#include "background.h"
#include "email.h"
#include "print.h"
#include "dbustypes.h"
#include "filechooser.h"
#include "fullframes.h"
#include "inhibit.h"
#include "notification.h"
#include "opener.h"
#include "settingsportal.h"

#include <QCoreApplication>
#include <QDBusError>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QStandardPaths>
#include <cstdio>

namespace portal
{
QQuickWindow *makeWindow(AppsContext *ctx, const QString &type, const QVariantMap &properties)
{
    if (!ctx->engine) return nullptr;
    QQmlComponent component(ctx->engine, QStringLiteral("Zirah.PortalApps"), type);
    QObject *object = component.createWithInitialProperties(properties);
    if (!object) {
        qWarning("xdg-desktop-portal-zirah-apps: %s", qPrintable(component.errorString()));
        return nullptr;
    }
    auto *window = qobject_cast<QQuickWindow *>(object);
    if (!window) {
        delete object;
        return nullptr;
    }
    QQmlEngine::setObjectOwnership(window, QQmlEngine::CppOwnership);
    zirah::paintWholeFrames(window);
    window->show();
    window->raise();
    window->requestActivate();
    return window;
}

QString appName(const QString &appId)
{
    if (appId.isEmpty()) return QCoreApplication::translate("portal", "An app");
    const QString name = zirah::appName(appId);
    if (!name.isEmpty() && name != appId) return name;
    // A Flatpak app the session's data folders don't list (yet)
    for (const QString &base : {QStringLiteral("/var/lib/flatpak/exports/share/applications/"),
                                QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/applications/")}) {
        QFile f(base + appId + QStringLiteral(".desktop"));
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
        bool entry = false;
        while (!f.atEnd()) {
            const QString line = QString::fromUtf8(f.readLine()).trimmed();
            if (line.startsWith(QLatin1Char('['))) entry = line == QLatin1String("[Desktop Entry]");
            else if (entry && line.startsWith(QLatin1String("Name="))) return line.mid(5);
        }
    }
    // org.example.TallyNotes → "TallyNotes"
    return appId.section(QLatin1Char('.'), -1);
}

AppsService::AppsService(const AppsContext &context, QObject *parent) : QObject(parent), m_ctx(context)
{
    registerPortalTypes();
    registerAppsTypes();
    m_files = new FileChooserPortal(&m_ctx, this);
    m_settings = new SettingsPortal(&m_ctx, this);
    m_apps = new AppChooserPortal(&m_ctx, this);
    m_notes = new NotificationPortal(&m_ctx, this);
    m_inhibit = new InhibitPortal(&m_ctx, this);
    m_background = new BackgroundPortal(&m_ctx, this);
    m_print = new PrintPortal(&m_ctx, this);
    m_email = new EmailPortal(&m_ctx, this);
    m_root = new QObject(this);
    new FileChooserAdaptor(m_root, m_files);
    new SettingsAdaptor(m_root, m_settings);
    new AppChooserAdaptor(m_root, m_apps);
    new NotificationAdaptor(m_root, m_notes);
    new InhibitAdaptor(m_root, m_inhibit);
    new BackgroundAdaptor(m_root, m_background);
    new PrintAdaptor(m_root, m_print);
    new EmailAdaptor(m_root, m_email);
}

bool AppsService::registerOnBus(QString *error)
{
    QDBusConnection bus = m_ctx.portal.bus;
    if (!bus.isConnected()) {
        if (error) *error = QStringLiteral("no session bus");
        return false;
    }
    if (!bus.registerObject(QStringLiteral("/org/freedesktop/portal/desktop"), m_root, QDBusConnection::ExportAdaptors)) {
        if (error) *error = QStringLiteral("can't export the portal objects");
        return false;
    }
    if (!bus.registerService(QStringLiteral("org.freedesktop.impl.portal.desktop.zirahapps"))) {
        if (error) *error = QStringLiteral("another program has org.freedesktop.impl.portal.desktop.zirahapps");
        return false;
    }
    return true;
}

bool AppsService::demo(const QString &what)
{
    // Made-up apps and files, for pictures of the windows in every theme
    auto *answer = new WindowAnswer(this);
    connect(answer, &WindowAnswer::given, this, [](const QVariant &v) {
        const QVariantMap r = v.toMap();
        std::printf("answer:");
        for (auto it = r.begin(); it != r.end(); ++it)
            std::printf(" %s=%s", qPrintable(it.key()),
                        qPrintable(it.value().canConvert<QStringList>() && it.value().typeId() != QMetaType::QString ? it.value().toStringList().join(QLatin1Char(','))
                                                                                                                      : it.value().toString()));
        std::printf("\n");
        std::fflush(stdout);
        QCoreApplication::exit(0);
    });
    const QString home = QDir::homePath();
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString pics = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QVariantMap images{{QStringLiteral("name"), QStringLiteral("Pictures")},
                             {QStringLiteral("rules"), QVariantList{QVariantMap{{QStringLiteral("mime"), true}, {QStringLiteral("pattern"), QStringLiteral("image/*")}}}}};
    const QVariantMap all{{QStringLiteral("name"), QStringLiteral("All files")},
                          {QStringLiteral("rules"), QVariantList{QVariantMap{{QStringLiteral("mime"), false}, {QStringLiteral("pattern"), QStringLiteral("*")}}}}};
    QVariantMap props{{QStringLiteral("answer"), QVariant::fromValue<QObject *>(answer)},
                      {QStringLiteral("appName"), QStringLiteral("Lumen Photo")},
                      {QStringLiteral("appId"), QStringLiteral("org.example.LumenPhoto")}};
    if (what == QLatin1String("open") || what == QLatin1String("folder")) {
        props.insert(QStringLiteral("mode"), what);
        props.insert(QStringLiteral("askTitle"), what == QLatin1String("open") ? QStringLiteral("Open Picture") : QString());
        props.insert(QStringLiteral("multiple"), what == QLatin1String("open"));
        props.insert(QStringLiteral("filters"), what == QLatin1String("open") ? QVariantList{images, all} : QVariantList{});
        props.insert(QStringLiteral("filterIndex"), what == QLatin1String("open") ? 0 : -1);
        props.insert(QStringLiteral("startFolder"), what == QLatin1String("open") && QFile::exists(pics) ? pics : home);
    } else if (what == QLatin1String("save") || what == QLatin1String("savefiles")) {
        props.insert(QStringLiteral("mode"), what);
        props.insert(QStringLiteral("askTitle"), what == QLatin1String("save") ? QStringLiteral("Export Picture") : QString());
        props.insert(QStringLiteral("startFolder"), QFile::exists(docs) ? docs : home);
        props.insert(QStringLiteral("startName"), QStringLiteral("Harbour at dusk.png"));
        props.insert(QStringLiteral("filters"), QVariantList{images});
        props.insert(QStringLiteral("filterIndex"), 0);
        props.insert(QStringLiteral("files"), QStringList{QStringLiteral("Harbour at dusk.png"), QStringLiteral("Harbour at dawn.png")});
        props.insert(QStringLiteral("choices"), QVariantList{QVariantMap{{QStringLiteral("id"), QStringLiteral("quality")}, {QStringLiteral("label"), QStringLiteral("Quality")},
                                                                         {QStringLiteral("options"), QVariantList{QVariantMap{{QStringLiteral("value"), QStringLiteral("high")}, {QStringLiteral("label"), QStringLiteral("High")}},
                                                                                                                  QVariantMap{{QStringLiteral("value"), QStringLiteral("small")}, {QStringLiteral("label"), QStringLiteral("Small file")}}}},
                                                                         {QStringLiteral("initial"), QStringLiteral("high")}},
                                                             QVariantMap{{QStringLiteral("id"), QStringLiteral("details")}, {QStringLiteral("label"), QStringLiteral("Keep camera details")},
                                                                         {QStringLiteral("options"), QVariantList{}}, {QStringLiteral("initial"), QStringLiteral("false")}}});
    } else if (what == QLatin1String("print") || what == QLatin1String("prepare")) {
        // A store app's print: its finished pages (--demo print FILE.pdf), or asking first
        auto *printAnswer = new WindowAnswer(this);
        connect(printAnswer, &WindowAnswer::given, this, [](const QVariant &v) {
            const QVariantMap r = v.toMap();
            std::printf("answer: printed=%d saved=%s settings=%d job=%d\n", r.value("printed").toBool(), qPrintable(r.value("saved").toString()),
                        r.value("settings").toBool(), r.value("job").toInt());
            if (r.value("settings").toBool())
                std::printf("page-setup: %s\n", qPrintable(PrintPortal::gtkPageSetup(r.value("options").toMap(), r.value("margins").toMap()).value("Name").toString()));
            std::fflush(stdout);
            QCoreApplication::exit(0);
        });
        const QStringList args = QCoreApplication::arguments();
        const int at = args.indexOf(QStringLiteral("--document"));
        QString document = at >= 0 ? args.value(at + 1) : QString();
        if (document.isEmpty() && what == QLatin1String("print")) document = PrintPortal::sampleDocument();
        const int ch = args.indexOf(QStringLiteral("--choices"));
        const QVariantMap choices = ch >= 0 ? QJsonDocument::fromJson(args.value(ch + 1).toUtf8()).object().toVariantMap() : QVariantMap();
        return m_print->show({{QStringLiteral("answer"), QVariant::fromValue<QObject *>(printAnswer)},
                              {QStringLiteral("mode"), what == QLatin1String("prepare") ? QStringLiteral("settings") : QStringLiteral("document")},
                              {QStringLiteral("documentTitle"), what == QLatin1String("prepare") ? QStringLiteral("Saturday walk") : QStringLiteral("Harbour Lights")},
                              {QStringLiteral("document"), document},
                              {QStringLiteral("appName"), what == QLatin1String("prepare") ? QStringLiteral("Lumen Photo") : QStringLiteral("Fable Reader")},
                              {QStringLiteral("appIcon"), QString()},
                              {QStringLiteral("choices"), choices}}) != nullptr;
    } else if (what == QLatin1String("email")) {
        // "Send by email" from a made-up store app, with the files named after --files
        const QStringList args = QCoreApplication::arguments();
        const int at = args.indexOf(QStringLiteral("--files"));
        QStringList files;
        for (int i = at + 1; at >= 0 && i < args.size() && !args.at(i).startsWith(QLatin1String("--")); ++i) files << args.at(i);
        QString why;
        const QString id = EmailPortal::prepare(QStringLiteral("org.example.LumenPhoto"), QStringLiteral("Lumen Photo"), QString(),
                                                {{QStringLiteral("addresses"), QStringList{QStringLiteral("sam@example.com")}},
                                                 {QStringLiteral("bcc"), QStringList{QStringLiteral("archive@example.net")}},
                                                 {QStringLiteral("subject"), QStringLiteral("Photos from Saturday")},
                                                 {QStringLiteral("body"), QStringLiteral("Hi Sam,\n\nHere are the three from the walk, the lake ones came out best.\n\nAlex")},
                                                 {QStringLiteral("attachments"), files}}, &why);
        if (id.isEmpty()) {
            std::fprintf(stderr, "%s\n", qPrintable(why));
            return false;
        }
        std::printf("compose: mailto:?x-zirah-compose=%s\n", qPrintable(id));
        std::fflush(stdout);
        if (!args.contains(QStringLiteral("--no-mail"))) {
            why = EmailPortal::startMail(id, {});
            if (!why.isEmpty()) std::fprintf(stderr, "%s\n", qPrintable(why));
        }
        QMetaObject::invokeMethod(qApp, [] { QCoreApplication::exit(0); }, Qt::QueuedConnection);
        return true;
    } else if (what == QLatin1String("apps")) {
        props.insert(QStringLiteral("apps"), AppChooserPortal::describe({QStringLiteral("org.zirah.Pictures"), QStringLiteral("org.zirah.Paint"),
                                                                         QStringLiteral("firefox-esr"), QStringLiteral("org.zirah.Files")}));
        props.insert(QStringLiteral("lastChoice"), QStringLiteral("org.zirah.Paint"));
        props.insert(QStringLiteral("what"), QStringLiteral("Harbour at dusk.png"));
        props.insert(QStringLiteral("contentType"), QStringLiteral("image/png"));
        props.insert(QStringLiteral("askingName"), QStringLiteral("Stellar Chat"));
        props.remove(QStringLiteral("appName"));
        props.remove(QStringLiteral("appId"));
        return m_apps->show(props) != nullptr;
    } else {
        return false;
    }
    return m_files->show(props) != nullptr;
}

// ---- adaptors ----------------------------------------------------------------

FileChooserAdaptor::FileChooserAdaptor(QObject *root, FileChooserPortal *impl) : QDBusAbstractAdaptor(root), m_impl(impl) {}

uint FileChooserAdaptor::OpenFile(const QDBusObjectPath &handle, const QString &app_id, const QString &, const QString &title,
                                  const QVariantMap &options, const QDBusMessage &message, QVariantMap &)
{
    message.setDelayedReply(true);
    m_impl->request(FileChooserPortal::Open, message, handle.path(), app_id, title, options);
    return 0;
}

uint FileChooserAdaptor::SaveFile(const QDBusObjectPath &handle, const QString &app_id, const QString &, const QString &title,
                                  const QVariantMap &options, const QDBusMessage &message, QVariantMap &)
{
    message.setDelayedReply(true);
    m_impl->request(FileChooserPortal::Save, message, handle.path(), app_id, title, options);
    return 0;
}

uint FileChooserAdaptor::SaveFiles(const QDBusObjectPath &handle, const QString &app_id, const QString &, const QString &title,
                                   const QVariantMap &options, const QDBusMessage &message, QVariantMap &)
{
    message.setDelayedReply(true);
    m_impl->request(FileChooserPortal::SaveMany, message, handle.path(), app_id, title, options);
    return 0;
}

SettingsAdaptor::SettingsAdaptor(QObject *root, SettingsPortal *impl) : QDBusAbstractAdaptor(root), m_impl(impl)
{
    connect(impl, &SettingsPortal::settingChanged, this, &SettingsAdaptor::SettingChanged);
}

SettingsMap SettingsAdaptor::ReadAll(const QStringList &namespaces, const QDBusMessage &message)
{
    if (!m_impl->accept(message)) return {};
    return m_impl->readAll(namespaces);
}

QDBusVariant SettingsAdaptor::Read(const QString &namespace_, const QString &key, const QDBusMessage &message)
{
    if (!m_impl->accept(message)) return {};
    QVariant value;
    if (!m_impl->read(namespace_, key, &value)) {
        message.setDelayedReply(true);
        QDBusConnection::sessionBus().send(message.createErrorReply(QStringLiteral("org.freedesktop.portal.Error.NotFound"),
                                                                    QStringLiteral("Requested setting not found")));
        return {};
    }
    return QDBusVariant(value);
}

AppChooserAdaptor::AppChooserAdaptor(QObject *root, AppChooserPortal *impl) : QDBusAbstractAdaptor(root), m_impl(impl) {}

uint AppChooserAdaptor::ChooseApplication(const QDBusObjectPath &handle, const QString &app_id, const QString &, const QStringList &choices,
                                          const QVariantMap &options, const QDBusMessage &message, QVariantMap &)
{
    message.setDelayedReply(true);
    m_impl->choose(message, handle.path(), app_id, choices, options);
    return 0;
}

void AppChooserAdaptor::UpdateChoices(const QDBusObjectPath &handle, const QStringList &choices, const QDBusMessage &message)
{
    m_impl->updateChoices(message, handle.path(), choices);
}

NotificationAdaptor::NotificationAdaptor(QObject *root, NotificationPortal *impl) : QDBusAbstractAdaptor(root), m_impl(impl)
{
    connect(impl, &NotificationPortal::actionInvoked, this, &NotificationAdaptor::ActionInvoked);
}

void NotificationAdaptor::AddNotification(const QString &app_id, const QString &id, const QVariantMap &notification, const QDBusMessage &message)
{
    m_impl->add(message, app_id, id, notification);
}

void NotificationAdaptor::RemoveNotification(const QString &app_id, const QString &id, const QDBusMessage &message)
{
    m_impl->remove(message, app_id, id);
}

InhibitAdaptor::InhibitAdaptor(QObject *root, InhibitPortal *impl) : QDBusAbstractAdaptor(root), m_impl(impl)
{
    connect(impl, &InhibitPortal::stateChanged, this, &InhibitAdaptor::StateChanged);
}

void InhibitAdaptor::Inhibit(const QDBusObjectPath &handle, const QString &app_id, const QString &, uint flags, const QVariantMap &options,
                             const QDBusMessage &message)
{
    m_impl->inhibit(message, handle.path(), app_id, flags, options);
}

uint InhibitAdaptor::CreateMonitor(const QDBusObjectPath &handle, const QDBusObjectPath &session_handle, const QString &app_id,
                                   const QString &, const QDBusMessage &message)
{
    return m_impl->createMonitor(message, handle.path(), session_handle.path(), app_id);
}

void InhibitAdaptor::QueryEndResponse(const QDBusObjectPath &, const QDBusMessage &) {}

PrintAdaptor::PrintAdaptor(QObject *root, PrintPortal *impl) : QDBusAbstractAdaptor(root), m_impl(impl) {}

uint PrintAdaptor::PreparePrint(const QDBusObjectPath &handle, const QString &app_id, const QString &, const QString &title,
                                const QVariantMap &settings, const QVariantMap &page_setup, const QVariantMap &options,
                                const QDBusMessage &message, QVariantMap &)
{
    message.setDelayedReply(true);
    m_impl->preparePrint(message, handle.path(), app_id, title, settings, page_setup, options);
    return 0;
}

uint PrintAdaptor::Print(const QDBusObjectPath &handle, const QString &app_id, const QString &, const QString &title,
                         const QDBusUnixFileDescriptor &fd, const QVariantMap &options, const QDBusMessage &message, QVariantMap &)
{
    message.setDelayedReply(true);
    m_impl->print(message, handle.path(), app_id, title, fd, options);
    return 0;
}

EmailAdaptor::EmailAdaptor(QObject *root, EmailPortal *impl) : QDBusAbstractAdaptor(root), m_impl(impl) {}

uint EmailAdaptor::ComposeEmail(const QDBusObjectPath &handle, const QString &app_id, const QString &, const QVariantMap &options,
                                const QDBusMessage &message, QVariantMap &)
{
    message.setDelayedReply(true);
    m_impl->compose(message, handle.path(), app_id, options);
    return 0;
}

BackgroundAdaptor::BackgroundAdaptor(QObject *root, BackgroundPortal *impl) : QDBusAbstractAdaptor(root), m_impl(impl)
{
    connect(impl, &BackgroundPortal::runningChanged, this, &BackgroundAdaptor::RunningApplicationsChanged);
}

QVariantMap BackgroundAdaptor::GetAppState(const QDBusMessage &message)
{
    return m_impl->appState(message);
}

uint BackgroundAdaptor::NotifyBackground(const QDBusObjectPath &handle, const QString &app_id, const QString &, const QDBusMessage &message,
                                         QVariantMap &results)
{
    return m_impl->notifyBackground(message, handle.path(), app_id, results);
}

bool BackgroundAdaptor::EnableAutostart(const QString &app_id, bool enable, const QStringList &commandline, uint flags, const QDBusMessage &message)
{
    return m_impl->enableAutostart(message, app_id, enable, commandline, flags);
}
}
