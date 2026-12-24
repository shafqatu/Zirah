#include "askapp.h"
#include "filereader.h"
#include "kinds.h"
#include "fitting.h"
#include "opener.h"
#include "printservice.h"
#include "professorchat.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QTimer>
#include <QJsonObject>
#include <QPdfWriter>
#include <QSaveFile>
#include <QTextDocument>
#include <pwd.h>
#include <unistd.h>
#include <QJsonDocument>
#include <QDBusPendingReply>
#include <QDBusPendingCallWatcher>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJSEngine>
#include <QLocale>
#include <QMimeDatabase>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QUrl>

namespace {
// Kinds of text people hand over by name, besides what the MIME database calls text
const QStringList kTextSuffixes{
    "txt", "text", "md", "markdown", "rst", "org", "adoc", "tex", "log", "csv", "tsv", "json", "jsonl", "xml", "yaml", "yml", "toml",
    "ini", "conf", "cfg", "env", "properties", "sh", "bash", "zsh", "fish", "py", "js", "mjs", "ts", "tsx", "jsx", "c", "h", "cc",
    "cpp", "cxx", "hpp", "rs", "go", "java", "kt", "swift", "rb", "php", "pl", "lua", "r", "sql", "html", "htm", "css", "scss",
    "qml", "cmake", "mk", "diff", "patch", "srt", "vtt", "desktop", "service"};
const QStringList kTextTypes{"application/json", "application/xml", "application/x-yaml", "application/toml", "application/x-shellscript",
                             "application/javascript", "application/x-desktop", "application/sql", "application/x-subrip"};

QString pathOf(const QString &pathOrUrl)
{
    if (pathOrUrl.startsWith(QLatin1String("file:"))) return QUrl(pathOrUrl).toLocalFile();
    return pathOrUrl;
}

// Where a file is, in the words Files uses: "Documents", "home", or the folder's path
QString folderWords(const QFileInfo &fi)
{
    const QString home = QDir::homePath();
    const QString dir = fi.absolutePath();
    if (dir == home) return QObject::tr("home");
    if (dir.startsWith(home + u'/')) return dir.mid(home.size() + 1);
    return dir;
}

// Text: what the MIME database calls text, or a suffix people use for text
bool looksLikeText(const QFileInfo &fi)
{
    static const QMimeDatabase db;
    const QMimeType t = db.mimeTypeForFile(fi);
    if (t.inherits(QStringLiteral("text/plain"))) return true;
    for (const QString &k : kTextTypes)
        if (t.inherits(k)) return true;
    return kTextSuffixes.contains(fi.suffix().toLower());
}

// Cut text to `room` characters, at the end of a line when one is near
QString cutTo(const QString &text, int room, bool *cut)
{
    *cut = text.size() > room;
    if (!*cut) return text;
    const int nl = text.lastIndexOf(u'\n', room);
    return text.left(nl > room * 4 / 5 ? nl : room);
}

QString shellCall(const QString &method, const QVariantList &args)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface()->isServiceRegistered(QStringLiteral("org.zirah.Shell")))
        return QObject::tr("The Zirah desktop isn’t running here, so the setting can’t change now. Control Panel has it too.");
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"),
                                                    QStringLiteral("org.zirah.Shell"), method);
    m.setArguments(args);
    const QDBusMessage r = bus.call(m, QDBus::Block, 4000);
    if (r.type() == QDBusMessage::ErrorMessage) return QObject::tr("The desktop didn’t take the change: %1").arg(r.errorMessage());
    // Some of the shell's setters answer with why not ("" when done)
    if (!r.arguments().isEmpty() && r.arguments().first().typeId() == QMetaType::QString) return r.arguments().first().toString();
    return {};
}
}   // namespace

AskApp::AskApp(QObject *parent) : QObject(parent)
{
    m_reader = new FileReader(this);
    connect(m_reader, &FileReader::fileDone, this, &AskApp::fileRead);
    connect(m_reader, &FileReader::finished, this, &AskApp::filesRead);
}

QString AskApp::firstName() const
{
    if (!m_demo.isEmpty()) return QStringLiteral("Sam");
    // The account's full name (as the sign-in screen shows it), its first word
    const struct passwd *pw = getpwuid(getuid());
    if (!pw || !pw->pw_gecos) return {};
    const QString full = QString::fromLocal8Bit(pw->pw_gecos).section(QLatin1Char(','), 0, 0).simplified();
    return full.section(QLatin1Char(' '), 0, 0).left(40);
}

QVariantMap AskApp::lookFile(const QString &pathOrUrl) const
{
    QVariantMap out = FileReader::look(pathOrUrl);
    out.insert(QStringLiteral("folderWords"), folderWords(QFileInfo(out.value(QStringLiteral("path")).toString())));
    return out;
}

QString AskApp::readFiles(const QStringList &pathsOrUrls) { return m_reader->read(pathsOrUrls); }
void AskApp::cancelFiles(const QString &job) { m_reader->cancel(job); }

QVariantList AskApp::fitFiles(const QVariantList &files, const QString &question, int room) const
{
    QList<fitting::File> list;
    for (const QVariant &v : files) {
        const QVariantMap m = v.toMap();
        list.append({m.value(QStringLiteral("name")).toString(), m.value(QStringLiteral("parts")).toStringList(), m.value(QStringLiteral("partWord")).toString()});
    }
    QVariantList out;
    for (const fitting::Fit &f : fitting::fit(list, question, room))
        out.append(QVariantMap{{"how", f.how}, {"text", f.text}, {"chars", f.chars}, {"total", f.total}});
    return out;
}

QVariantList AskApp::saveFolders() const
{
    QVariantList out;
    const auto add = [&out](const QString &id, const QString &label, QStandardPaths::StandardLocation where) {
        const QString path = QStandardPaths::writableLocation(where);
        if (!path.isEmpty() && path != QDir::homePath() && QFileInfo(path).isDir()) out.append(QVariantMap{{"id", id}, {"label", label}, {"path", path}});
    };
    add(QStringLiteral("documents"), tr("Documents"), QStandardPaths::DocumentsLocation);
    add(QStringLiteral("desktop"), tr("Desktop"), QStandardPaths::DesktopLocation);
    add(QStringLiteral("downloads"), tr("Downloads"), QStandardPaths::DownloadLocation);
    if (out.isEmpty()) out.append(QVariantMap{{"id", QStringLiteral("home")}, {"label", tr("Home")}, {"path", QDir::homePath()}});
    return out;
}

QString AskApp::fileName(const QString &title) const
{
    static const QRegularExpression bad(QStringLiteral("[/\\\\:*?\"<>|\\x00-\\x1f]+"));
    QString name = title.simplified();
    name.replace(bad, QStringLiteral(" "));
    name = name.simplified().left(60).trimmed();
    while (name.startsWith(u'.')) name.remove(0, 1);
    return name.isEmpty() ? tr("Professor’s answer") : name;
}

QString AskApp::writeText(const QString &folder, const QString &name, const QString &text) const
{
    const QFileInfo dir(folder);
    if (!dir.isDir() || !dir.isWritable()) return {};
    // Only in the person's own folders
    if (!dir.canonicalFilePath().startsWith(QFileInfo(QDir::homePath()).canonicalFilePath())) return {};
    // An ending of its own only when it's one of these ("Mr. Smith" is a name, not ".Smith")
    const QString whole = fileName(name);
    const QString suffix = QFileInfo(whole).suffix().toLower();
    const bool ended = QStringList{QStringLiteral("md"), QStringLiteral("txt"), QStringLiteral("markdown")}.contains(suffix);
    const QString base = ended ? whole.left(whole.size() - suffix.size() - 1) : whole;
    const QString ext = ended ? suffix : QStringLiteral("md");
    QString to = dir.canonicalFilePath() + QLatin1Char('/') + base + QLatin1Char('.') + ext;
    for (int i = 2; QFileInfo::exists(to); ++i) to = dir.canonicalFilePath() + QLatin1Char('/') + QStringLiteral("%1 %2.%3").arg(base).arg(i).arg(ext);
    QSaveFile f(to);
    if (!f.open(QIODevice::WriteOnly)) return {};
    QByteArray bytes = text.toUtf8();
    if (!bytes.endsWith('\n')) bytes += '\n';
    f.write(bytes);
    return f.commit() ? to : QString();
}

QString AskApp::openInNotes(const QString &name, const QString &text) const
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') + tr("Professor");
    if (!QDir().mkpath(dir)) return {};
    QString n = fileName(name);
    if (!n.endsWith(QLatin1String(".md"))) n += QStringLiteral(".md");
    const QString path = writeText(dir, n, text);
    if (path.isEmpty()) return {};
    return zirah::launchApp(QStringLiteral("org.zirah.Notes"), {path}) ? path : QString();
}

QString AskApp::printPdf(const QString &markdown, const QString &title, const QVariantMap &options) const
{
    const QString path = PrintService::newWorkFile();
    if (path.isEmpty()) return {};
    QTextDocument doc;
    QFont font = QGuiApplication::font();
    font.setPointSizeF(11);
    doc.setDefaultFont(font);
    // Links and pictures in the answer never load anything: Markdown's words and tables only
    doc.setMarkdown((title.isEmpty() ? QString() : QStringLiteral("# ") + title + QStringLiteral("\n\n")) + markdown,
                    QTextDocument::MarkdownDialectGitHub);
    QPdfWriter writer(path);
    writer.setTitle(title);
    writer.setCreator(QStringLiteral("Ask Professor"));
    writer.setResolution(300);
    writer.setPageLayout(PrintService::pageLayout(options, 18));
    doc.print(&writer);
    return QFileInfo(path).size() > 0 ? path : QString();
}

AskApp *AskApp::instance()
{
    static AskApp *app = new AskApp;
    return app;
}

AskApp *AskApp::create(QQmlEngine *, QJSEngine *)
{
    AskApp *app = instance();
    QJSEngine::setObjectOwnership(app, QJSEngine::CppOwnership);
    return app;
}

void AskApp::setFromApp(const QString &name)
{
    const QString n = name.simplified().left(60);
    if (n == m_fromApp) return;
    m_fromApp = n;
    emit fromAppChanged();
}

QVariantMap AskApp::peekFile(const QString &pathOrUrl) const
{
    const QFileInfo fi(pathOf(pathOrUrl));
    QVariantMap out{{"name", fi.fileName()}, {"bytes", double(fi.size())}, {"folder", folderWords(fi)}, {"why", QString()}};
    if (fi.isDir()) out.insert("why", tr("%1 is a folder. Ask Professor takes one text file at a time.").arg(fi.fileName()));
    else if (!fi.isFile() || !fi.isReadable()) out.insert("why", tr("%1 can’t be read.").arg(fi.fileName()));
    else if (fi.size() > kFileLimit) out.insert("why", tr("%1 is %2. Ask Professor takes text files up to 1 MB.").arg(fi.fileName(), bytes(fi.size())));
    else if (!looksLikeText(fi))
        out.insert("why", tr("%1 isn’t a text file. Ask Professor reads text, Markdown and code; for a PDF or a picture, copy the words you need and paste them here.")
                              .arg(fi.fileName()));
    return out;
}

QVariantMap AskApp::readFile(const QString &pathOrUrl, int room) const
{
    const QString path = pathOf(pathOrUrl);
    QVariantMap out = peekFile(path);
    const QFileInfo fi(path);
    out.insert("ok", false);
    out.insert("kind", QStringLiteral("file"));
    out.insert("label", fi.fileName());
    if (!out.value("why").toString().isEmpty()) return out;
    if (room <= 0) {
        out.insert("why", tr("There’s no room for more: the assistant can read about %1 characters at once. Take something back first.")
                              .arg(QLocale().toString(kHandLimit)));
        return out;
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        out.insert("why", tr("%1 can’t be read.").arg(fi.fileName()));
        return out;
    }
    const QByteArray data = f.read(kFileLimit + 1);
    if (data.size() > kFileLimit) {
        out.insert("why", tr("%1 is bigger than 1 MB.").arg(fi.fileName()));
        return out;
    }
    if (data.contains('\0')) {
        out.insert("why", tr("%1 isn’t plain text inside, though its name says so.").arg(fi.fileName()));
        return out;
    }
    QStringDecoder utf8(QStringDecoder::Utf8);
    QString text = utf8(data);
    if (utf8.hasError()) text = QString::fromLatin1(data);   // older text files
    if (text.trimmed().isEmpty()) {
        out.insert("why", tr("%1 is empty.").arg(fi.fileName()));
        return out;
    }
    bool cut = false;
    text = cutTo(text, room, &cut);
    out.insert("ok", true);
    out.insert("text", text);
    out.insert("size", int(text.size()));
    out.insert("cut", cut);
    return out;
}

QVariantMap AskApp::selection(int room) const
{
    QClipboard *cb = QGuiApplication::clipboard();
    QString text, from;
    if (cb->supportsSelection()) {
        text = cb->text(QClipboard::Selection);
        from = QStringLiteral("selection");
    }
    if (text.trimmed().isEmpty()) {
        text = cb->text(QClipboard::Clipboard);
        from = QStringLiteral("clipboard");
    }
    text = text.trimmed();
    QVariantMap out{{"ok", false}, {"kind", QStringLiteral("text")}, {"from", from}};
    if (text.isEmpty()) {
        out.insert("why", tr("Nothing is selected, and nothing was copied. Select some text first, then press Super+Shift+Space."));
        return out;
    }
    bool cut = false;
    text = cutTo(text, qMax(0, room), &cut);
    out.insert("ok", !text.isEmpty());
    out.insert("text", text);
    out.insert("size", int(text.size()));
    out.insert("cut", cut);
    out.insert("label", from == QLatin1String("selection") ? (m_fromApp.isEmpty() ? tr("Selected text") : tr("Selected in %1").arg(m_fromApp))
                                                           : tr("Copied text"));
    return out;
}

QVariantList AskApp::findFiles(const QString &kind) const
{
    const bool models = kind == QLatin1String("model");
    // What the professor can read, by its ending (quick: no file is opened)
    auto wanted = [models](const QFileInfo &fi) {
        if (models) return fi.suffix().compare(QLatin1String("gguf"), Qt::CaseInsensitive) == 0 && fi.size() > 1024 * 1024;
        if (fi.size() <= 0 || fi.size() > kFileLimit) return false;
        const kinds::Kind k = kinds::of(fi.fileName());
        const QString reader = QString::fromLatin1(k.reader);
        if (reader.isEmpty()) return looksLikeText(fi);
        return reader != QLatin1String("music") && QString::fromLatin1(k.group) != QLatin1String("video");
    };
    QList<QFileInfo> found;
    QStringList roots{QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
                      QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
                      QStandardPaths::writableLocation(QStandardPaths::DesktopLocation)};
    // Models are often kept in a folder of their own in the home folder (models, llm…)
    if (models)
        for (const QString &d : {QStringLiteral("models"), QStringLiteral("Models"), QStringLiteral("llm"), QStringLiteral("LLM"), QStringLiteral("gguf")})
            roots << QDir::home().filePath(d);
    QSet<QString> seen;
    for (const QString &root : roots) {
        if (root.isEmpty() || root == QDir::homePath() || seen.contains(root)) continue;
        seen.insert(root);
        QStringList dirs{root};
        for (const QFileInfo &d : QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) dirs << d.filePath();
        for (const QString &dir : std::as_const(dirs))
            for (const QFileInfo &fi : QDir(dir).entryInfoList(QDir::Files | QDir::NoSymLinks))
                if (wanted(fi)) found << fi;
    }
    std::sort(found.begin(), found.end(), [](const QFileInfo &a, const QFileInfo &b) { return a.lastModified() > b.lastModified(); });
    QVariantList out;
    for (const QFileInfo &fi : std::as_const(found)) {
        if (out.size() >= 40) break;
        out << QVariantMap{{"path", fi.absoluteFilePath()}, {"name", fi.fileName()}, {"folder", folderWords(fi)},
                           {"bytes", double(fi.size())}, {"when", fi.lastModified().toSecsSinceEpoch()}};
    }
    return out;
}

bool AskApp::openPage(const QString &id) const
{
    static const QRegularExpression ok(QStringLiteral("^[a-z][a-z0-9-]{0,30}$"));
    if (!ok.match(id).hasMatch()) return false;
    return zirah::launchApp(QStringLiteral("org.zirah.ControlPanel"), {QStringLiteral("--page"), id});
}

bool AskApp::openApp(const QString &id) const
{
    if (id.isEmpty() || id.contains(u'/')) return false;
    return zirah::launchApp(id);
}

// ---- the professor's pictures -----------------------------------------------------------------

namespace {
// Only pictures the AI client kept for this person (src/common/aiclient.cpp)
QString keptPicture(const QString &url)
{
    const QString path = QUrl(url).isLocalFile() ? QUrl(url).toLocalFile() : url;
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/zirah-pictures/");
    const QFileInfo fi(path);
    if (!fi.isFile() || fi.isSymLink() || !fi.canonicalFilePath().startsWith(QFileInfo(dir).canonicalFilePath() + QLatin1Char('/'))) return {};
    return fi.canonicalFilePath();
}
}

QString AskApp::savePicture(const QString &url, const QString &subject) const
{
    const QString from = keptPicture(url);
    if (from.isEmpty()) return {};
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + QStringLiteral("/") + tr("Professor");
    if (!QDir().mkpath(dir)) return {};
    // A name from what was asked: "draw a black hole" → "Black hole"
    static const QRegularExpression ask(QStringLiteral("^\\W*(?:(?:please|can you|could you|would you)\\s+)?(?:draw|paint|sketch|illustrate|show me|make|create)?"
                                                       "\\s*(?:me\\s+)?(?:a|an|the|some)?\\s*(?:picture|image|drawing|illustration|painting|sketch)?\\s*(?:of\\s+)?(?:a|an|the)?\\s*"),
                                        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression bad(QStringLiteral("[/\\\\:*?\"<>|\\x00-\\x1f]+"));
    QString name = subject.simplified();
    name.remove(ask);
    name.replace(bad, QStringLiteral(" "));
    name = name.simplified().left(48).trimmed();
    while (name.endsWith(u'.') || name.endsWith(u'?') || name.endsWith(u'!')) name.chop(1);
    if (name.isEmpty()) name = tr("Professor’s picture");
    name[0] = name.at(0).toUpper();
    QString to = dir + QLatin1Char('/') + name + QStringLiteral(".png");
    for (int n = 2; QFileInfo::exists(to); ++n) to = dir + QLatin1Char('/') + QStringLiteral("%1 %2.png").arg(name).arg(n);
    return QFile::copy(from, to) ? to : QString();
}

bool AskApp::openInPaint(const QString &path) const
{
    if (!QFileInfo(path).isFile()) return false;
    return zirah::launchApp(QStringLiteral("org.zirah.Paint"), {path});
}

bool AskApp::copyPicture(const QString &url) const
{
    const QString path = keptPicture(url);
    const QImage img(path);
    if (img.isNull()) return false;
    QGuiApplication::clipboard()->setImage(img);
    return true;
}

void AskApp::showInFiles(const QString &path) const
{
    if (QFileInfo(path).isFile()) zirah::launchApp(QStringLiteral("org.zirah.Files"), {QFileInfo(path).absolutePath()});
}

bool AskApp::openInCalculator(const QStringList &sums) const
{
    // They came from the AI's answer: short plain lines only, never anything
    // that reaches outside a sum (the Calculator filters them again)
    static const QRegularExpression outside(QStringLiteral(R"(\b(command|plot|save|load|export|register|stack|title|message|warning|error|csv)\b|["'`$\\])"),
                                            QRegularExpression::CaseInsensitiveOption);
    QStringList lines;
    for (const QString &sum : sums) {
        const QString s = sum.simplified();
        if (s.isEmpty() || s.size() > 300 || outside.match(s).hasMatch()) continue;
        lines << s;
        if (lines.size() >= 24) break;
    }
    if (lines.isEmpty()) return false;
    return zirah::launchApp(QStringLiteral("org.zirah.Calculator"), QStringList{QStringLiteral("--advanced"), QStringLiteral("--add"), QStringLiteral("--")} + lines);
}

QString AskApp::professorDo(const QVariantMap &action)
{
    const QString ticket = QStringLiteral("do%1").arg(m_next++);
    QDBusConnection bus = QDBusConnection::sessionBus();
    auto fail = [this, ticket](const QString &why) {
        QTimer::singleShot(0, this, [this, ticket, why] { emit professorDone(ticket, {{"ok", false}, {"why", why}}); });
    };
    if (!bus.isConnected() || !bus.interface()->isServiceRegistered(QStringLiteral("org.zirah.Shell"))) {
        fail(tr("The Zirah desktop isn’t running here, so the professor can’t do it now."));
        return ticket;
    }
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"),
                                                    QStringLiteral("org.zirah.Shell"), QStringLiteral("ProfessorDo"));
    m.setArguments({QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(action)).toJson(QJsonDocument::Compact))});
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(m, 20 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, ticket](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        QDBusPendingReply<QString> r = *w;
        if (r.isError()) { emit professorDone(ticket, {{"ok", false}, {"why", tr("The desktop didn’t do it: %1").arg(r.error().message())}}); return; }
        emit professorDone(ticket, QJsonDocument::fromJson(r.value().toUtf8()).object().toVariantMap());
    });
    return ticket;
}

QVariantMap AskApp::conversation() const { return professorchat::load(); }
void AskApp::saveConversation(const QVariantMap &c) const { professorchat::save(c); }

void AskApp::openHelp(const QString &page) const
{
    const QString why = shellCall(QStringLiteral("OpenHelp"), {page});
    if (!why.isEmpty()) zirah::launchApp(QStringLiteral("org.zirah.Help"));
}

void AskApp::showMe(const QString &page) const { shellCall(QStringLiteral("ShowMe"), {page, 0}); }

QString AskApp::chars(int n) const
{
    return n == 1 ? tr("1 character") : tr("%1 characters").arg(QLocale().toString(n));
}

QString AskApp::bytes(double n) const
{
    if (n >= 1e6) return QStringLiteral("%1 MB").arg(QString::number(n / 1e6, 'f', 1));
    if (n >= 1e3) return QStringLiteral("%1 KB").arg(qMax(1, qRound(n / 1e3)));
    return n == 1 ? tr("1 byte") : tr("%1 bytes").arg(qRound(n));
}

void AskApp::handle(const QStringList &args)
{
    QVariantMap what{{"question", QString()}, {"selection", false}, {"history", false}, {"stop", false}, {"carryOn", false}, {"addModel", false}};
    QStringList words;
    bool rest = false;
    for (int i = 0; i < args.size(); ++i) {
        const QString &a = args.at(i);
        if (rest) { words << a; continue; }
        if (a == QLatin1String("--")) rest = true;
        else if (a == QLatin1String("--selection")) what.insert("selection", true);
        else if (a == QLatin1String("--history")) what.insert("history", true);
        else if (a == QLatin1String("--stop")) what.insert("stop", true);
        else if (a == QLatin1String("--carry-on")) what.insert("carryOn", true);
        else if (a == QLatin1String("--add-model")) what.insert("addModel", true);
        else if (a == QLatin1String("--from") && i + 1 < args.size()) setFromApp(args.at(++i));
        else words << a;
    }
    what.insert("question", words.join(u' ').trimmed());
    emit request(what);
}
