#include "store.h"
#include "zwidget.h"

#include <rules.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>

namespace zirah::widgets {

namespace {
QString dataDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah");
}
QStringList strings(const QJsonValue &v)
{
    QStringList out;
    for (const QJsonValue &s : v.toArray())
        if (s.isString()) out << s.toString();
    return out;
}
} // namespace

QString Store::path()
{
    const QString test = qEnvironmentVariable("ZIRAH_WIDGETS_CONFIG");
    if (!test.isEmpty()) return test;
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/widgets.json");
}
QString Store::ownDir() { return dataDir() + QStringLiteral("/widgets/own"); }
QString Store::sharedDir() { return dataDir() + QStringLiteral("/widgets/shared"); }
QString Store::scriptsDir() { return dataDir() + QStringLiteral("/bar-scripts"); }

bool Store::isKeyId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^[0-9a-f]{32}$"));
    return re.match(id).hasMatch();
}

bool Store::isWidgetId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^(zirah|own|shared)/([a-z0-9][a-z0-9-]{0,39})$"));
    return re.match(id).hasMatch();
}

bool Store::isPlacementId(const QString &id)
{
    const qsizetype hash = id.lastIndexOf(u'#');
    if (hash < 0 || !isWidgetId(id.left(hash))) return false;
    bool ok = false;
    const int n = id.mid(hash + 1).toInt(&ok);
    return ok && n > 0 && n < 1000;
}

void Store::load()
{
    placed.clear();
    added.clear();
    keys.clear();
    keyIds.clear();
    forget.clear();
    scripts = false;
    QFile f(path());
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.read(1024 * 1024)).object();
    if (o.value(QStringLiteral("version")).toInt() != 1) return;
    QStringList seen;
    for (const QJsonValue &v : o.value(QStringLiteral("placed")).toArray()) {
        const QJsonObject p = v.toObject();
        Placement pl{p.value(QStringLiteral("id")).toString(), p.value(QStringLiteral("widget")).toString(),
                     p.value(QStringLiteral("screen")).toString().left(64),
                     qBound(0, p.value(QStringLiteral("x")).toInt(), 32000), qBound(0, p.value(QStringLiteral("y")).toInt(), 32000)};
        if (!isPlacementId(pl.id) || !isWidgetId(pl.widget) || !pl.id.startsWith(pl.widget + u'#') || seen.contains(pl.id)) continue;
        if (placed.size() >= 40) break;
        seen << pl.id;
        placed << pl;
    }
    const QJsonObject a = o.value(QStringLiteral("added")).toObject();
    for (auto it = a.begin(); it != a.end(); ++it) {
        if (!it.key().startsWith(QLatin1String("shared/")) || !isWidgetId(it.key())) continue;
        const QJsonObject e = it.value().toObject();
        Added ad;
        ad.title = e.value(QStringLiteral("title")).toString().left(60);
        for (const QString &r : strings(e.value(QStringLiteral("reads"))))
            if (zwidget::knownReads().contains(r) && !ad.reads.contains(r)) ad.reads << r;
        for (const QString &h : strings(e.value(QStringLiteral("online"))))
            if (zwidget::isHost(h) && !ad.online.contains(h) && ad.online.size() < 8) ad.online << h;
        // (as the file said them; checked against what was agreed online)
        QStringList keyTexts;
        for (const QString &k : strings(e.value(QStringLiteral("keys")))) keyTexts << k.left(400);
        ad.keys = zirah::widgetnet::keyTexts(zirah::widgetnet::parseKeys(keyTexts, ad.online));
        ad.file = e.value(QStringLiteral("file")).toString().left(120);
        ad.when = e.value(QStringLiteral("when")).toString().left(10);
        added.insert(it.key(), ad);
    }
    const QJsonObject k = o.value(QStringLiteral("keys")).toObject();
    static const QRegularExpression day(QStringLiteral("^\\d{4}-\\d{2}-\\d{2}$"));
    static const QRegularExpression stamp(QStringLiteral("^\\d{4}-\\d{2}-\\d{2}T\\d{2}:\\d{2}:\\d{2}$"));
    static const QRegularExpression ending(QStringLiteral("^[\\x21-\\x7e]{4}$"));
    for (auto it = k.begin(); it != k.end() && keys.size() < 64; ++it) {
        if (!isWidgetId(it.key())) continue;
        const QJsonObject hosts = it.value().toObject();
        QMap<QString, KeyUse> mine;
        for (auto h = hosts.begin(); h != hosts.end() && mine.size() < zirah::widgetnet::MaxKeys; ++h) {
            if (!zirah::widgetnet::isKeyHost(h.key())) continue;
            const QJsonObject e = h.value().toObject();
            KeyUse u;
            u.set = e.value(QStringLiteral("set")).toString();
            if (!day.match(u.set).hasMatch()) u.set.clear();
            u.ending = e.value(QStringLiteral("ending")).toString();
            if (!ending.match(u.ending).hasMatch()) u.ending.clear();
            u.last = e.value(QStringLiteral("last")).toString();
            if (!stamp.match(u.last).hasMatch()) u.last.clear();
            u.refused = e.value(QStringLiteral("refused")).toBool(false);
            const QJsonObject days = e.value(QStringLiteral("days")).toObject();
            for (auto d = days.begin(); d != days.end(); ++d)
                if (day.match(d.key()).hasMatch() && u.days.size() < 8) u.days.insert(d.key(), qBound(0, d.value().toInt(), 1000000));
            mine.insert(h.key(), u);
        }
        if (!mine.isEmpty()) keys.insert(it.key(), mine);
    }
    keyIds.clear();
    const QJsonObject ids = o.value(QStringLiteral("keyIds")).toObject();
    for (auto it = ids.begin(); it != ids.end() && keyIds.size() < 256; ++it)
        if (isWidgetId(it.key()) && isKeyId(it.value().toString())) keyIds.insert(it.key(), it.value().toString());
    forget.clear();
    for (const QJsonValue &v : o.value(QStringLiteral("forget")).toArray()) {
        const QPair<QString, QString> f{v.toObject().value(QStringLiteral("widget")).toString(), v.toObject().value(QStringLiteral("id")).toString()};
        if (isWidgetId(f.first) && isKeyId(f.second) && !forget.contains(f) && forget.size() < 64) forget << f;
    }
    scripts = o.value(QStringLiteral("scripts")).toBool(false);
}

void KeyUse::count(const QDateTime &when)
{
    const QDate today = when.date();
    ++days[today.toString(Qt::ISODate)];
    // only the last seven days
    const QString oldest = today.addDays(-6).toString(Qt::ISODate);
    for (auto it = days.begin(); it != days.end();)
        it = it.key() < oldest ? days.erase(it) : std::next(it);
    last = when.toString(Qt::ISODate).left(19);
}

QList<int> KeyUse::week(const QDate &today) const
{
    QList<int> out;
    for (int i = 6; i >= 0; --i) out << days.value(today.addDays(-i).toString(Qt::ISODate));
    return out;
}

bool Store::save() const
{
    QJsonArray p;
    for (const Placement &pl : placed)
        p << QJsonObject{{QStringLiteral("id"), pl.id}, {QStringLiteral("widget"), pl.widget}, {QStringLiteral("screen"), pl.screen},
                         {QStringLiteral("x"), pl.x}, {QStringLiteral("y"), pl.y}};
    QJsonObject a;
    for (auto it = added.begin(); it != added.end(); ++it) {
        QJsonObject e{{QStringLiteral("title"), it->title}, {QStringLiteral("reads"), QJsonArray::fromStringList(it->reads)},
                      {QStringLiteral("online"), QJsonArray::fromStringList(it->online)},
                      {QStringLiteral("file"), it->file}, {QStringLiteral("when"), it->when}};
        if (!it->keys.isEmpty()) e.insert(QStringLiteral("keys"), QJsonArray::fromStringList(it->keys));
        a.insert(it.key(), e);
    }
    QJsonObject k;
    for (auto it = keys.begin(); it != keys.end(); ++it) {
        QJsonObject hosts;
        for (auto h = it->begin(); h != it->end(); ++h) {
            QJsonObject days;
            for (auto d = h->days.begin(); d != h->days.end(); ++d) days.insert(d.key(), d.value());
            hosts.insert(h.key(), QJsonObject{{QStringLiteral("set"), h->set}, {QStringLiteral("ending"), h->ending}, {QStringLiteral("last"), h->last},
                                              {QStringLiteral("refused"), h->refused}, {QStringLiteral("days"), days}});
        }
        if (!hosts.isEmpty()) k.insert(it.key(), hosts);
    }
    QJsonObject o{{QStringLiteral("version"), 1}, {QStringLiteral("placed"), p}, {QStringLiteral("added"), a}, {QStringLiteral("scripts"), scripts}};
    if (!k.isEmpty()) o.insert(QStringLiteral("keys"), k);
    QJsonObject ids;
    for (auto it = keyIds.begin(); it != keyIds.end(); ++it) ids.insert(it.key(), it.value());
    if (!ids.isEmpty()) o.insert(QStringLiteral("keyIds"), ids);
    QJsonArray gone;
    for (const auto &f : forget.mid(0, 64)) gone << QJsonObject{{QStringLiteral("widget"), f.first}, {QStringLiteral("id"), f.second}};
    if (!gone.isEmpty()) o.insert(QStringLiteral("forget"), gone);
    QDir().mkpath(QFileInfo(path()).absolutePath());
    QSaveFile f(path());
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    return f.commit();
}

QString Store::nextId(const QString &widget) const
{
    for (int n = 1; n < 1000; ++n) {
        const QString id = widget + u'#' + QString::number(n);
        if (std::none_of(placed.begin(), placed.end(), [&id](const Placement &p) { return p.id == id; })) return id;
    }
    return {};
}

int Store::countOf(const QString &widget) const
{
    return int(std::count_if(placed.begin(), placed.end(), [&widget](const Placement &p) { return p.widget == widget; }));
}

void Store::removeWidget(const QString &widget)
{
    placed.removeIf([&widget](const Placement &p) { return p.widget == widget; });
}

Placement *Store::find(const QString &id)
{
    for (Placement &p : placed)
        if (p.id == id) return &p;
    return nullptr;
}

} // namespace zirah::widgets
