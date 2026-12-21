// SPDX-License-Identifier: GPL-3.0-or-later
#include "visits.h"

#include "friendwire.h"
#include "language.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>

#include <algorithm>

namespace friendhelp
{
namespace
{
constexpr int kMaxRows = 200, kMaxParts = 200, kMaxVisits = 100, kMaxWord = 120;
constexpr qint64 kKept = 30LL * 24 * 3600;

QString clock(qint64 at) { return zirah::language::date(QDateTime::fromSecsSinceEpoch(at), QStringLiteral("hh:mm")); }

QString word(const QJsonValue &v)
{
    QString s = v.toString().simplified().left(kMaxWord);
    return friendwire::plainWords(s, kMaxWord) ? s : QString();
}
}

void Visit::part(const QString &kind, qint64 at)
{
    if (!parts.isEmpty() && parts.last().kind == kind) return;
    if (!parts.isEmpty() && parts.last().from == at) parts.removeLast();
    if (parts.size() < kMaxParts) parts << VisitPart{kind, at};
}

namespace
{
bool ending(const QString &what) { return what == u"stop" || what == u"left" || what == u"lost" || what == u"crash"; }
}

bool Visit::over() const { return !marks.isEmpty() && ending(marks.last().what); }

void Visit::mark(const QString &what, qint64 at)
{
    if (ending(what) && marks.size() >= kMaxParts) marks.removeLast();   // (how it ended always fits)
    if (marks.size() < kMaxParts) marks << VisitMark{at, what};
}

void Visit::row(const VisitRow &r)
{
    // The same thing changed again and again (a slider, trying out looks) is one
    // line, unless somebody else or something else came between
    if (r.what == u"set" && !rows.isEmpty()) {
        VisitRow &last = rows.last();
        if (last.what == u"set" && last.words.value(0) == r.words.value(0) && last.friends == r.friends && !last.wasBack && r.at - last.at < 60) {
            last.words[2] = r.words.value(2);
            last.at = r.at;
            if (last.words[1] == last.words[2]) rows.removeLast();
            return;
        }
    }
    if (rows.size() < kMaxRows) rows << r;
}

int Visit::files() const { return int(std::count_if(rows.begin(), rows.end(), [](const VisitRow &r) { return r.what == u"file"; })); }
int Visit::changes() const { return int(std::count_if(rows.begin(), rows.end(), [](const VisitRow &r) { return r.what == u"set"; })); }

QJsonObject Visit::json() const
{
    QJsonArray p, m, r;
    for (const VisitPart &x : parts) p << QJsonObject{{"kind", x.kind}, {"from", x.from}};
    for (const VisitMark &x : marks) m << QJsonObject{{"what", x.what}, {"at", x.at}};
    for (const VisitRow &x : rows) {
        QJsonObject o{{"at", x.at}, {"who", x.friends ? "friend" : "me"}, {"what", x.what}, {"words", QJsonArray::fromStringList(x.words)}};
        if (!x.back.isEmpty()) o.insert(QStringLiteral("back"), x.back);
        if (x.covered) o.insert(QStringLiteral("covered"), true);
        if (x.wasBack) o.insert(QStringLiteral("wasBack"), true);
        r << o;
    }
    QJsonObject o{{"id", id}, {"name", name}, {"start", start}, {"end", end}, {"near", near}, {"parts", p}, {"marks", m}, {"rows", r}};
    if (!window.isEmpty()) o.insert(QStringLiteral("window"), window);
    return o;
}

bool Visit::read(const QJsonObject &o, Visit *v)
{
    static const QSet<QString> kinds{"see", "point", "use", "pause"}, whats{"in", "use", "mine", "pause", "on", "stop", "left", "lost", "crash"},
        rowWhats{"opened", "set", "printed", "file"};
    Visit out;
    out.id = o[u"id"].toString();
    out.name = o[u"name"].toString();
    out.start = qint64(o[u"start"].toDouble());
    out.end = qint64(o[u"end"].toDouble());
    out.near = o[u"near"].toBool();
    out.window = word(o[u"window"]);
    bool idFine = !out.id.isEmpty() && out.id.size() <= 40;
    for (QChar c : out.id) idFine = idFine && ((c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'z') || c == u'-');
    if (!idFine || !friendwire::goodName(out.name) || out.start <= 0 || out.end < out.start || out.end - out.start > 48 * 3600) return false;
    for (const QJsonValue &x : o[u"parts"].toArray()) {
        const VisitPart p{x[u"kind"].toString(), qint64(x[u"from"].toDouble())};
        if (kinds.contains(p.kind) && p.from >= out.start && p.from <= out.end && out.parts.size() < kMaxParts) out.parts << p;
    }
    for (const QJsonValue &x : o[u"marks"].toArray()) {
        const VisitMark m{qint64(x[u"at"].toDouble()), x[u"what"].toString()};
        if (whats.contains(m.what) && m.at >= out.start && m.at <= out.end && out.marks.size() < kMaxParts) out.marks << m;
    }
    for (const QJsonValue &x : o[u"rows"].toArray()) {
        VisitRow r;
        r.at = qint64(x[u"at"].toDouble());
        r.friends = x[u"who"].toString() == u"friend";
        r.what = x[u"what"].toString();
        for (const QJsonValue &w : x[u"words"].toArray()) r.words << word(w);
        r.back = x[u"back"].toObject();
        r.covered = x[u"covered"].toBool();
        r.wasBack = x[u"wasBack"].toBool();
        if (!rowWhats.contains(r.what) || r.words.size() != (r.what == u"set" ? 3 : 1) || out.rows.size() >= kMaxRows) continue;
        out.rows << r;
    }
    *v = out;
    return true;
}

QString Visit::settingName(const QString &key)
{
    if (key == u"theme") return tr("Theme");
    if (key == u"dark") return tr("Dark look");
    if (key == u"nightLight") return tr("Night light");
    if (key == u"reduceMotion") return tr("Less motion");
    if (key == u"reduceTransparency") return tr("Nothing see-through");
    if (key == u"doNotDisturb") return tr("Do not disturb");
    if (key == u"dockPosition") return tr("Where the dock is");
    if (key == u"topBarSize") return tr("Size of the top bar");
    if (key == u"textSize") return tr("Text size");
    if (key == u"printer") return tr("The printer that’s used first");
    return key;
}

QString Visit::valueName(const QString &key, const QString &value)
{
    if (value.isEmpty()) return tr("none");
    if (key == u"theme" || key == u"printer") return value;
    if (value == u"on") return tr("on");
    if (value == u"off") return tr("off");
    if (value == u"bottom") return tr("at the bottom");
    if (value == u"left") return tr("on the left");
    if (value == u"right") return tr("on the right");
    if (value == u"Compact") return tr("Compact");
    if (value == u"Standard") return tr("Standard");
    if (value == u"Small") return tr("Small");
    if (value == u"Default") return tr("Default");
    if (value == u"Large") return tr("Large");
    if (value == u"Larger") return tr("Larger");
    return value;
}

QString Visit::rowText(const VisitRow &r) const
{
    const QString a = r.words.value(0);
    if (r.what == u"opened") return r.friends ? tr("%1 opened %2").arg(name, a) : tr("You opened %1").arg(a);
    if (r.what == u"printed") return r.friends ? tr("%1 printed “%2”").arg(name, a) : tr("You printed “%1”").arg(a);
    if (r.what == u"file") return tr("%1 gave you “%2”. It’s in Downloads").arg(name, a);
    const QString from = valueName(a, r.words.value(1)), to = valueName(a, r.words.value(2));
    return r.friends ? tr("%1 changed “%2” from %3 to %4").arg(name, settingName(a), from, to) : tr("You changed “%1” from %2 to %3").arg(settingName(a), from, to);
}

QVariantMap Visit::view() const
{
    const double length = double(std::max<qint64>(1, end - start));
    const auto where = [&](qint64 at) { return std::clamp(double(at - start) / length, 0.0, 1.0); };
    QVariantList spans, m, r;
    qint64 used = 0;
    for (int i = 0; i < parts.size(); ++i) {
        const qint64 to = i + 1 < parts.size() ? parts[i + 1].from : end;
        if (parts[i].kind == u"use") used += to - parts[i].from;
        const double a = i == 0 ? 0 : where(parts[i].from), b = i + 1 < parts.size() ? where(to) : 1;
        if (b > a) spans << QVariantMap{{"kind", parts[i].kind == u"see" ? QStringLiteral("point") : parts[i].kind}, {"from", a}, {"to", b}};
    }
    for (const VisitMark &x : marks) {
        const QString t = clock(x.at);
        QString text;
        if (x.what == u"in") text = tr("%1 you let %2 in").arg(t, name);
        else if (x.what == u"use") text = tr("%1 you let %2 use it").arg(t, name);
        else if (x.what == u"mine") text = tr("%1 it was yours alone again").arg(t);
        else if (x.what == u"pause") text = tr("%1 you paused").arg(t);
        else if (x.what == u"on") text = tr("%1 you went on").arg(t);
        else if (x.what == u"stop") text = tr("%1 you pressed Stop").arg(t);
        else if (x.what == u"left") text = tr("%1 %2 left").arg(t, name);
        else if (x.what == u"crash") text = tr("%1 the desktop stopped by itself, and the visit ended").arg(t);
        else text = tr("%1 the connection was lost").arg(t);
        m << QVariantMap{{"at", where(x.at)}, {"text", text}};
    }
    for (int i = 0; i < rows.size(); ++i) {
        const VisitRow &x = rows[i];
        r << QVariantMap{{"n", i}, {"at", clock(x.at)}, {"who", x.friends || x.what == u"file" ? "friend" : "me"}, {"text", rowText(x)},
                         {"note", x.covered ? tr("It was covered") : QString()}, {"changed", x.what == u"set"}, {"file", x.what == u"file"},
                         {"back", !x.back.isEmpty() && !x.wasBack}, {"wasBack", x.wasBack}};
    }
    return {{"id", id}, {"name", name}, {"start", start}, {"end", end}, {"minutes", int(std::max<qint64>(1, (end - start + 30) / 60))},
            {"used", int((used + 59) / 60)}, {"changes", changes()}, {"files", files()}, {"near", near}, {"window", window}, {"spans", spans}, {"marks", m}, {"rows", r}};
}

// ---- the book ----------------------------------------------------------------

QString VisitBook::path() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/friend/visits.json"); }

QList<Visit> VisitBook::load(qint64 now)
{
    QFile f(path());
    if (!f.open(QIODevice::ReadOnly)) return {};
    QList<Visit> out;
    for (const QJsonValue &x : QJsonDocument::fromJson(f.read(8 << 20)).object()[u"visits"].toArray()) {
        Visit v;
        if (out.size() < kMaxVisits && Visit::read(x.toObject(), &v) && now - v.end < kKept) out << v;
    }
    std::stable_sort(out.begin(), out.end(), [](const Visit &a, const Visit &b) { return a.start > b.start; });
    return out;
}

void VisitBook::finish(qint64 now)
{
    for (Visit v : load(now)) {
        if (v.over()) continue;
        v.mark(QStringLiteral("crash"), v.end);
        save(v, now);
    }
}

bool VisitBook::save(const Visit &v, qint64 now)
{
    QList<Visit> all = load(now);
    const auto it = std::find_if(all.begin(), all.end(), [&](const Visit &x) { return x.id == v.id; });
    if (it != all.end()) *it = v;
    else all.prepend(v);
    if (all.size() > kMaxVisits) all.resize(kMaxVisits);
    QJsonArray list;
    for (const Visit &x : std::as_const(all)) list << x.json();
    const QString dir = QFileInfo(path()).path();
    if (!QDir().mkpath(dir)) return false;
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QSaveFile f(path());
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return f.write(QJsonDocument(QJsonObject{{"visits", list}}).toJson(QJsonDocument::Compact)) > 0 && f.commit();
}
}
