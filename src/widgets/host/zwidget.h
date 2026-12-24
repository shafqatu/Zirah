// A widget's file and folder, without running it (src/widgets/CONTRACT.md):
// what its widget.qml says it reads and where it goes online, its title, and
// the .zwidget file a person shares one as. Used by the host (zirah-widgets)
// and its tests; nothing here runs QML.
#pragma once

#include <QByteArray>
#include <QMap>
#include <QString>
#include <QStringList>

namespace zirah::zwidget {

// The reads a widget may ask for: battery, computer, weather, calendar
const QStringList &knownReads();

// A host name a widget may go online to ("scores.example.org"): lowercase
// letters, digits, hyphens and dots, at least two parts, no address
bool isHost(const QString &name);

// widget.qml without its comments (strings kept as they are)
QString withoutComments(const QString &qml);

struct Lists {
    QStringList reads;    // only knownReads(), each once, in that order
    QStringList online;   // only isHost(), each once, at most 8
    // The keys it asks for (0.9.7): "HOST HOW [LINK]" as src/widgets/net/rules.h
    // reads them, each for a host in online, one per host, at most 4
    QStringList keys;
};
// The `reads: [...]`, `online: [...]` and `keys: [...]` of the root object,
// by a plain text scan; anything it can't read counts as nothing
Lists scan(const QString &qml);
// The root's `title: qsTr("…")` or `title: "…"`; "" when there's none
QString title(const QString &qml);
// Whether it puts something on the bar (a BarItem) or in Quick settings (a QuickTile)
bool hasBarItem(const QString &qml);
bool hasTile(const QString &qml);

// A folder name from a title: [a-z0-9-]{1,40} ("Cricket scores" → "cricket-scores")
QString folderName(const QString &title);
bool isFolderName(const QString &name);
// A file name inside a widget: [A-Za-z0-9._-]{1,64}, not "." or ".."
bool isFileName(const QString &name);

struct Package {
    QString title;
    QStringList reads, online, keys;    // what it says, already cleaned (as Lists); never a key itself
    QMap<QString, QByteArray> files;    // name → bytes
};
// A .zwidget file's bytes; false (and why, in words for people) if it isn't one.
// The lists returned are what the file says *and* what its widget.qml asks
// for, so the card shows everything it would be allowed.
bool read(const QByteArray &bytes, Package *out, QString *why);
bool readFile(const QString &path, Package *out, QString *why);
// Writes the files into dir (made empty first); false and why on failure
bool unpack(const Package &p, const QString &dir, QString *why);
// A folder as a .zwidget file's bytes; empty and why on failure
QByteArray pack(const QString &dir, QString *why);

constexpr qint64 MaxFileBytes = 4 * 1024 * 1024;
constexpr int MaxFiles = 32;

} // namespace zirah::zwidget
