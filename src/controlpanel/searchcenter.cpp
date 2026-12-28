#include "searchcenter.h"
#include "onstick.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingReply>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QSet>
#include <QTimer>

#include <algorithm>

namespace
{
const QString kService = QStringLiteral("org.zirah.Search");
const QString kPath = QStringLiteral("/org/zirah/Search");
const QString kInterface = QStringLiteral("org.zirah.Search");

QString shorten(const QString &p)
{
    const QString home = QDir::homePath();
    if (p == home) return QStringLiteral("~");
    if (p.startsWith(home + QLatin1Char('/'))) return QLatin1Char('~') + p.mid(home.size());
    return p;
}

QString expand(const QString &p)
{
    if (p == QLatin1String("~")) return QDir::homePath();
    if (p.startsWith(QLatin1String("~/"))) return QDir::homePath() + p.mid(1);
    return p;
}
}

SearchCenter::SearchCenter(QObject *parent) : QObject(parent)
{
    QDBusConnection::sessionBus().connect(kService, kPath, kInterface, QStringLiteral("Changed"), this, SLOT(onChanged()));
    readBoxes();
    buildTree();
    refresh();
    // The work chart and "last change" move on while the page is open
    // (watching), and only then: each look asks zirah-search
    m_tick.setInterval(20000);
    connect(&m_tick, &QTimer::timeout, this, &SearchCenter::refresh);
    // Apps and Lockers' boxes change seldom: a look every two minutes
    m_appsTick.setInterval(120000);
    connect(&m_appsTick, &QTimer::timeout, this, [this] { readBoxes(); emit changed(); });
}

void SearchCenter::setWatching(bool on)
{
    if (on == m_tick.isActive()) return;
    if (on) {
        // Back on the page after a while: the apps as they are now
        if (m_appsStale) { readBoxes(); emit changed(); }
        m_tick.start();
        m_appsTick.start();
    } else {
        m_tick.stop();
        m_appsTick.stop();
        m_appsStale = true;
    }
    emit watchingChanged();
}

void SearchCenter::onChanged() { refresh(); }

void SearchCenter::call(const QString &method, const QVariantList &args, const std::function<void(const QString &)> &then)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, method);
    m.setArguments(args);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, 8000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, then] {
        w->deleteLater();
        const QDBusPendingCall &r = *w;
        const bool ok = !r.isError();
        if (ok != m_available) {
            m_available = ok;
            emit changed();
        }
        if (!ok) {
            m_error = tr("Search’s service isn’t answering: %1").arg(r.error().message());
            emit changed();
            return;
        }
        if (then) then(r.reply().arguments().isEmpty() ? QString() : r.reply().arguments().constFirst().toString());
    });
}

void SearchCenter::refresh()
{
    call(QStringLiteral("Status"), {}, [this](const QString &json) {
        const QVariantMap s = QJsonDocument::fromJson(json.toUtf8()).object().toVariantMap();
        if (s.isEmpty()) return;
        m_status = s;
        m_error.clear();
        buildTree();
        emit changed();
    });
}

void SearchCenter::set(const QString &key, const QVariant &value)
{
    const QJsonValue v = QJsonValue::fromVariant(value);
    const QByteArray json = QJsonDocument(QJsonArray{v}).toJson(QJsonDocument::Compact);
    // "[x]" → "x": the service reads one JSON value
    const QString one = QString::fromUtf8(json.mid(1, json.size() - 2));
    // Shown at once; the service's answer (and its Changed) settles it
    QVariantMap s = settings();
    const QStringList parts = key.split(QLatin1Char('.'));
    if (parts.size() == 2) {
        QVariantMap group = s.value(parts[0]).toMap();
        group.insert(parts[1], value);
        s.insert(parts[0], group);
    } else {
        s.insert(key, value);
    }
    m_status.insert(QStringLiteral("settings"), s);
    buildTree();
    emit changed();
    call(QStringLiteral("SetSetting"), {key, one}, [this](const QString &why) {
        m_error = why;
        refresh();
    });
}

void SearchCenter::pause(int minutes)
{
    call(QStringLiteral("Pause"), {minutes}, [this](const QString &) { refresh(); });
}

void SearchCenter::rebuild()
{
    call(QStringLiteral("Rebuild"), {}, [this](const QString &) { refresh(); });
}

void SearchCenter::clearRecent()
{
    call(QStringLiteral("ClearRecent"), {}, [this](const QString &) { refresh(); });
}

void SearchCenter::trySearch(const QString &text)
{
    const quint64 serial = ++m_sampleSerial;
    if (text.trimmed().isEmpty()) {
        m_sample.clear();
        emit sampleChanged();
        return;
    }
    call(QStringLiteral("Query"), {text, QStringLiteral("{\"limit\":3}")}, [this, serial](const QString &json) {
        if (serial != m_sampleSerial) return;
        m_sample = QJsonDocument::fromJson(json.toUtf8()).object().toVariantMap();
        emit sampleChanged();
    });
}

void SearchCenter::leaveOut(const QString &folder)
{
    QStringList list = settings().value(QStringLiteral("leftOut")).toStringList();
    const QString s = shorten(expand(folder.trimmed()));
    if (s.isEmpty() || s == QLatin1String("~") || list.contains(s)) return;
    list << s;
    set(QStringLiteral("leftOut"), list);
}

void SearchCenter::takeBack(const QString &folder)
{
    QStringList list = settings().value(QStringLiteral("leftOut")).toStringList();
    list.removeAll(folder);
    list.removeAll(shorten(expand(folder)));
    set(QStringLiteral("leftOut"), list);
}

QVariantList SearchCenter::folderChoices(bool all) const
{
    QVariantList out;
    const QDir home(QDir::homePath());
    const QStringList taken = all ? QStringList() : settings().value(QStringLiteral("leftOut")).toStringList();
    for (const QFileInfo &top : home.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase)) {
        if (top.isSymLink()) continue;
        const QString s = shorten(top.absoluteFilePath());
        if (!taken.contains(s)) out << QVariantMap{{"label", s}, {"value", s}};
        for (const QFileInfo &sub : QDir(top.absoluteFilePath()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase)) {
            if (sub.isSymLink()) continue;
            const QString t = shorten(sub.absoluteFilePath());
            if (!taken.contains(t)) out << QVariantMap{{"label", t}, {"value", t}};
            if (out.size() > 300) return out;
        }
    }
    return out;
}

// ---- the home folder as a tree ---------------------------------------------------------------

void SearchCenter::buildTree()
{
    const QString home = QDir::homePath();
    const QVariantMap s = settings();
    QStringList leftOut, namesOnly;
    for (const QVariant &v : s.value(QStringLiteral("leftOut")).toList()) leftOut << expand(v.toString());
    for (const QVariant &v : s.value(QStringLiteral("namesOnly")).toList()) namesOnly << expand(v.toString());
    auto stateOf = [&](const QString &path) -> QString {
        for (const QString &l : std::as_const(leftOut)) {
            if (l.contains(QLatin1String("/**/"))) continue;
            if (path == l || path.startsWith(l + QLatin1Char('/'))) return QStringLiteral("yours");
        }
        for (const QString &n : std::as_const(namesOnly))
            if (path == n || path.startsWith(n + QLatin1Char('/'))) return QStringLiteral("names");
        return QStringLiteral("searched");
    };
    QVariantList out;
    out << QVariantMap{{"name", tr("Home")}, {"path", home}, {"depth", 0}, {"state", "searched"}};
    const QDir dir(home);
    const QFileInfoList tops = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &top : tops) {
        const QString path = top.absoluteFilePath();
        out << QVariantMap{{"name", top.fileName()}, {"path", path}, {"depth", 1}, {"state", stateOf(path)}};
        // Folders of the person's list inside it, in their place
        for (const QString &l : std::as_const(leftOut)) {
            if (l.contains(QLatin1String("/**/"))) {
                const QString base = l.section(QLatin1String("/**/"), 0, 0), name = l.section(QLatin1String("/**/"), 1);
                if (base == path) out << QVariantMap{{"name", name}, {"path", l}, {"depth", 2}, {"state", "yours"}, {"pattern", true}};
            } else if (l.startsWith(path + QLatin1Char('/'))) {
                out << QVariantMap{{"name", l.mid(path.size() + 1)}, {"path", l}, {"depth", 2}, {"state", "yours"}};
            }
        }
    }
    // A few of the hidden folders that are always left out, as examples
    int hidden = 0;
    for (const char *h : {".ssh", ".cache", ".config", ".mozilla", ".local"}) {
        if (hidden >= 2) break;
        if (!QFileInfo(home + QLatin1Char('/') + QLatin1String(h)).isDir()) continue;
        out << QVariantMap{{"name", QString::fromLatin1(h)}, {"path", home + QLatin1Char('/') + QLatin1String(h)}, {"depth", 1}, {"state", "always"}};
        ++hidden;
    }
    if (out != m_tree) m_tree = out;
}

// ---- this computer's disk, and Lockers' boxes ------------------------------------------------------

QVariantMap SearchCenter::disk() const
{
    const QStorageInfo st(QDir::homePath());
    bool encrypted = false;
    // /dev/mapper/NAME → /dev/dm-N, whose device-mapper uuid says CRYPT-… for LUKS
    const QString dev = QFileInfo(QString::fromLocal8Bit(st.device())).canonicalFilePath();
    if (dev.startsWith(QLatin1String("/dev/dm-"))) {
        QFile u(QStringLiteral("/sys/class/block/%1/dm/uuid").arg(QFileInfo(dev).fileName()));
        if (u.open(QIODevice::ReadOnly)) encrypted = u.readAll().startsWith("CRYPT-");
        // A file system on a volume on LUKS (LVM): the volume's own parts
        if (!encrypted) {
            const QDir slaves(QStringLiteral("/sys/class/block/%1/slaves").arg(QFileInfo(dev).fileName()));
            for (const QString &s : slaves.entryList(QDir::NoDotAndDotDot | QDir::AllEntries)) {
                QFile su(QStringLiteral("/sys/class/block/%1/dm/uuid").arg(s));
                if (su.open(QIODevice::ReadOnly) && su.readAll().startsWith("CRYPT-")) encrypted = true;
            }
        }
    }
    return {{"encrypted", encrypted}, {"sizeGB", double(st.bytesTotal()) / 1e9}, {"fs", QString::fromLatin1(st.fileSystemType())}};
}

void SearchCenter::readBoxes()
{
    // The apps the box can find: every applications folder's shown entries, each id once
    QSet<QString> ids;
    for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation)) {
        QDirIterator a(dir, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::Subdirectories);
        while (a.hasNext()) {
            const QString path = a.next();
            const QString id = path.mid(dir.size() + 1).replace(QLatin1Char('/'), QLatin1Char('-'));
            if (ids.contains(id)) continue;
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly) || f.size() > 256 * 1024) continue;
            const QByteArray all = f.readAll();
            ids.insert(id);
            if (all.contains("\nNoDisplay=true") || all.contains("\nHidden=true") || all.contains("\nType=Link")
                || (all.contains("\nX-Zirah-StickOnly=true") && zirah::stickOnlyHere(QStringLiteral("true"))))
                ids.insert(id + QStringLiteral("#hidden"));
        }
    }
    int shown = 0;
    for (const QString &id : std::as_const(ids))
        if (!id.endsWith(QLatin1String("#hidden")) && !ids.contains(id + QStringLiteral("#hidden"))) ++shown;
    m_appCount = shown;

    // Lockers puts a box's apps in the person's own applications folder, marked X-Zirah-Box
    QHash<QString, QVariantMap> byBox;
    const QString apps = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/applications");
    QDirIterator it(apps, {QStringLiteral("*.desktop")}, QDir::Files);
    while (it.hasNext()) {
        QFile f(it.next());
        if (!f.open(QIODevice::ReadOnly) || f.size() > 64 * 1024) continue;
        QString box, letter, hue;
        for (const QByteArray &line : f.readAll().split('\n')) {
            if (const QByteArrayView pre("X-Zirah-Box="); line.startsWith(pre)) box = QString::fromUtf8(line.mid(pre.size())).trimmed();
            else if (const QByteArrayView pre("X-Zirah-Box-Letter="); line.startsWith(pre)) letter = QString::fromUtf8(line.mid(pre.size())).trimmed().left(1);
            else if (const QByteArrayView pre("X-Zirah-Box-Hue="); line.startsWith(pre)) hue = QString::fromUtf8(line.mid(pre.size())).trimmed();
        }
        if (box.isEmpty()) continue;
        QVariantMap b = byBox.value(box, QVariantMap{{"name", box}, {"letter", letter}, {"hue", hue.isEmpty() ? QStringLiteral("#64748B") : hue}, {"apps", 0}});
        b.insert(QStringLiteral("apps"), b.value(QStringLiteral("apps")).toInt() + 1);
        byBox.insert(box, b);
    }
    QVariantList out;
    for (const QVariantMap &b : std::as_const(byBox)) out << b;
    std::sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) { return a.toMap().value("name").toString() < b.toMap().value("name").toString(); });
    m_boxes = out;
}
