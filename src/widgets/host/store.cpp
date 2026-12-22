#include "store.h"
#include "zwidget.h"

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
        ad.file = e.value(QStringLiteral("file")).toString().left(120);
        ad.when = e.value(QStringLiteral("when")).toString().left(10);
        added.insert(it.key(), ad);
    }
    scripts = o.value(QStringLiteral("scripts")).toBool(false);
}

bool Store::save() const
{
    QJsonArray p;
    for (const Placement &pl : placed)
        p << QJsonObject{{QStringLiteral("id"), pl.id}, {QStringLiteral("widget"), pl.widget}, {QStringLiteral("screen"), pl.screen},
                         {QStringLiteral("x"), pl.x}, {QStringLiteral("y"), pl.y}};
    QJsonObject a;
    for (auto it = added.begin(); it != added.end(); ++it)
        a.insert(it.key(), QJsonObject{{QStringLiteral("title"), it->title}, {QStringLiteral("reads"), QJsonArray::fromStringList(it->reads)},
                                       {QStringLiteral("online"), QJsonArray::fromStringList(it->online)},
                                       {QStringLiteral("file"), it->file}, {QStringLiteral("when"), it->when}});
    const QJsonObject o{{QStringLiteral("version"), 1}, {QStringLiteral("placed"), p}, {QStringLiteral("added"), a}, {QStringLiteral("scripts"), scripts}};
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
