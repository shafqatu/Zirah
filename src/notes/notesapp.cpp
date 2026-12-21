#include "notesapp.h"

#include "book.h"

#include "lookupword.h"
#include "fullframes.h"
#include "printservice.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

namespace
{
QQmlApplicationEngine *s_engine = nullptr;

QString settingsFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/zirah/notes.conf";
}
}

NotesApp::NotesApp(QObject *parent) : QObject(parent), m_settings(settingsFile(), QSettings::IniFormat) {}

NotesApp *NotesApp::instance()
{
    static NotesApp *app = new NotesApp(qApp);
    return app;
}

NotesApp *NotesApp::create(QQmlEngine *, QJSEngine *)
{
    NotesApp *app = instance();
    QJSEngine::setObjectOwnership(app, QJSEngine::CppOwnership);
    return app;
}

void NotesApp::setEngine(QQmlApplicationEngine *engine) { s_engine = engine; }

bool NotesApp::wrap() const { return m_settings.value("view/wrap", true).toBool(); }
void NotesApp::setWrap(bool on) { m_settings.setValue("view/wrap", on); emit settingsChanged(); }
bool NotesApp::statusBar() const { return m_settings.value("view/statusBar", true).toBool(); }
void NotesApp::setStatusBar(bool on) { m_settings.setValue("view/statusBar", on); emit settingsChanged(); }
bool NotesApp::monospace() const { return m_settings.value("view/monospace", false).toBool(); }
void NotesApp::setMonospace(bool on) { m_settings.setValue("view/monospace", on); emit settingsChanged(); }
int NotesApp::zoom() const { return qBound(50, m_settings.value("view/zoom", 100).toInt(), 300); }
void NotesApp::setZoom(int percent)
{
    m_settings.setValue("view/zoom", qBound(50, percent, 300));
    emit settingsChanged();
}

QString NotesApp::lastFolder() const
{
    const QString f = m_settings.value("files/lastFolder").toString();
    if (QFileInfo(f).isDir()) return f;
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QFileInfo(docs).isDir() ? docs : QDir::homePath();
}
void NotesApp::setLastFolder(const QString &folder)
{
    if (!QFileInfo(folder).isDir()) return;
    m_settings.setValue("files/lastFolder", folder);
    emit settingsChanged();
}

void NotesApp::newWindow(const QString &path, const QString &recoveryId)
{
    if (!s_engine) return;
    s_engine->setInitialProperties({{"startPath", path}, {"recoveryId", recoveryId}});
    s_engine->loadFromModule("Zirah.Notes", "Main");
    if (s_engine->rootObjects().isEmpty()) return;
    auto *w = qobject_cast<QQuickWindow *>(s_engine->rootObjects().constLast());
    if (!w) return;
    zirah::paintWholeFrames(w);
    // A closed window is gone for good: free it and its text.
    connect(w, &QWindow::visibleChanged, w, [w](bool visible) { if (!visible) w->deleteLater(); });
}

QString NotesApp::mdMode() const
{
    const QString m = m_settings.value("markdown/mode", "both").toString();
    return m == "edit" || m == "view" ? m : QStringLiteral("both");
}
void NotesApp::setMdMode(const QString &mode)
{
    if (mode != "edit" && mode != "both" && mode != "view") return;
    m_settings.setValue("markdown/mode", mode);
    emit settingsChanged();
}
bool NotesApp::outline() const { return m_settings.value("markdown/outline", true).toBool(); }
void NotesApp::setOutline(bool on) { m_settings.setValue("markdown/outline", on); emit settingsChanged(); }

QStringList NotesApp::allowedSites() const { return m_settings.value("markdown/sites").toStringList(); }
void NotesApp::allowSite(const QString &host)
{
    const QString h = host.trimmed().toLower();
    static const QRegularExpression hostRe(QStringLiteral("^[a-z0-9.-]{1,253}$"));
    if (!hostRe.match(h).hasMatch()) return;
    QStringList sites = allowedSites();
    if (sites.contains(h)) return;
    sites << h;
    sites.sort();
    m_settings.setValue("markdown/sites", sites);
    emit settingsChanged();
}

QString NotesApp::workFile() const { return PrintService::newWorkFile(QStringLiteral("pdf")); }

bool NotesApp::isFolder(const QString &path) const
{
    const QString p = path.startsWith("file:") ? QUrl(path).toLocalFile() : path;
    return !p.isEmpty() && QFileInfo(p).isDir();
}
bool NotesApp::isMarkdown(const QString &path) const { return Book::isMarkdown(path); }
QVariantMap NotesApp::readBook(const QString &folder) const { return Book::read(folder); }
QVariantMap NotesApp::makeSummary(const QString &folder) const { return Book::makeSummary(folder); }
QVariantMap NotesApp::addToSummary(const QString &summary, const QString &file) const { return Book::add(summary, file); }
QVariantMap NotesApp::moveInSummary(const QString &summary, int from, int before) const { return Book::move(summary, from, before); }

QString NotesApp::withSuffix(const QString &name, const QString &suffix) const
{
    const QString base = name.isEmpty() ? tr("Untitled") : name;
    const qsizetype dot = base.lastIndexOf('.');
    return (dot > 0 ? base.left(dot) : base) + "." + suffix;
}

void NotesApp::openPicture(const QString &path) const
{
    const QString pictures = QStandardPaths::findExecutable("zirah-pictures");
    if (!pictures.isEmpty() && QFileInfo(path).isFile()) QProcess::startDetached(pictures, {path});
}

void NotesApp::openLink(const QString &link)
{
    const QUrl url = link.startsWith('/') ? QUrl::fromLocalFile(link) : QUrl(link);
    if (url.isLocalFile()) {
        const QFileInfo fi(url.toLocalFile());
        if (!fi.exists()) return;
        static const QRegularExpression textRe(QStringLiteral("\\.(md|markdown|mdown|mkd|mkdn|txt|text|log)$"), QRegularExpression::CaseInsensitiveOption);
        if (fi.isDir() || textRe.match(fi.fileName()).hasMatch()) { newWindow(fi.absoluteFilePath()); return; }
        QDesktopServices::openUrl(url);
        return;
    }
    if (url.scheme() == "http" || url.scheme() == "https" || url.scheme() == "mailto") QDesktopServices::openUrl(url);
}

QString NotesApp::suggestedName(const QString &text) const
{
    QString line;
    for (const QString &l : text.split('\n')) {
        line = l.trimmed();
        if (!line.isEmpty()) break;
    }
    // Keep letters, digits, spaces and simple punctuation; nothing a file
    // system or a shell would trip over.
    line.replace(QRegularExpression(QStringLiteral("[/\\\\:*?\"<>|\\x00-\\x1F]")), QStringLiteral(" "));
    line = line.simplified();
    while (line.startsWith('.') || line.startsWith('-')) line.remove(0, 1);
    if (line.size() > 60) line = line.left(60).trimmed();
    if (line.isEmpty()) line = tr("Untitled");
    return line + ".txt";
}

QString NotesApp::timeDate() const
{
    const QLocale locale;
    const QDateTime now = QDateTime::currentDateTime();
    return locale.toString(now.time(), QLocale::ShortFormat) + " " + locale.toString(now.date(), QLocale::ShortFormat);
}

QString NotesApp::displayPath(const QString &path) const
{
    const QString home = QDir::homePath();
    if (path == home) return QStringLiteral("~");
    if (path.startsWith(home + "/")) return "~" + path.mid(home.size());
    return path;
}

QString NotesApp::folderOf(const QString &path) const { return QFileInfo(path).path(); }

QString NotesApp::printPdf(const QString &text, const QVariantMap &options, const QString &title) const
{
    return PrintService::textPdf(text, options, title, {}, monospace());
}

QString NotesApp::lookUpWord(const QString &selection) const { return zirah::lookUpWord(selection); }
void NotesApp::lookUp(const QString &selection) const { zirah::lookUp(selection); }

void NotesApp::showInFiles(const QString &path) const
{
    const QString folder = QFileInfo(path).isDir() ? path : QFileInfo(path).path();
    const QString files = QStandardPaths::findExecutable("zirah-files");
    if (!files.isEmpty()) QProcess::startDetached(files, {folder});
}

void NotesApp::olderVersions(const QString &path) const
{
    const QString files = QStandardPaths::findExecutable("zirah-files");
    if (!files.isEmpty()) QProcess::startDetached(files, {QStringLiteral("--older-versions"), path});
}
