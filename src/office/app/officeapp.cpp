#include "officeapp.h"

#include "officepeek.h"
#include "opener.h"

#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QPainter>
#include <QPdfWriter>
#include <QProcess>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThreadPool>
#include <QUrl>
#include <QtConcurrent>

#include <sys/xattr.h>
#include <unistd.h>

namespace
{
const char *kUpdates = "org.zirah.Updates";
const char *kUpdatesPath = "/org/zirah/Updates";
const char *kUpdatesIface = "org.zirah.Updates1";
const char *kSoffice = "/usr/lib/libreoffice/program/soffice";
constexpr int kPasswordWaitMs = 10 * 60 * 1000;   // polkit's password: the service gives up first

QString homeDir() { return QDir::homePath(); }
// A standard folder by its name in the person's language (~/Dokument in Swedish)
QString standard(QStandardPaths::StandardLocation l, const char *english)
{
    const QString p = QStandardPaths::writableLocation(l);
    return p.isEmpty() || p == homeDir() ? homeDir() + u'/' + QLatin1String(english) : p;
}
QString documentsDir() { return standard(QStandardPaths::DocumentsLocation, "Documents"); }
QString dataDir() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/office"); }
QString mailDir()
{
    // (tests and pictures: ZIRAH_OFFICE_MAIL_DIR)
    return qEnvironmentVariable("ZIRAH_OFFICE_MAIL_DIR", QStringLiteral("/run/user/%1/zirah-mail").arg(::getuid()));
}

QString program(const char *env, const char *installed)
{
    const QString test = qEnvironmentVariable(env);
    return test.isEmpty() ? QString::fromLatin1(installed) : test;
}

QString originUrl(const QString &path)
{
    char buf[2048];
    const ssize_t n = ::getxattr(QFile::encodeName(path).constData(), "user.xdg.origin.url", buf, sizeof buf - 1);
    return n > 0 ? QString::fromUtf8(buf, int(n)) : QString();
}

QString formatOf(const QString &path) { return QFileInfo(path).suffix().toLower(); }

// The folder a file's in, as the sidebar names it
QString placeOf(const QString &path)
{
    if (path.startsWith(mailDir() + u'/')) return QStringLiteral("Mail");
    // (the sidebar's keys; the folders by their names in the person's language)
    const std::pair<QStandardPaths::StandardLocation, const char *> places[] = {
        {QStandardPaths::DocumentsLocation, "Documents"}, {QStandardPaths::DesktopLocation, "Desktop"}, {QStandardPaths::DownloadLocation, "Downloads"}};
    for (const auto &[l, p] : places)
        if (path.startsWith(standard(l, p) + u'/')) return QString::fromLatin1(p);
    return {};
}

QString uniqueName(const QString &dir, const QString &base, const QString &ext)
{
    QString p = dir + u'/' + base + u'.' + ext;
    for (int i = 2; QFileInfo::exists(p) && i < 1000; ++i) p = dir + u'/' + base + QStringLiteral(" (%1).").arg(i) + ext;
    return p;
}
}

OfficeApp *OfficeApp::instance()
{
    static OfficeApp *app = new OfficeApp;
    return app;
}

OfficeApp::OfficeApp(QObject *parent) : QObject(parent)
{
    QDir().mkpath(dataDir());
    QFile f(dataDir() + QStringLiteral("/trusted.json"));
    if (f.open(QIODevice::ReadOnly))
        for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array()) m_trusted.insert(v.toString());
    m_editor = QVariantMap{{"state", editorHere() ? "on" : "none"}, {"service", false}};
    loadTemplates();
    m_poll.setInterval(1500);
    connect(&m_poll, &QTimer::timeout, this, &OfficeApp::readAddon);
    QDBusConnection::systemBus().connect(QString::fromLatin1(kUpdates), QString::fromLatin1(kUpdatesPath), QString::fromLatin1(kUpdatesIface),
                                         QStringLiteral("Changed"), this, SLOT(refreshEditor()));
    readAddon();
    // Zirah AI's card: the assistant's state (it tells when it changes)
    QDBusConnection::systemBus().connect(QStringLiteral("org.zirah.AI"), QStringLiteral("/org/zirah/AI"), QStringLiteral("org.zirah.AI1"),
                                         QStringLiteral("Changed"), this, SLOT(readAi()));
    readAi();
    rescan();
}

// ---- What's here ---------------------------------------------------------------------------

QVariantMap OfficeApp::describe(const QString &path) const
{
    const QFileInfo fi(path);
    QVariantMap m{{"path", fi.absoluteFilePath()}, {"name", fi.fileName()}, {"base", fi.completeBaseName()}, {"format", formatOf(path)},
                  {"kind", officepeek::kindOf(path)}, {"folder", fi.absolutePath()}, {"place", placeOf(fi.absoluteFilePath())},
                  {"modified", fi.lastModified().toMSecsSinceEpoch()}, {"size", fi.size()}, {"exists", fi.exists()}};
    // Where it came from: Mail's opened attachments, the web (Downloads' record or
    // Firefox's), a plugged-in drive; once the person edits it, it's theirs
    QString origin, text;
    const QString abs = fi.absoluteFilePath();
    const QString url = originUrl(abs);
    if (abs.startsWith(mailDir() + u'/')) {
        origin = QStringLiteral("mail");
        text = tr("From Mail");
    } else if (abs.startsWith(QLatin1String("/media/")) || abs.startsWith(QLatin1String("/run/media/"))) {
        origin = QStringLiteral("drive");
        text = tr("On a drive");
    } else if (!url.isEmpty() || placeOf(abs) == QLatin1String("Downloads")) {
        origin = QStringLiteral("web");
        text = tr("Downloaded");
        if (!url.isEmpty()) m[QStringLiteral("originHost")] = QUrl(url).host();
    }
    if (!origin.isEmpty() && m_trusted.contains(abs)) {
        m[QStringLiteral("trustedOrigin")] = origin;
        origin.clear();
    }
    m[QStringLiteral("origin")] = origin;
    m[QStringLiteral("originText")] = text;
    return m;
}

void OfficeApp::rescan()
{
    if (m_scanning) return;
    m_scanning = true;
    emit filesChanged();
    const QString history = dataDir() + QStringLiteral("/history.json");
    auto *w = new QFutureWatcher<QStringList>(this);
    connect(w, &QFutureWatcher<QStringList>::finished, this, [this, w] {
        const QStringList paths = w->result();
        w->deleteLater();
        QList<QVariantMap> all;
        for (const QString &p : paths) all << describe(p);
        std::sort(all.begin(), all.end(), [](const QVariantMap &a, const QVariantMap &b) {
            return a.value(QStringLiteral("modified")).toLongLong() > b.value(QStringLiteral("modified")).toLongLong();
        });
        m_files.clear();
        QVariantMap counts;
        for (const QVariantMap &m : all) {
            m_files << m;
            const QString kind = m.value(QStringLiteral("kind")).toString();
            counts[kind] = counts.value(kind).toInt() + 1;
            const QString place = m.value(QStringLiteral("place")).toString();
            if (!place.isEmpty()) counts[place] = counts.value(place).toInt() + 1;
        }
        counts[QStringLiteral("recent")] = int(std::min<qsizetype>(m_files.size(), 24));
        m_counts = counts;
        m_scanning = false;
        emit filesChanged();
    });
    w->setFuture(QtConcurrent::run([history] {
        QSet<QString> seen;
        QStringList out;
        auto take = [&](const QString &p) {
            if (out.size() >= 2000 || officepeek::kindOf(p).isEmpty()) return;
            const QString name = QFileInfo(p).fileName();
            if (name.startsWith(QLatin1String(".~lock.")) || name.startsWith(u'~')) return;   // LibreOffice's and Word's lock files
            const QString c = QFileInfo(p).absoluteFilePath();
            if (seen.contains(c)) return;
            seen.insert(c);
            out << c;
        };
        const QList<QPair<QString, int>> roots{{documentsDir(), 5}, {standard(QStandardPaths::DesktopLocation, "Desktop"), 2},
                                               {standard(QStandardPaths::DownloadLocation, "Downloads"), 2}, {mailDir(), 3}};
        for (const auto &[root, depth] : roots) {
            QDirIterator it(root, QDir::Files | QDir::Readable | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString p = it.next();
                if (p.mid(root.size()).count(u'/') > depth) continue;
                if (p.contains(QLatin1String("/."))) continue;   // hidden folders
                take(p);
            }
        }
        QFile f(history);
        if (f.open(QIODevice::ReadOnly))
            for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array())
                if (QFileInfo::exists(v.toString())) take(v.toString());
        return out;
    }));
}

void OfficeApp::remember(const QString &path)
{
    const QString file = dataDir() + QStringLiteral("/history.json");
    QFile f(file);
    QJsonArray a;
    if (f.open(QIODevice::ReadOnly)) a = QJsonDocument::fromJson(f.readAll()).array();
    f.close();
    QJsonArray out{QFileInfo(path).absoluteFilePath()};
    for (const QJsonValue &v : a)
        if (v.toString() != out.first().toString() && out.size() < 200) out.append(v);
    QSaveFile s(file);
    if (s.open(QIODevice::WriteOnly)) {
        s.write(QJsonDocument(out).toJson(QJsonDocument::Compact));
        s.commit();
    }
}

void OfficeApp::trust(const QString &path)
{
    const QString abs = QFileInfo(path).absoluteFilePath();
    m_trusted.insert(abs);
    QJsonArray a;
    for (const QString &p : std::as_const(m_trusted)) a.append(p);
    QSaveFile s(dataDir() + QStringLiteral("/trusted.json"));
    if (s.open(QIODevice::WriteOnly)) {
        s.write(QJsonDocument(a).toJson(QJsonDocument::Compact));
        s.commit();
    }
}

// ---- Templates -----------------------------------------------------------------------------

void OfficeApp::loadTemplates()
{
    const QString dir = qEnvironmentVariable("ZIRAH_OFFICE_TEMPLATES", QStringLiteral("/usr/share/zirah/office/templates"));
    QFile f(dir + QStringLiteral("/templates.json"));
    QVariantList out;
    if (f.open(QIODevice::ReadOnly)) {
        for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array()) {
            QVariantMap t = v.toObject().toVariantMap();
            QVariantMap files;
            const QVariantMap given = t.value(QStringLiteral("files")).toMap();
            for (auto it = given.cbegin(); it != given.cend(); ++it) files[it.key()] = dir + u'/' + it.value().toString();
            t[QStringLiteral("files")] = files;
            t[QStringLiteral("zirah")] = true;
            out << t;
        }
    }
    // The person's own: anything in Documents › Templates
    QDirIterator it(documentsDir() + QStringLiteral("/Templates"), QDir::Files | QDir::Readable);
    while (it.hasNext()) {
        const QString p = it.next();
        const QString kind = officepeek::kindOf(p);
        if (kind.isEmpty()) continue;
        out << QVariantMap{{"id", p}, {"title", QFileInfo(p).completeBaseName()}, {"kind", kind}, {"category", "mine"},
                           {"description", tr("Your own template, in Documents › Templates.")},
                           {"files", QVariantMap{{formatOf(p), p}}}, {"zirah", false}};
    }
    m_templates = out;
    emit templatesChanged();
}

// ---- The editor ----------------------------------------------------------------------------

bool OfficeApp::editorHere() const
{
    if (qEnvironmentVariableIsSet("ZIRAH_OFFICE_EDITOR")) return qEnvironmentVariable("ZIRAH_OFFICE_EDITOR") == QLatin1String("on");
    return QFileInfo(QString::fromLatin1(kSoffice)).isExecutable();
}

void OfficeApp::refreshEditor() { readAddon(); }

// Zirah AI inside the editor: Home's card shows while the assistant and its
// Zirah Office switch are on, until it's turned off or hidden here, or the
// deck has been used (zirah-office-ai keeps its speed file then)
void OfficeApp::readAi()
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.AI"), QStringLiteral("/org/zirah/AI"), QStringLiteral("org.zirah.AI1"),
                                                    QStringLiteral("Status"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 15000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        QDBusPendingReply<QString> r = *w;
        const QJsonObject s = r.isError() ? QJsonObject() : QJsonDocument::fromJson(r.value().toUtf8()).object();
        const bool on = s.value(QLatin1String("on")).toBool();
        const bool officeOn = s.value(QLatin1String("office")).toObject().value(QLatin1String("on")).toBool();
        const bool hidden = QFile::exists(dataDir() + QStringLiteral("/ai-card-hidden"));
        const bool used = QFile::exists(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/office-ai-speed.json"));
        const QVariantMap a{{"show", on && officeOn && !hidden && !used}, {"on", on}, {"officeOn", officeOn}};
        if (a == m_ai) return;
        m_ai = a;
        emit aiChanged();
    });
}

void OfficeApp::aiCard(const QString &what)
{
    if (what == QLatin1String("how")) {
        zirah::launchApp(QStringLiteral("org.zirah.ControlPanel"), {QStringLiteral("--page"), QStringLiteral("ai")});
        return;
    }
    if (what == QLatin1String("off")) {
        // Control Panel's own switch (the person at the computer may change it)
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.AI"), QStringLiteral("/org/zirah/AI"), QStringLiteral("org.zirah.AI1"),
                                                        QStringLiteral("SetSee"));
        m.setArguments({QStringLiteral("office"), false});
        QDBusConnection::systemBus().asyncCall(m, 120000);
    }
    QFile f(dataDir() + QStringLiteral("/ai-card-hidden"));
    if (f.open(QIODevice::WriteOnly)) f.close();
    m_ai[QStringLiteral("show")] = false;
    emit aiChanged();
}

void OfficeApp::readAddon()
{
    if (!m_demo.isEmpty() && m_editor.value(QStringLiteral("known")).toBool()) return;
    QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kUpdates), QString::fromLatin1(kUpdatesPath), QString::fromLatin1(kUpdatesIface),
                                                    QStringLiteral("Addons"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 15000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        QDBusPendingReply<QString> r = *w;
        const bool was = m_editor.value(QStringLiteral("state")).toString() == QLatin1String("on");
        QVariantMap a{{"state", "none"}, {"service", !r.isError()}};
        if (!r.isError()) {
            for (const QJsonValue &v : QJsonDocument::fromJson(r.value().toUtf8()).array()) {
                const QJsonObject o = v.toObject();
                if (o.value(QLatin1String("name")).toString() != QLatin1String("office")) continue;
                a = o.toVariantMap();
                a[QStringLiteral("service")] = true;
                a[QStringLiteral("known")] = true;
            }
        }
        if (editorHere() && a.value(QStringLiteral("state")).toString() != QLatin1String("removing")) a[QStringLiteral("state")] = QStringLiteral("on");
        else if (!r.isError() && !a.value(QStringLiteral("known")).toBool()) a[QStringLiteral("state")] = QStringLiteral("unavailable");
        if (m_asking) a[QStringLiteral("asking")] = true;
        if (m_editor.contains(QStringLiteral("error")) && a.value(QStringLiteral("state")).toString() == QLatin1String("none"))
            a[QStringLiteral("error")] = m_editor.value(QStringLiteral("error"));
        m_editor = a;
        const QString state = a.value(QStringLiteral("state")).toString();
        if (state == QLatin1String("installing") || m_asking) {
            if (!m_poll.isActive()) m_poll.start();
        } else {
            m_poll.stop();
        }
        emit editorChanged();
        if (!was && state == QLatin1String("on")) emit editorReady();
    });
}

void OfficeApp::getEditor()
{
    if (m_asking || editorHere()) return;
    m_asking = true;
    m_editor[QStringLiteral("asking")] = true;
    m_editor.remove(QStringLiteral("error"));
    emit editorChanged();
    QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kUpdates), QString::fromLatin1(kUpdatesPath), QString::fromLatin1(kUpdatesIface),
                                                    QStringLiteral("InstallAddon"));
    m.setArguments({QStringLiteral("office")});
    // An administrator's password first (polkit, through the shell's agent), as for every add-on
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, kPasswordWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        m_asking = false;
        QDBusPendingReply<> r = *w;
        m_editor[QStringLiteral("asking")] = false;
        if (r.isError()) {
            const QString e = r.error().name() == QLatin1String("org.freedesktop.DBus.Error.ServiceUnknown")
                                  ? tr("Add-ons come from Zirah's updates, which this computer doesn't have (a development copy of Zirah).")
                              : r.error().name() == QLatin1String("org.freedesktop.DBus.Error.AccessDenied") || r.error().message().contains(QLatin1String("uthoriz"))
                                  ? tr("Getting the editor needs an administrator’s password.")
                                  : r.error().message();
            m_editor[QStringLiteral("error")] = e;
            emit editorChanged();
            return;
        }
        m_poll.start();
        readAddon();
    });
}

bool OfficeApp::startEditor(const QStringList &args)
{
    if (!editorHere()) return false;
    const QString exe = program("ZIRAH_OFFICE_EDIT", "/usr/libexec/zirah-office-edit");
    qint64 pid = 0;
    if (!QProcess::startDetached(exe, args, QString(), &pid)) {
        emit toast(tr("The editor couldn’t start."));
        return false;
    }
    return true;
}

QString OfficeApp::open(const QString &path)
{
    const QVariantMap d = describe(path);
    if (!d.value(QStringLiteral("exists")).toBool()) {
        emit toast(tr("“%1” isn’t there any more.").arg(d.value(QStringLiteral("name")).toString()));
        return QString();
    }
    remember(d.value(QStringLiteral("path")).toString());
    // A stranger's file: look first (Office's Protected View)
    if (!d.value(QStringLiteral("origin")).toString().isEmpty()) return QStringLiteral("viewer");
    return edit(path);
}

// One question at a time; nothing happens when the chooser is cancelled
void OfficeApp::chooseFile()
{
    if (m_choosing) return;
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;
    const QString token = QStringLiteral("zirahoffice%1").arg(QRandomGenerator::global()->bounded(1000000));
    // The request's path is known ahead (sender name and token): listen before asking
    const QString sender = bus.baseService().mid(1).replace(QLatin1Char('.'), QLatin1Char('_'));
    bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token),
                QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"), this, SLOT(onFileChosen(uint, QVariantMap)));
    m_choosing = true;
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
                                                    QStringLiteral("org.freedesktop.portal.FileChooser"), QStringLiteral("OpenFile"));
    m << QString() << QString()   // (the chooser's own title: Open File)
      << QVariantMap{{QStringLiteral("handle_token"), token}, {QStringLiteral("modal"), true}};
    auto *watch = new QDBusPendingCallWatcher(bus.asyncCall(m), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (w->isError()) {   // no portal: nothing will answer
            m_choosing = false;
            emit toast(tr("Files couldn’t open to choose: %1").arg(w->error().message()));
        }
    });
}

void OfficeApp::onFileChosen(uint response, const QVariantMap &results)
{
    m_choosing = false;
    const QStringList uris = results.value(QStringLiteral("uris")).toStringList();
    if (response == 0 && !uris.isEmpty()) emit fileChosen(QUrl(uris.first()).toLocalFile());
}

QString OfficeApp::edit(const QString &path)
{
    const QString abs = QFileInfo(path).absoluteFilePath();
    if (!editorHere()) {
        m_pending = QStringLiteral("edit:") + abs;
        emit editorChanged();
        return QStringLiteral("getting");
    }
    remember(abs);
    if (!describe(abs).value(QStringLiteral("origin")).toString().isEmpty()) trust(abs);
    return startEditor({abs}) ? QStringLiteral("edit") : QString();
}

QString OfficeApp::newDocument(const QString &kind)
{
    static const QStringList kinds{"writer", "calc", "impress", "draw"};
    if (!kinds.contains(kind)) return {};
    if (!editorHere()) {
        m_pending = QStringLiteral("new:") + kind;
        emit editorChanged();
        return QStringLiteral("getting");
    }
    return startEditor({QStringLiteral("--new"), kind}) ? QStringLiteral("edit") : QString();
}

QString OfficeApp::useTemplate(const QString &file, const QString &title)
{
    if (!QFileInfo::exists(file)) return {};
    // A real file in Documents, named after the template; the template stays as it was
    const QString dir = documentsDir();
    QDir().mkpath(dir);
    QString base = title.trimmed().isEmpty() ? QFileInfo(file).completeBaseName() : title.trimmed();
    base.replace(u'/', u'-');
    const QString target = uniqueName(dir, base, formatOf(file));
    if (!QFile::copy(file, target)) {
        emit toast(tr("A copy couldn’t be made in Documents."));
        return {};
    }
    QFile::setPermissions(target, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther);
    remember(target);
    rescan();
    if (!editorHere()) {
        m_pending = QStringLiteral("edit:") + target;
        emit editorChanged();
        return target;
    }
    startEditor({target});
    return target;
}

void OfficeApp::runPending()
{
    const QString p = m_pending;
    m_pending.clear();
    emit editorChanged();
    if (p.startsWith(QLatin1String("edit:"))) edit(p.mid(5));
    else if (p.startsWith(QLatin1String("new:"))) newDocument(p.mid(4));
}

void OfficeApp::clearPending()
{
    m_pending.clear();
    emit editorChanged();
}

// ---- The safe viewer ------------------------------------------------------------------------

int OfficeApp::load(const QString &path, int width)
{
    const int serial = ++m_serial;
    auto *w = new QFutureWatcher<officepeek::Result>(this);
    connect(w, &QFutureWatcher<officepeek::Result>::finished, this, [this, w, serial, path] {
        const officepeek::Result r = w->result();
        w->deleteLater();
        {
            QMutexLocker lock(&m_lock);
            // Only the newest document's pages are kept
            m_pages.clear();
            m_pages.insert(serial, r.pages);
        }
        emit loaded(serial, path, r.facts.toVariantMap(), int(r.pages.size()), r.ok ? QString() : r.error);
    });
    w->setFuture(QtConcurrent::run([path, width] {
        return officepeek::run(QStringLiteral("pages"), path, {QStringLiteral("--width"), QString::number(width), QStringLiteral("--pages"), QStringLiteral("60")}, 30000);
    }));
    return serial;
}

QImage OfficeApp::page(int serial, int n) const
{
    QMutexLocker lock(&m_lock);
    return m_pages.value(serial).value(n);
}

// Exact pages: the editor without a window, in walls of its own, a copy in
// and a PDF out; kept by the file's SHA-256 (200 MB at most)
QString OfficeApp::exactPdfSync(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > officepeek::kMaxBytes) {
        *error = tr("The file couldn’t be read.");
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(&f);
    f.seek(0);
    const QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/zirah/office-pages");
    QDir().mkpath(cacheDir);
    const QString pdf = cacheDir + u'/' + QString::fromLatin1(hash.result().toHex()) + QStringLiteral(".pdf");
    if (QFileInfo(pdf).size() > 0) return pdf;
    QProcess p;
    p.setStandardErrorFile(QProcess::nullDevice());
    p.start(program("ZIRAH_OFFICE_RENDER", "/usr/libexec/zirah-office-render"), {QStringLiteral("--name"), QFileInfo(path).fileName()});
    if (!p.waitForStarted(5000)) {
        *error = tr("The editor’s page drawer didn’t start.");
        return {};
    }
    while (!f.atEnd()) {
        p.write(f.read(1 << 20));
        p.waitForBytesWritten(5000);
    }
    p.closeWriteChannel();
    QByteArray out;
    QElapsedTimer t;
    t.start();
    while (p.state() == QProcess::Running && t.elapsed() < 45000) {
        p.waitForReadyRead(200);
        out += p.readAllStandardOutput();
    }
    if (p.state() == QProcess::Running) {
        p.kill();
        p.waitForFinished(2000);
        *error = tr("This file stopped Zirah’s safe converter (it took too long).");
        return {};
    }
    out += p.readAllStandardOutput();
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0 || !out.startsWith("%PDF")) {
        *error = p.exitCode() == 3 ? tr("Exact pages need the editor.") : tr("This file stopped Zirah’s safe converter. It may be damaged, or made to attack office apps.");
        return {};
    }
    QSaveFile s(pdf);
    if (!s.open(QIODevice::WriteOnly)) return {};
    s.write(out);
    s.commit();
    // The cache stays under 200 MB: the oldest go first
    QFileInfoList all = QDir(cacheDir).entryInfoList({QStringLiteral("*.pdf")}, QDir::Files, QDir::Time);
    qint64 total = 0;
    for (const QFileInfo &fi : all) {
        total += fi.size();
        if (total > (qint64(200) << 20)) QFile::remove(fi.filePath());
    }
    return pdf;
}

void OfficeApp::exact(const QString &path)
{
    if (!editorHere()) {
        emit exactReady(path, QString(), tr("Exact pages need the editor."));
        return;
    }
    auto *w = new QFutureWatcher<QPair<QString, QString>>(this);
    connect(w, &QFutureWatcher<QPair<QString, QString>>::finished, this, [this, w, path] {
        const auto r = w->result();
        w->deleteLater();
        emit exactReady(path, r.first, r.second);
    });
    w->setFuture(QtConcurrent::run([this, path] {
        QString error;
        const QString pdf = exactPdfSync(path, &error);
        return qMakePair(pdf, error);
    }));
}

// Without the editor: a PDF of the pages Zirah drew (pictures of pages)
QString OfficeApp::pagesPdfSync(const QString &path, QString *error)
{
    const officepeek::Result r = officepeek::run(QStringLiteral("pages"), path, {QStringLiteral("--width"), QStringLiteral("1400"), QStringLiteral("--pages"), QStringLiteral("200")}, 60000);
    if (!r.ok || r.pages.isEmpty()) {
        *error = r.error.isEmpty() ? tr("No pages could be drawn.") : r.error;
        return {};
    }
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/zirah-office");
    QDir().mkpath(dir);
    const QString pdf = dir + QStringLiteral("/print-") + QString::number(QDateTime::currentMSecsSinceEpoch()) + QStringLiteral(".pdf");
    QPdfWriter w(pdf);
    w.setResolution(150);
    w.setCreator(QStringLiteral("Zirah Office"));
    w.setTitle(QFileInfo(path).completeBaseName());
    QPainter p;
    for (int i = 0; i < r.pages.size(); ++i) {
        const QImage &img = r.pages[i];
        const QPageSize size(QSizeF(img.width() * 25.4 / 120.0 * 0.85, img.height() * 25.4 / 120.0 * 0.85), QPageSize::Millimeter);
        w.setPageSize(size);
        w.setPageMargins(QMarginsF(0, 0, 0, 0));
        if (i == 0) p.begin(&w);
        else w.newPage();
        p.drawImage(QRectF(0, 0, w.width(), w.height()), img);
    }
    p.end();
    return pdf;
}

QString OfficeApp::pdfFor(const QString &path)
{
    QString error;
    QString pdf = editorHere() ? exactPdfSync(path, &error) : QString();
    if (pdf.isEmpty()) pdf = pagesPdfSync(path, &error);
    if (pdf.isEmpty()) emit toast(error);
    return pdf;
}

QString OfficeApp::saveAsPdf(const QString &path)
{
    const QString pdf = pdfFor(path);
    if (pdf.isEmpty()) return {};
    const QFileInfo fi(path);
    QString dir = fi.absolutePath();
    if (!QFileInfo(dir).isWritable() || dir.startsWith(mailDir())) dir = documentsDir();
    const QString target = uniqueName(dir, fi.completeBaseName(), QStringLiteral("pdf"));
    if (!QFile::copy(pdf, target)) {
        emit toast(tr("The PDF couldn’t be saved."));
        return {};
    }
    emit toast(tr("Saved as “%1” in %2.").arg(QFileInfo(target).fileName(), QFileInfo(dir).fileName()));
    return target;
}

QString OfficeApp::stripCopy(const QString &path)
{
    const officepeek::Result r = officepeek::run(QStringLiteral("strip"), path, {}, 30000);
    if (!r.ok || r.file.isEmpty()) {
        emit toast(r.error.isEmpty() ? tr("A copy without the macros couldn’t be made from this file.") : r.error);
        return {};
    }
    const QFileInfo fi(path);
    QString dir = fi.absolutePath();
    if (!QFileInfo(dir).isWritable() || dir.startsWith(mailDir())) dir = documentsDir();
    const QString format = r.facts.value(QLatin1String("copyFormat")).toString(fi.suffix());
    const QString target = uniqueName(dir, tr("%1 (no macros)").arg(fi.completeBaseName()), format);
    QSaveFile s(target);
    if (!s.open(QIODevice::WriteOnly)) return {};
    s.write(r.file);
    if (!s.commit()) return {};
    // The copy is the person's own: it opens in the editor next time
    trust(target);
    remember(target);
    rescan();
    emit toast(tr("Saved “%1” in %2, without the macros.").arg(QFileInfo(target).fileName(), QFileInfo(dir).fileName()));
    return target;
}

void OfficeApp::showInFiles(const QString &path)
{
    QProcess::startDetached(QStringLiteral("zirah-files"), {QStringLiteral("--select"), path});
}

QString OfficeApp::fileSize(qint64 bytes) const { return QLocale().formattedDataSize(bytes, 0, QLocale::DataSizeTraditionalFormat); }

QString OfficeApp::when(qint64 msecs) const
{
    const QDateTime t = QDateTime::fromMSecsSinceEpoch(msecs);
    const QDate today = QDate::currentDate();
    if (t.date() == today) return tr("Today, %1").arg(QLocale().toString(t.time(), QStringLiteral("HH:mm")));
    if (t.date() == today.addDays(-1)) return tr("Yesterday");
    if (t.date().daysTo(today) < 7) return QLocale().toString(t.date(), QStringLiteral("ddd"));
    return QLocale().toString(t.date(), QStringLiteral("d MMM"));
}

void OfficeApp::demoEditor(const QString &state)
{
    if (m_demo.isEmpty()) return;
    const QString kind = state.section(u':', 0, 0);
    m_editor = QVariantMap{{"state", kind == QLatin1String("asking") ? QStringLiteral("none") : kind}, {"service", true}, {"known", true},
                           {"driver", "26.8"}, {"downloadSize", 124.0 * 1048576}, {"installedSize", 188.0 * 1048576},
                           {"progress", state.section(u':', 1, 1).toInt()}, {"asking", kind == QLatin1String("asking")}};
    if (kind == QLatin1String("installing") || kind == QLatin1String("none")) m_pending = QStringLiteral("edit:") + QDir::homePath() + QStringLiteral("/Documents/Harbour Festival plan.docx");
    emit editorChanged();
}

QString OfficeApp::today() const { return QLocale().toString(QDate::currentDate(), QStringLiteral("dddd d MMMM")); }

// ---- Pictures for QML ------------------------------------------------------------------------

QImage OfficePageProvider::requestImage(const QString &id, QSize *size, const QSize &requested)
{
    const QStringList p = id.split(u'/');
    QImage img = OfficeApp::instance()->page(p.value(0).toInt(), p.value(1).toInt());
    if (!img.isNull() && requested.width() > 0 && requested.width() < img.width()) img = img.scaledToWidth(requested.width(), Qt::SmoothTransformation);
    if (size) *size = img.size();
    return img;
}

namespace
{
class ThumbResponse : public QQuickImageResponse
{
  public:
    ThumbResponse(const QString &path, int edge)
    {
        connect(&m_watch, &QFutureWatcher<QImage>::finished, this, [this] {
            m_image = m_watch.result();
            emit finished();
        });
        auto cancelled = m_cancel;
        m_watch.setFuture(QtConcurrent::run(pool(), [path, edge, cancelled] {
            // The freedesktop.org cache Files keeps too (large: 256 px)
            const QFileInfo fi(path);
            const QString uri = QString::fromUtf8(QUrl::fromLocalFile(fi.absoluteFilePath()).toEncoded());
            const QString cache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/thumbnails/large/")
                                  + QString::fromLatin1(QCryptographicHash::hash(uri.toUtf8(), QCryptographicHash::Md5).toHex()) + QStringLiteral(".png");
            const QString mtime = QString::number(fi.lastModified().toSecsSinceEpoch());
            QImageReader cached(cache);
            if (cached.canRead() && cached.text(QStringLiteral("Thumb::MTime")) == mtime) return cached.read();
            QImage img = officepeek::thumbnail(path, std::max(edge, 256), cancelled.get());
            if (!img.isNull() && edge <= 256) {
                QDir().mkpath(QFileInfo(cache).path());
                QImage s = img;
                s.setText(QStringLiteral("Thumb::URI"), uri);
                s.setText(QStringLiteral("Thumb::MTime"), mtime);
                s.setText(QStringLiteral("Software"), QStringLiteral("Zirah Office"));
                QSaveFile out(cache);
                if (out.open(QIODevice::WriteOnly) && s.save(&out, "PNG")) out.commit();
            }
            return img;
        }));
    }
    QQuickTextureFactory *textureFactory() const override
    {
        return m_image.isNull() ? nullptr : QQuickTextureFactory::textureFactoryForImage(m_image);
    }
    QString errorString() const override { return m_image.isNull() ? QStringLiteral("no picture") : QString(); }
    void cancel() override { m_cancel->store(true); }

  private:
    static QThreadPool *pool()
    {
        static QThreadPool *p = [] {
            auto *t = new QThreadPool;
            t->setMaxThreadCount(3);
            return t;
        }();
        return p;
    }
    QFutureWatcher<QImage> m_watch;
    QImage m_image;
    std::shared_ptr<std::atomic_bool> m_cancel = std::make_shared<std::atomic_bool>(false);
};
}

QQuickImageResponse *OfficeThumbProvider::requestImageResponse(const QString &id, const QSize &requested)
{
    const int slash = id.indexOf(u'/');
    const QString path = QUrl::fromPercentEncoding(id.mid(slash + 1).toUtf8());
    return new ThumbResponse(path, std::max(requested.width(), requested.height()));
}
