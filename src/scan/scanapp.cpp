#include "scanapp.h"
#include "askopener.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QRegularExpression>
#include <QStandardPaths>

namespace
{
QStringList s_startArgs;
QVariantMap s_testOptions;

QString settingsFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/zirah/scan.conf";
}

QString documents()
{
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QFileInfo(docs).isDir() ? docs : QDir::homePath();
}

// The value of --name=VALUE (or --name VALUE) in a start's arguments
QString option(const QStringList &args, const QString &name, bool *given = nullptr)
{
    const QString eq = QStringLiteral("--") + name + u'=';
    const QString bare = QStringLiteral("--") + name;
    for (int i = 0; i < args.size(); ++i) {
        if (args[i].startsWith(eq)) {
            if (given) *given = true;
            return args[i].mid(eq.size());
        }
        if (args[i] == bare && i + 1 < args.size()) {
            if (given) *given = true;
            return args[i + 1];
        }
    }
    if (given) *given = false;
    return {};
}
}

ScanApp::ScanApp(QObject *parent) : QObject(parent), m_settings(settingsFile(), QSettings::IniFormat) {}

ScanApp *ScanApp::instance()
{
    static ScanApp *app = [] {
        auto *a = new ScanApp(qApp);
        a->request(s_startArgs);
        return a;
    }();
    return app;
}

ScanApp *ScanApp::create(QQmlEngine *, QJSEngine *)
{
    ScanApp *app = instance();
    QJSEngine::setObjectOwnership(app, QJSEngine::CppOwnership);
    return app;
}

void ScanApp::setStart(const QStringList &args, const QVariantMap &testOptions)
{
    s_startArgs = args;
    s_testOptions = testOptions;
}

QVariantMap ScanApp::testOptions() const { return s_testOptions; }

QString ScanApp::folder() const
{
    const QString f = m_settings.value("save/folder").toString();
    return QFileInfo(f).isDir() ? f : documents();
}

void ScanApp::setFolder(const QString &folder)
{
    if (!QFileInfo(folder).isDir() || folder == this->folder()) return;
    m_settings.setValue("save/folder", folder);
    emit settingsChanged();
}

QString ScanApp::saveAs() const { return m_settings.value("save/as").toString() == QLatin1String("pictures") ? QStringLiteral("pictures") : QStringLiteral("pdf"); }
void ScanApp::setSaveAs(const QString &kind)
{
    if (kind == saveAs() || (kind != QLatin1String("pdf") && kind != QLatin1String("pictures"))) return;
    m_settings.setValue("save/as", kind);
    emit settingsChanged();
}

QString ScanApp::pictureType() const { return m_settings.value("save/pictures").toString() == QLatin1String("png") ? QStringLiteral("png") : QStringLiteral("jpeg"); }
void ScanApp::setPictureType(const QString &type)
{
    if (type == pictureType() || (type != QLatin1String("png") && type != QLatin1String("jpeg"))) return;
    m_settings.setValue("save/pictures", type);
    emit settingsChanged();
}

QString ScanApp::lastFolder() const
{
    const QString f = m_settings.value("files/lastFolder").toString();
    return QFileInfo(f).isDir() ? f : folder();
}

void ScanApp::setLastFolder(const QString &folder)
{
    if (!QFileInfo(folder).isDir() || folder == lastFolder()) return;
    m_settings.setValue("files/lastFolder", folder);
    emit settingsChanged();
}

QVariantList ScanApp::places() const
{
    QVariantList out;
    auto add = [&](QStandardPaths::StandardLocation where) {
        const QString path = QStandardPaths::writableLocation(where);
        if (QFileInfo(path).isDir() && path != QDir::homePath()) out << QVariantMap{{"path", path}, {"label", folderLabel(path)}};
    };
    add(QStandardPaths::DocumentsLocation);
    add(QStandardPaths::PicturesLocation);
    add(QStandardPaths::DesktopLocation);
    out << QVariantMap{{"path", QDir::homePath()}, {"label", folderLabel(QDir::homePath())}};
    return out;
}

void ScanApp::request(const QStringList &args)
{
    bool given = false;
    const QString hint = option(args, QStringLiteral("device"), &given);
    if (given && hint != m_deviceHint) {
        m_deviceHint = hint;
        emit deviceHintChanged();
    }
    const QString token = option(args, QStringLiteral("for"), &given);
    // zirah-open checked these already; checked again, as anything a start is given
    static const QRegularExpression tokenForm(QStringLiteral("^[A-Za-z0-9]{16,64}$"));
    if (given && tokenForm.match(token).hasMatch()) {
        const int pages = option(args, QStringLiteral("pages")).toInt();
        const int page = option(args, QStringLiteral("page")).toInt();
        QString title = option(args, QStringLiteral("title")).simplified().left(300);
        if (pages >= 1 && page >= 1 && page <= pages) {
            m_forReader = {{"token", token}, {"title", title.isEmpty() ? tr("the PDF") : title}, {"pages", pages}, {"page", page},
                           {"signed", option(args, QStringLiteral("signed")) == QLatin1String("1")}};
            emit forReaderChanged();
        }
    }
    emit raiseRequested();
}

void ScanApp::forgetReader()
{
    if (m_forReader.isEmpty()) return;
    m_forReader.clear();
    emit forReaderChanged();
}

void ScanApp::testReader()
{
    if (s_testOptions.isEmpty()) return;
    request({QStringLiteral("--for=TestToken0123456789"), QStringLiteral("--pages=6"), QStringLiteral("--page=3"), QStringLiteral("--signed=0"),
             QStringLiteral("--title=Lease agreement.pdf")});
}

QString ScanApp::displayPath(const QString &path) const
{
    const QString home = QDir::homePath();
    if (path == home) return QStringLiteral("~");
    if (path.startsWith(home + "/")) return "~" + path.mid(home.size());
    return path;
}

QString ScanApp::folderLabel(const QString &path) const
{
    const QString clean = QDir::cleanPath(path);
    if (clean == QDir::homePath()) return tr("Home");
    const QList<QPair<QStandardPaths::StandardLocation, QString>> known{
        {QStandardPaths::DocumentsLocation, tr("Documents")},
        {QStandardPaths::PicturesLocation, tr("Pictures")},
        {QStandardPaths::DesktopLocation, tr("Desktop")},
        {QStandardPaths::DownloadLocation, tr("Downloads")}};
    for (const auto &[where, name] : known)
        if (clean == QDir::cleanPath(QStandardPaths::writableLocation(where))) return name;
    return QFileInfo(clean).fileName();
}

QString ScanApp::folderOf(const QString &path) const { return QFileInfo(path).path(); }
QString ScanApp::fileName(const QString &path) const { return QFileInfo(path).fileName(); }
QString ScanApp::baseName(const QString &path) const { return QFileInfo(path).completeBaseName(); }
QString ScanApp::join(const QString &folder, const QString &name) const { return QDir(folder).filePath(name); }
bool ScanApp::exists(const QString &path) const { return QFileInfo::exists(path); }

QString ScanApp::suggestedName(const QString &folder) const
{
    const QDir dir(folder);
    const QString stamp = tr("Scan %1").arg(QLocale().toString(QDateTime::currentDateTime(), QStringLiteral("d MMM yyyy HH.mm")));
    for (int n = 1;; ++n) {
        const QString name = n == 1 ? stamp : QStringLiteral("%1 (%2)").arg(stamp).arg(n);
        if (!dir.exists(name) && !dir.exists(name + QStringLiteral(".pdf"))) return name;
    }
}

QString ScanApp::sizeText(qint64 bytes) const { return QLocale().formattedDataSize(qMax<qint64>(0, bytes), 1, QLocale::DataSizeSIFormat); }

void ScanApp::showInFiles(const QString &path) const
{
    const QFileInfo info(path);
    if (info.isDir()) zirah::askOpener({QStringLiteral("folder"), info.absoluteFilePath()});
    else zirah::askOpener({QStringLiteral("folder"), info.absolutePath(), info.fileName()});   // selected in its folder
}

QString ScanApp::openInReader(const QString &path) const
{
    return zirah::askOpener({QStringLiteral("with"), QStringLiteral("org.zirah.Reader"), QFileInfo(path).absoluteFilePath()});
}

QString ScanApp::openFile(const QString &path) const { return zirah::askOpener({QStringLiteral("file"), QFileInfo(path).absoluteFilePath()}); }

QString ScanApp::handBack(const QString &madePdf, const QString &where, int page)
{
    if (m_forReader.isEmpty()) return tr("Zirah Reader didn't ask for these pages.");
    const QString run = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (run.isEmpty()) return tr("The pages can't be handed to Zirah Reader here.");
    const QString dir = run + QStringLiteral("/zirah-scan-out");
    QDir().mkpath(dir);
    QFile::setPermissions(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    // Pages handed over earlier that Reader has long taken in
    for (const QFileInfo &old : QDir(dir).entryInfoList(QDir::Files))
        if (old.lastModified().secsTo(QDateTime::currentDateTime()) > 3600) QFile::remove(old.filePath());
    const QString token = m_forReader.value("token").toString();
    const QString out = dir + QStringLiteral("/scan-%1-%2.pdf").arg(token.left(12)).arg(QDateTime::currentMSecsSinceEpoch());
    if (!QFile::copy(madePdf, out)) return tr("The pages couldn't be handed to Zirah Reader.");
    QFile::setPermissions(out, QFile::ReadOwner | QFile::WriteOwner);
    const QString why = zirah::askOpener({QStringLiteral("scanned"), out, token, where, QString::number(page)});
    if (!why.isEmpty()) QFile::remove(out);
    return why;
}
