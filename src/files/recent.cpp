#include "recent.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <QXmlStreamReader>
#include <algorithm>

namespace
{
QString ownList()
{
    QString state = qEnvironmentVariable("XDG_STATE_HOME");
    if (state.isEmpty()) state = QDir::homePath() + "/.local/state";
    return state + "/zirah/recent";
}

QString sharedList()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/recently-used.xbel";
}

// "time path" lines, newest first
QList<QPair<qint64, QString>> readOwn()
{
    QList<QPair<qint64, QString>> out;
    QFile f(ownList());
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return out;
    for (const QByteArray &line : f.readAll().split('\n')) {
        const int space = line.indexOf(' ');
        if (space <= 0) continue;
        out << qMakePair(line.left(space).toLongLong(), QString::fromUtf8(line.mid(space + 1)));
    }
    return out;
}

QList<QPair<qint64, QString>> readShared()
{
    QList<QPair<qint64, QString>> out;
    QFile f(sharedList());
    if (!f.open(QIODevice::ReadOnly)) return out;
    QXmlStreamReader xml(&f);
    while (!xml.atEnd() && out.size() < 500) {
        if (xml.readNext() != QXmlStreamReader::StartElement || xml.name() != QLatin1String("bookmark")) continue;
        const QUrl url(xml.attributes().value("href").toString());
        if (!url.isLocalFile()) continue;
        QString when = xml.attributes().value("visited").toString();
        if (when.isEmpty()) when = xml.attributes().value("modified").toString();
        out << qMakePair(QDateTime::fromString(when, Qt::ISODate).toMSecsSinceEpoch(), url.toLocalFile());
    }
    return out;
}

void writeOwn(const QList<QPair<qint64, QString>> &items)
{
    QDir().mkpath(QFileInfo(ownList()).path());
    QSaveFile f(ownList());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    for (const auto &it : items) f.write(QByteArray::number(it.first) + ' ' + it.second.toUtf8() + '\n');
    f.commit();
}
}

namespace recent
{
QStringList files(int max)
{
    QList<QPair<qint64, QString>> all = readOwn() + readShared();
    std::stable_sort(all.begin(), all.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    QStringList out;
    for (const auto &it : std::as_const(all)) {
        if (out.size() >= max) break;
        const QFileInfo info(it.second);
        if (out.contains(it.second) || !info.isFile()) continue;   // files only, still there
        out << it.second;
    }
    return out;
}

void add(const QString &path)
{
    QList<QPair<qint64, QString>> items = readOwn();
    items.erase(std::remove_if(items.begin(), items.end(), [&path](const auto &it) { return it.second == path; }), items.end());
    items.prepend(qMakePair(QDateTime::currentMSecsSinceEpoch(), path));
    while (items.size() > 100) items.removeLast();
    writeOwn(items);
}

void clear()
{
    writeOwn({});
    // The shared list: an empty one, as other desktops do when you clear it
    QSaveFile f(sharedList());
    if (!QFile::exists(sharedList()) || !f.open(QIODevice::WriteOnly)) return;
    f.write("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<xbel version=\"1.0\"\n"
            "      xmlns:bookmark=\"http://www.freedesktop.org/standards/desktop-bookmarks\"\n"
            "      xmlns:mime=\"http://www.freedesktop.org/standards/shared-mime-info\"\n></xbel>\n");
    f.commit();
}
}
