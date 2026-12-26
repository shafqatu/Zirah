#include "commands.h"
#include "boxfolder.h"
#include "language.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QProcess>

#include <algorithm>

namespace lockers
{
using namespace answers;

namespace
{
// Where Zirah's own commands are
// (in pictures, ZIRAH_LOCKERS_SAMPLE: the programs in own-bin beside the sample)
QString ownPath()
{
    const QString sample = qEnvironmentVariable("ZIRAH_LOCKERS_SAMPLE");
    return sample.isEmpty() ? QStringLiteral("/usr/local/bin:/usr/bin:/bin:/usr/games") : QFileInfo(sample).path() + QStringLiteral("/own-bin");
}

struct Known { const char *command, *what; };
// The well-known ones, in the order "Often used" shows them when nothing was used yet
const Known kKnown[] = {
    {"gcc", QT_TRANSLATE_NOOP("BoxCommandsPage", "Compiles C")},
    {"g++", QT_TRANSLATE_NOOP("BoxCommandsPage", "Compiles C++")},
    {"make", QT_TRANSLATE_NOOP("BoxCommandsPage", "Builds a project from its Makefile")},
    {"cmake", QT_TRANSLATE_NOOP("BoxCommandsPage", "Prepares a project for building")},
    {"ninja", QT_TRANSLATE_NOOP("BoxCommandsPage", "Builds a project, fast")},
    {"meson", QT_TRANSLATE_NOOP("BoxCommandsPage", "Prepares a project for building")},
    {"clang", QT_TRANSLATE_NOOP("BoxCommandsPage", "Compiles C")},
    {"clang++", QT_TRANSLATE_NOOP("BoxCommandsPage", "Compiles C++")},
    {"gdb", QT_TRANSLATE_NOOP("BoxCommandsPage", "Finds mistakes in a running program")},
    {"node", QT_TRANSLATE_NOOP("BoxCommandsPage", "Runs JavaScript")},
    {"npm", QT_TRANSLATE_NOOP("BoxCommandsPage", "Gets JavaScript packages")},
    {"python3", QT_TRANSLATE_NOOP("BoxCommandsPage", "Runs Python")},
    {"python", QT_TRANSLATE_NOOP("BoxCommandsPage", "Runs Python")},
    {"pip", QT_TRANSLATE_NOOP("BoxCommandsPage", "Gets Python packages")},
    {"pip3", QT_TRANSLATE_NOOP("BoxCommandsPage", "Gets Python packages")},
    {"git", QT_TRANSLATE_NOOP("BoxCommandsPage", "Keeps versions of a project")},
    {"cargo", QT_TRANSLATE_NOOP("BoxCommandsPage", "Builds Rust projects")},
    {"rustc", QT_TRANSLATE_NOOP("BoxCommandsPage", "Compiles Rust")},
    {"go", QT_TRANSLATE_NOOP("BoxCommandsPage", "Builds Go programs")},
    {"java", QT_TRANSLATE_NOOP("BoxCommandsPage", "Runs Java programs")},
    {"javac", QT_TRANSLATE_NOOP("BoxCommandsPage", "Compiles Java")},
    {"ruby", QT_TRANSLATE_NOOP("BoxCommandsPage", "Runs Ruby")},
    {"php", QT_TRANSLATE_NOOP("BoxCommandsPage", "Runs PHP")},
    {"perl", QT_TRANSLATE_NOOP("BoxCommandsPage", "Runs Perl")},
    {"pdflatex", QT_TRANSLATE_NOOP("BoxCommandsPage", "Makes PDFs from LaTeX")},
    {"yosys", QT_TRANSLATE_NOOP("BoxCommandsPage", "Turns Verilog into a circuit")},
    {"openocd", QT_TRANSLATE_NOOP("BoxCommandsPage", "Programs and debugs boards")},
    {"avr-gcc", QT_TRANSLATE_NOOP("BoxCommandsPage", "Compiles for small AVR chips")},
    {"arm-none-eabi-gcc", QT_TRANSLATE_NOOP("BoxCommandsPage", "Compiles for small ARM chips")},
    {"vim", QT_TRANSLATE_NOOP("BoxCommandsPage", "Edits text in the terminal")},
    {"emacs", QT_TRANSLATE_NOOP("BoxCommandsPage", "Edits text")},
    {"ffmpeg", QT_TRANSLATE_NOOP("BoxCommandsPage", "Converts video and sound")},
};
QString words(const char *text) { return QCoreApplication::translate("BoxCommandsPage", text); }
}   // namespace

BoxCommands *BoxCommands::instance()
{
    static BoxCommands *one = new BoxCommands(nullptr);
    QQmlEngine::setObjectOwnership(one, QQmlEngine::CppOwnership);
    return one;
}

BoxCommands::BoxCommands(QObject *parent)
    : QObject(parent), m_rows(new zirah::RowsModel({"key", "what", "note", "who"}, this))
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(150);
    connect(&m_soon, &QTimer::timeout, this, [this] { watch(); read(); });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_soon, qOverload<>(&QTimer::start));
    watch();
    read();
}

void BoxCommands::watch()
{
    for (QString dir : {QFileInfo(settingsFile()).path(), indexDir()}) {
        while (dir.size() > 1 && !QFileInfo::exists(dir)) dir = QFileInfo(dir).path();
        if (dir.startsWith(QDir::homePath()) && !m_watcher.directories().contains(dir)) m_watcher.addPath(dir);
    }
}

const Box *BoxCommands::box(const QString &name) const
{
    for (const Box &b : m_boxes)
        if (b.name == name) return &b;
    return nullptr;
}

void BoxCommands::read()
{
    m_boxes = readBoxes();
    m_zirah = readZirah();
    m_settings = Settings::read();
    m_byName.clear();
    for (int i = 0; i < m_boxes.size(); ++i) m_byName << i;
    std::sort(m_byName.begin(), m_byName.end(), [this](int a, int b) { return m_boxes.at(a).name.localeAwareCompare(m_boxes.at(b).name) < 0; });
    QSet<QString> every;
    m_boxList.clear();
    for (const int i : std::as_const(m_byName)) {
        const Box &b = m_boxes.at(i);
        for (auto it = b.commands.keyBegin(); it != b.commands.keyEnd(); ++it) every.insert(*it);
        m_boxList << QVariantMap{{"name", b.name}, {"system", b.system}, {"letter", b.letter}, {"hue", b.hue}, {"count", int(b.commands.size())}};
    }
    m_total = int(every.size());
    fillRows();
    fillFolders();
    emit changed();
}

void BoxCommands::refresh(const QString &box)
{
    if (!qEnvironmentVariable("ZIRAH_LOCKERS_SAMPLE").isEmpty()) { read(); return; }
    if (m_reading) { m_again = true; return; }
    m_reading = true;
    emit changed();
    auto *p = new QProcess(this);
    auto done = [this, p] {
        p->deleteLater();
        m_reading = false;
        read();
        if (m_clashWaits) { m_clashWaits = false; findClash(); }
        if (m_again) { m_again = false; refresh(); }
    };
    connect(p, &QProcess::finished, this, done);
    connect(p, &QProcess::errorOccurred, this, [done](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) done(); });
    p->start(kProgram, box.isEmpty() ? QStringList{"index"} : QStringList{"index", box});
}

// ------------------------------------------------------------ the table

QString BoxCommands::about(const QString &command) const
{
    for (const Known &k : kKnown)
        if (command == QLatin1String(k.command)) return words(k.what);
    for (const Box &b : m_boxes)
        if (const QString a = b.commands.value(command).about; !a.isEmpty()) return a;
    return {};
}

QVariantMap BoxCommands::row(const QString &command) const
{
    const bool own = !zirahProgram(command, ownPath()).isEmpty();
    const Answer a = decide(command, {}, m_settings, m_boxes, own);
    QVariantList who{QVariantMap{{"box", ""}, {"has", own}, {"on", a.who == Answer::Zirah},
                                 {"text", own ? m_zirah.commands.value(command).version : QString()}}};
    for (const int i : m_byName) {
        const Box &b = m_boxes.at(i);
        who << QVariantMap{{"box", b.name}, {"has", b.has(command)}, {"on", a.who == Answer::Box && a.box == b.name}, {"text", b.commands.value(command).version}};
    }
    QString note;
    if (a.who == Answer::Ask) {
        note = words(QT_TRANSLATE_NOOP("BoxCommandsPage", "asks next time"));
    } else if (a.who == Answer::Box && a.why == Answer::Chosen && !familyOf(command).isEmpty()) {
        // What it took along: the others of its family that nobody chose for themselves
        QStringList with;
        for (const Known &k : kKnown) {
            const QString c = QString::fromLatin1(k.command);
            if (c == command || familyOf(c) != familyOf(command) || m_settings.commands.contains(c)) continue;
            const Answer other = decide(c, {}, m_settings, m_boxes, !zirahProgram(c, ownPath()).isEmpty());
            if (other.who == Answer::Box && other.why == Answer::With && other.box == a.box && with.size() < 3) with << c;
        }
        if (!with.isEmpty()) note = words(QT_TRANSLATE_NOOP("BoxCommandsPage", "with %1")).arg(with.join(QStringLiteral(", ")));
    }
    return {{"key", command}, {"what", about(command)}, {"note", note}, {"who", who}};
}

void BoxCommands::fillRows()
{
    QStringList names;
    auto somewhere = [this](const QString &c) { return std::any_of(m_boxes.begin(), m_boxes.end(), [&c](const Box &b) { return b.has(c); }); };
    if (m_show == QLatin1String("often") && m_find.isEmpty()) {
        // Chosen, used in a folder, and well known, in that order
        names = m_settings.commands.keys();
        for (const Folder &f : std::as_const(m_settings.folders)) names << f.commands;
        for (const Known &k : kKnown) names << QString::fromLatin1(k.command);
        names.removeDuplicates();
        names.removeIf([&](const QString &c) { return zirahOnly(c) || !somewhere(c); });
        // (the known ones keep their order; gcc is first whatever was chosen first)
        std::stable_sort(names.begin(), names.end(), [](const QString &a, const QString &b) {
            auto place = [](const QString &c) {
                for (size_t i = 0; i < std::size(kKnown); ++i)
                    if (c == QLatin1String(kKnown[i].command)) return int(i);
                return 1000;
            };
            return place(a) < place(b);
        });
    } else {
        QHash<QString, int> count;
        for (const Box &b : std::as_const(m_boxes))
            for (auto it = b.commands.keyBegin(); it != b.commands.keyEnd(); ++it) ++count[*it];
        for (auto it = count.begin(); it != count.end(); ++it) {
            if (zirahOnly(it.key())) continue;
            if (!m_find.isEmpty() ? !it.key().contains(m_find, Qt::CaseInsensitive) : m_show == QLatin1String("two") && it.value() < 2) continue;
            names << it.key();
        }
        std::sort(names.begin(), names.end(), [this](const QString &a, const QString &b) {
            // While searching: the word itself, then those that start with it
            if (!m_find.isEmpty()) {
                const int x = a.compare(m_find, Qt::CaseInsensitive) == 0 ? 0 : a.startsWith(m_find, Qt::CaseInsensitive) ? 1 : 2;
                const int y = b.compare(m_find, Qt::CaseInsensitive) == 0 ? 0 : b.startsWith(m_find, Qt::CaseInsensitive) ? 1 : 2;
                if (x != y) return x < y;
            }
            return a.compare(b, Qt::CaseInsensitive) < 0 || (a.compare(b, Qt::CaseInsensitive) == 0 && a < b);
        });
    }
    QVariantList rows;
    rows.reserve(names.size());
    for (const QString &n : std::as_const(names)) rows << row(n);
    m_rows->setRows(rows);
    // The picture: the first that Zirah doesn't have and a box answers, best where two have it
    m_example = {};
    int best = -1;
    for (const Known &k : kKnown) {
        const QString c = QString::fromLatin1(k.command);
        if (!somewhere(c) || zirahOnly(c)) continue;
        const bool own = !zirahProgram(c, ownPath()).isEmpty();
        const Answer a = decide(c, {}, m_settings, m_boxes, own);
        const int having = int(std::count_if(m_boxes.begin(), m_boxes.end(), [&c](const Box &b) { return b.has(c); }));
        const int score = (own ? 0 : 4) + (having > 1 ? 2 : 0) + (a.who == Answer::Box ? 1 : 0);
        if (score > best) { best = score; m_example = row(c); }
    }
}

void BoxCommands::setShow(const QString &show)
{
    if (show == m_show) return;
    m_show = show;
    fillRows();
    emit showChanged();
}
void BoxCommands::setFind(const QString &textIn)
{
    const QString text = textIn.trimmed();
    if (text == m_find) return;
    m_find = text;
    fillRows();
    emit showChanged();
}

QVariantMap BoxCommands::one(const QString &command) const
{
    const QString own = zirahProgram(command, ownPath());
    const Answer a = decide(command, {}, m_settings, m_boxes, !own.isEmpty());
    auto parts = [](const QString &v) {
        QList<int> n;
        for (const QString &p : v.split('.')) n << p.toInt();
        return n;
    };
    QVariantList ways;
    if (!own.isEmpty()) ways << QVariantMap{{"box", ""}, {"name", "Zirah"}, {"version", m_zirah.commands.value(command).version}, {"on", a.who == Answer::Zirah}};
    const QList<int> ours = parts(m_zirah.commands.value(command).version);
    QList<int> best = ours;
    int newer = 0;
    for (const int i : m_byName) {
        const Box &b = m_boxes.at(i);
        if (!b.has(command)) continue;
        const QString version = b.commands.value(command).version;
        const QList<int> v = parts(version);
        const bool isNewer = !own.isEmpty() && !version.isEmpty() && ours < v;
        if (isNewer) { ++newer; best = std::max(best, v); }
        ways << QVariantMap{{"box", b.name}, {"name", b.name}, {"version", version}, {"on", a.who == Answer::Box && a.box == b.name}, {"newer", isNewer}};
    }
    if (newer > 1)
        for (QVariant &w : ways) {
            QVariantMap m = w.toMap();
            if (m.value("newer").toBool() && parts(m.value("version").toString()) == best) m["newest"] = true;
            w = m;
        }
    return {{"command", command}, {"zirah", !own.isEmpty()}, {"only", zirahOnly(command)}, {"asks", a.who == Answer::Ask}, {"ways", ways}};
}

void BoxCommands::choose(const QString &command, const QString &box)
{
    Settings::change([&](Settings &s) { s.choose(command, box); });
    m_settings = Settings::read();
    writeChanged(m_settings);
    read();
}

// ------------------------------------------------------------ folders

static QString whenUsed(qint64 at)
{
    const QDateTime t = QDateTime::fromSecsSinceEpoch(at);
    const QDate today = QDate::currentDate();
    if (t.date() == today) return QLocale().toString(t.time(), QStringLiteral("HH:mm"));
    if (t.date().daysTo(today) < 7) return QLocale().toString(t.date(), QStringLiteral("dddd"));
    return QLocale().toString(t.date(), QStringLiteral("d MMMM"));
}

void BoxCommands::fillFolders()
{
    QStringList paths = m_settings.folders.keys();
    std::stable_sort(paths.begin(), paths.end(), [this](const QString &a, const QString &b) {
        return m_settings.folders.value(a).lastUsed > m_settings.folders.value(b).lastUsed;
    });
    m_folders.clear();
    for (const QString &path : std::as_const(paths)) {
        const Folder f = m_settings.folders.value(path);
        QStringList text;
        if (!f.box.isEmpty()) text << tr("Every box command here, and in its folders");
        else if (!f.commands.isEmpty()) text << f.commands.mid(0, 3).join(QStringLiteral(", "));
        if (!f.sees.isEmpty()) {
            QStringList also;
            // (in one piece, read from the left, inside a sentence read from the right)
            for (const QString &s : f.sees) also << (zirah::language::rightToLeft() ? QStringLiteral(u"\u2066") + shown(s) + QStringLiteral(u"\u2069") : shown(s));
            text << tr("also sees %1").arg(also.join(QStringLiteral(", ")));
        }
        if (f.lastUsed) text << tr("last used %1").arg(whenUsed(f.lastUsed));
        if (!QFileInfo::exists(path)) text = {tr("It isn’t there any more")};
        const QString by = f.box.isEmpty() ? f.lastBox : f.box;
        const Box *b = box(by);
        const Tile t = b ? Tile{b->letter, b->hue} : tileFor(by);
        m_folders << QVariantMap{{"path", path}, {"shown", shown(path)}, {"name", QFileInfo(path).fileName()}, {"box", f.box}, {"last", by},
                                 {"letter", t.letter}, {"hue", t.hue}, {"text", text.join(QStringLiteral(" · "))}};
    }
}

void BoxCommands::setFolderBox(const QString &path, const QString &box)
{
    Settings::change([&](Settings &s) {
        if (!s.folders.contains(path)) return;
        Folder &f = s.folders[path];
        f.box = box;
        if (!box.isEmpty() && !f.told.contains(box)) f.told << box;
        if (box.isEmpty() && !f.lastUsed) f.lastUsed = QDateTime::currentSecsSinceEpoch();   // stays in the list
    });
    read();
}
void BoxCommands::forgetFolder(const QString &path)
{
    Settings::change([&](Settings &s) { s.folders.remove(path); });
    read();
}

// ------------------------------------------------------------ a box's page

QVariantMap BoxCommands::of(const QString &name) const
{
    QVariantMap out{{"count", 0}};
    if (const Box *b = box(name)) {
        out["count"] = int(b->commands.size());
        // The AI apps it has as commands (the box page shows the Calculator for AI tools then)
        QStringList ai;
        if (b->has(QStringLiteral("claude"))) ai << QStringLiteral("claude");
        if (b->has(QStringLiteral("codex"))) ai << QStringLiteral("codex");
        if (b->has(QStringLiteral("kiro")) || b->has(QStringLiteral("kiro-cli"))) ai << QStringLiteral("kiro");
        out["ai"] = ai;
    }
    QStringList chosen;
    for (auto it = m_settings.commands.begin(); it != m_settings.commands.end(); ++it)
        if (it.value().box == name) chosen << it.key();
    out["chosen"] = chosen;
    const QHash<QString, QString> now = BoxFolders::openNow(name);
    QVariantList folders;
    for (const QVariant &v : m_folders) {
        const QVariantMap f = v.toMap();
        const QString path = f.value("path").toString();
        if (f.value("box") != name && f.value("last") != name) continue;
        if (!QFileInfo(path).isDir()) continue;   // (the Folders tab says so, and forgets it)
        folders << QVariantMap{{"shown", f.value("shown")}, {"name", f.value("name")}, {"open", now.contains(path)}, {"now", now.value(path)}};
    }
    out["folders"] = folders;
    return out;
}

void BoxCommands::installing(const QString &name, const QString &package)
{
    m_clash = {};
    m_clashBox = name;
    m_clashPackage = package;
    m_clashBefore.clear();
    if (const Box *b = box(name)) m_clashBefore = b->commands.keys();
    emit changed();
}
void BoxCommands::installed(const QString &name)
{
    m_clashWaits = name == m_clashBox && !m_clashBefore.isEmpty();
    refresh(name);
}

// The new commands somebody else answers: the one named like the package, else the best known
void BoxCommands::findClash()
{
    const Box *b = box(m_clashBox);
    if (!b) return;
    const QSet<QString> before(m_clashBefore.begin(), m_clashBefore.end());
    QStringList others;
    for (auto it = b->commands.keyBegin(); it != b->commands.keyEnd(); ++it) {
        if (before.contains(*it) || zirahOnly(*it)) continue;
        const Answer a = decide(*it, {}, m_settings, m_boxes, !zirahProgram(*it, ownPath()).isEmpty());
        if (a.who == Answer::Ask || a.who == Answer::Zirah || (a.who == Answer::Box && a.box != m_clashBox)) others << *it;
    }
    if (others.isEmpty()) return;
    others.sort();
    QString c = others.contains(m_clashPackage) ? m_clashPackage : QString();
    for (const Known &k : kKnown)
        if (c.isEmpty() && others.contains(QLatin1String(k.command))) c = QString::fromLatin1(k.command);
    if (c.isEmpty()) return;   // only small helpers: the table has them
    const Answer a = decide(c, {}, m_settings, m_boxes, !zirahProgram(c, ownPath()).isEmpty());
    const Choice choice = m_settings.commands.value(c);
    m_clash = {{"command", c}, {"who", a.who == Answer::Box ? a.box : a.who == Answer::Zirah ? QStringLiteral("Zirah") : QString()},
               {"since", a.why == Answer::Chosen && choice.since ? whenUsed(choice.since) : QString()},
               {"today", choice.since && QDateTime::fromSecsSinceEpoch(choice.since).date() == QDate::currentDate()}};
    emit changed();
}
void BoxCommands::settleClash(const QString &box)
{
    const QString command = m_clash.value("command").toString();
    m_clash = {};
    if (!box.isEmpty() && !command.isEmpty()) choose(command, box);
    else emit changed();
}
}
