// zirah-migrate: a small step at log-in, before the shell starts
// (/etc/zirah/wayfire.ini runs it), that moves a person's things to new
// names after an update renamed them. It runs once per change and leaves a
// stamp in ~/.local/state/zirah/migrated.json.
//
// 0.21: Zirah PDF became Zirah Reader (docs/design.md, "Zirah Reader").
//   ~/.config/zirah/pdf.conf               → reader.conf (zoom, panels, last folder)
//   ~/.local/share/zirah/pdf/              → reader/ (saved signatures)
//   mimeapps.list: org.zirah.PDF.desktop   → org.zirah.Reader.desktop ("Open with" choices)
//   shell.json "pinned": org.zirah.PDF     → org.zirah.Reader (the dock pin)
// Moves, never copy-then-delete. When both the old and the new exist, the
// newer wins and the older is kept beside it as "….before-reader". What came
// over is noted in reader.conf for Zirah Reader's welcome card.
//
// Why not Zirah Reader itself: it runs sealed, and its walls don't show it
// mimeapps.list or the shell's settings. This step runs unsealed, as the
// person, for a moment, and touches nothing but the files named above.
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTextStream>

namespace
{
QTextStream &out()
{
    static QTextStream s(stdout);
    return s;
}

QString config() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation); }
QString data() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation); }
QString state()
{
    const QString env = qEnvironmentVariable("XDG_STATE_HOME");
    return env.startsWith(u'/') ? env : QDir::homePath() + QStringLiteral("/.local/state");
}

// Move `from` to `to`. Both there: the newer is kept under `to`, the older beside it as "….before-reader".
bool moveNewerWins(const QString &from, const QString &to)
{
    const QFileInfo a(from), b(to);
    if (!a.exists()) return false;
    QDir().mkpath(b.absolutePath());
    if (!b.exists()) return QFile::rename(from, to);
    const QString kept = to + QStringLiteral(".before-reader");
    if (QFileInfo::exists(kept)) return false;   // done before, half way: leave it be
    if (a.lastModified() > b.lastModified()) return QFile::rename(to, kept) && QFile::rename(from, to);
    return QFile::rename(from, from + QStringLiteral(".before-reader"));
}

// ~/.config/zirah/pdf.conf → reader.conf
bool moveSettings()
{
    const QString from = config() + QStringLiteral("/zirah/pdf.conf"), to = config() + QStringLiteral("/zirah/reader.conf");
    const bool moved = moveNewerWins(from, to);
    if (moved) out() << "settings: pdf.conf → reader.conf\n";
    return moved;
}

// ~/.local/share/zirah/pdf/ → reader/ (signatures), entry by entry when both are there
int moveSignatures()
{
    const QString from = data() + QStringLiteral("/zirah/pdf"), to = data() + QStringLiteral("/zirah/reader");
    if (!QFileInfo(from).isDir()) return 0;
    int n = int(QDir(from + QStringLiteral("/signatures")).entryList(QDir::Files).size());
    if (!QFileInfo::exists(to)) {
        if (!QFile::rename(from, to)) return 0;
        out() << "signatures: " << n << " moved\n";
        return n;
    }
    n = 0;
    QDir().mkpath(to + QStringLiteral("/signatures"));
    for (const QFileInfo &f : QDir(from + QStringLiteral("/signatures")).entryInfoList(QDir::Files)) {
        QString target = to + QStringLiteral("/signatures/") + f.fileName();
        if (QFileInfo::exists(target)) target += QStringLiteral(".before-reader");
        if (QFile::rename(f.absoluteFilePath(), target)) ++n;
    }
    QDir(from).rmdir(QStringLiteral("signatures"));
    QDir().rmdir(from);   // only when nothing else was in it
    out() << "signatures: " << n << " moved\n";
    return n;
}

// "Open with" choices: every org.zirah.PDF.desktop in the person's lists
int moveChoices()
{
    int n = 0;
    for (const QString &name : {QStringLiteral("mimeapps.list"), QStringLiteral("zirah-mimeapps.list")}) {
        const QString file = config() + u'/' + name;
        QFile f(file);
        if (!f.open(QIODevice::ReadOnly) || f.size() > (4 << 20)) continue;
        QByteArray text = f.readAll();
        f.close();
        const int count = int(text.count("org.zirah.PDF.desktop"));
        if (count == 0) continue;
        text.replace("org.zirah.PDF.desktop", "org.zirah.Reader.desktop");
        QSaveFile s(file);
        if (!s.open(QIODevice::WriteOnly) || s.write(text) != text.size() || !s.commit()) continue;
        n += count;
        out() << name << ": " << count << " choices moved\n";
    }
    return n;
}

// The dock pin in the shell's settings
bool moveDockPin()
{
    const QString file = config() + QStringLiteral("/zirah/shell.json");
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly) || f.size() > (8 << 20)) return false;
    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    f.close();
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return false;
    QJsonObject o = doc.object();
    QJsonArray pinned = o.value(QLatin1String("pinned")).toArray();
    bool changed = false;
    for (int i = 0; i < pinned.size(); ++i)
        if (pinned[i].toString() == QLatin1String("org.zirah.PDF")) {
            pinned[i] = QStringLiteral("org.zirah.Reader");
            changed = true;
        }
    if (!changed) return false;
    o.insert(QLatin1String("pinned"), pinned);
    QSaveFile s(file);
    if (!s.open(QIODevice::WriteOnly)) return false;
    s.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    if (!s.commit()) return false;
    out() << "dock: pin moved\n";
    return true;
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("zirah-migrate"));
    const bool force = app.arguments().contains(QStringLiteral("--again"));
    if (app.arguments().contains(QStringLiteral("--help"))) {
        out() << "usage: zirah-migrate [--again]\nMoves a person's settings to names an update changed (run at log-in).\n";
        return 0;
    }
    const QString stampFile = state() + QStringLiteral("/zirah/migrated.json");
    QJsonObject stamp;
    {
        QFile f(stampFile);
        if (f.open(QIODevice::ReadOnly)) stamp = QJsonDocument::fromJson(f.readAll()).object();
    }
    if (stamp.contains(QLatin1String("reader")) && !force) return 0;

    // 0.21: Zirah PDF → Zirah Reader
    const bool settings = moveSettings();
    const int signatures = moveSignatures();
    const int choices = moveChoices();
    const bool dock = moveDockPin();
    if (settings || signatures > 0 || choices > 0 || dock) {
        // For the welcome card on Zirah Reader's first start (it reads reader.conf)
        QSettings conf(config() + QStringLiteral("/zirah/reader.conf"), QSettings::IniFormat);
        conf.setValue(QStringLiteral("welcome/pending"), true);
        conf.setValue(QStringLiteral("welcome/settings"), settings);
        conf.setValue(QStringLiteral("welcome/signatures"), signatures);
        conf.setValue(QStringLiteral("welcome/openWith"), choices);
        conf.setValue(QStringLiteral("welcome/dock"), dock);
        conf.sync();
    }
    stamp.insert(QLatin1String("reader"), QJsonObject{{QLatin1String("when"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
                                                      {QLatin1String("settings"), settings}, {QLatin1String("signatures"), signatures},
                                                      {QLatin1String("openWith"), choices}, {QLatin1String("dock"), dock}});
    QDir().mkpath(QFileInfo(stampFile).absolutePath());
    QSaveFile s(stampFile);
    if (s.open(QIODevice::WriteOnly)) {
        s.write(QJsonDocument(stamp).toJson(QJsonDocument::Indented));
        s.commit();
    }
    out().flush();
    return 0;
}
