#include "words.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>
#include <QTextStream>

namespace zirah::spell
{
namespace
{
const QByteArray kOfficeHead = "OOoUserDict1\nlang: <none>\ntype: positive\n---\n";

QString officeList(const QString &home)
{
    return home + QStringLiteral("/.local/share/zirah/office/profile/user/wordbook/standard.dic");
}

/** Firefox's profiles (profiles.ini): where Firefox 147 and later keep them
 *  ($XDG_CONFIG_HOME/mozilla/firefox, which Zirah leaves at ~/.config), then
 *  the older folders, Debian's ESR one and Mozilla's. */
QStringList firefoxProfiles(const QString &home)
{
    QStringList out;
    for (const char *base : {"/.config/mozilla/firefox", "/.mozilla/firefox-esr", "/.mozilla/firefox"}) {
        const QString root = home + QLatin1String(base);
        const QString ini = root + QStringLiteral("/profiles.ini");
        if (!QFile::exists(ini)) continue;
        QSettings s(ini, QSettings::IniFormat);
        for (const QString &g : s.childGroups()) {
            if (!g.startsWith(QLatin1String("Profile"))) continue;
            s.beginGroup(g);
            const QString path = s.value(QStringLiteral("Path")).toString();
            const bool relative = s.value(QStringLiteral("IsRelative"), 1).toInt() != 0;
            s.endGroup();
            if (path.isEmpty()) continue;
            const QString dir = relative ? root + u'/' + path : path;
            if (QFileInfo(dir).isDir() && !out.contains(dir)) out << dir;
        }
    }
    return out;
}

/** A word as Office keeps it: "Zi=rah" marks where it may break. */
QString plain(const QString &line)
{
    QString w = line.trimmed();
    w.remove(u'=');
    return w;
}

bool isWord(const QString &w)
{
    if (w.isEmpty() || w.size() > 100) return false;
    for (const QChar c : w)
        if (c.isSpace() || c == u'\t' || c.category() == QChar::Other_Control) return false;
    return true;
}
}   // namespace

OwnWords::OwnWords(const QString &dir, const QString &home) : m_dir(dir), m_home(home) {}

void OwnWords::load()
{
    m_entries.clear();
    QFile f(m_dir + QStringLiteral("/words"));
    if (f.open(QIODevice::ReadOnly)) {
        QTextStream in(&f);
        while (!in.atEnd()) {
            const QString line = in.readLine();
            if (line.isEmpty() || line.startsWith(u'#')) continue;
            const QStringList p = line.split(u'\t');
            if (!isWord(p.value(0)) || has(p.value(0))) continue;
            m_entries << Entry{p.value(0), p.value(1), QDateTime::fromString(p.value(2), Qt::ISODate)};
        }
    }
    m_removed = readList(m_dir + QStringLiteral("/removed"));
}

QStringList OwnWords::words() const
{
    QStringList out;
    out.reserve(m_entries.size());
    for (const Entry &e : m_entries) out << e.word;
    return out;
}

bool OwnWords::has(const QString &word) const
{
    for (const Entry &e : m_entries)
        if (e.word == word) return true;
    return false;
}

bool OwnWords::add(const QString &word, const QString &app)
{
    const QString w = word.trimmed();
    if (!isWord(w) || has(w)) return false;
    m_entries << Entry{w, app, QDateTime::currentDateTimeUtc()};
    if (m_removed.removeAll(w)) saveRemoved();
    save();
    sync();
    return true;
}

bool OwnWords::remove(const QString &word)
{
    bool found = false;
    for (int i = m_entries.size() - 1; i >= 0; --i)
        if (m_entries.at(i).word == word) { m_entries.removeAt(i); found = true; }
    if (!m_removed.contains(word)) {
        m_removed << word;
        saveRemoved();
    }
    // Out of Office's and Firefox's lists too
    for (const QString &path : foreignLists()) {
        const QStringList theirs = readList(path);
        QStringList kept;
        for (const QString &l : theirs)
            if (plain(l) != word) kept << l;
        if (kept.size() != theirs.size()) writeList(path, kept);
    }
    if (found) save();
    return found;
}

QStringList OwnWords::foreignLists() const
{
    QStringList out;
    // Office's: only once Office has made its profile (it makes the wordbook folder itself)
    const QString office = officeList(m_home);
    if (QFileInfo(QFileInfo(office).path()).isDir() || QFileInfo(m_home + QStringLiteral("/.local/share/zirah/office/profile/user")).isDir())
        out << office;
    for (const QString &p : firefoxProfiles(m_home)) out << p + QStringLiteral("/persdict.dat");
    return out;
}

QStringList OwnWords::watched() const
{
    QStringList out;
    for (const QString &l : foreignLists()) {
        if (QFile::exists(l)) out << l;
        const QString dir = QFileInfo(l).path();
        if (QFileInfo(dir).isDir() && !out.contains(dir)) out << dir;   // (both write theirs anew, by renaming)
    }
    return out;
}

bool OwnWords::sync()
{
    bool changed = false;
    const QStringList lists = foreignLists();
    // Theirs in
    for (const QString &path : lists) {
        const QString app = path.endsWith(QLatin1String("standard.dic")) ? QStringLiteral("Office") : QStringLiteral("Firefox");
        for (const QString &line : readList(path)) {
            const QString w = plain(line);
            if (!isWord(w) || has(w) || m_removed.contains(w)) continue;
            m_entries << Entry{w, app, QDateTime::currentDateTimeUtc()};
            changed = true;
        }
    }
    if (changed) save();
    // Ours out
    const QStringList mine = words();
    for (const QString &path : lists) {
        const QStringList theirs = readList(path);
        QStringList have;
        for (const QString &l : theirs) have << plain(l);
        QStringList all = theirs;
        for (const QString &w : mine)
            if (!have.contains(w)) all << w;
        if (all.size() != theirs.size()) writeList(path, all);
    }
    return changed;
}

QStringList OwnWords::readList(const QString &path)
{
    QStringList out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return out;
    QTextStream in(&f);
    bool office = false, body = true;
    bool first = true;
    while (!in.atEnd()) {
        const QString line = in.readLine();
        if (first) {
            first = false;
            // Office's list starts with a few lines about itself, ending with "---"
            if (line.startsWith(QLatin1String("OOoUserDict"))) { office = true; body = false; continue; }
        }
        if (office && !body) {
            if (line == QLatin1String("---")) body = true;
            continue;
        }
        const QString w = line.trimmed();
        if (!w.isEmpty() && !out.contains(w)) out << w;
    }
    return out;
}

bool OwnWords::writeList(const QString &path, const QStringList &words)
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    if (path.endsWith(QLatin1String(".dic"))) f.write(kOfficeHead);
    for (const QString &w : words) {
        f.write(w.toUtf8());
        f.write("\n");
    }
    return f.commit();
}

void OwnWords::save() const
{
    QDir().mkpath(m_dir);
    QSaveFile f(m_dir + QStringLiteral("/words"));
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write("# Zirah's spelling: words added (Control Panel › Language & Region › Words I added)\n");
    for (const Entry &e : m_entries) f.write((e.word + u'\t' + e.app + u'\t' + e.when.toUTC().toString(Qt::ISODate) + u'\n').toUtf8());
    f.commit();
}

void OwnWords::saveRemoved() const
{
    QDir().mkpath(m_dir);
    writeList(m_dir + QStringLiteral("/removed"), m_removed);
}

}   // namespace zirah::spell
