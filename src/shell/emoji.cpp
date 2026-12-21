#include "emoji.h"

#include "clipwatch.h"
#include "shell.h"
#include "typing.h"

#include <QDateTime>
#include <QDebug>
#include <QJSEngine>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>

namespace {
EmojiPicker *s_instance = nullptr;
// The five skin tones (Fitzpatrick modifiers), 1 light … 5 dark
const char32_t kTones[] = {0x1F3FB, 0x1F3FC, 0x1F3FD, 0x1F3FE, 0x1F3FF};

QString recentPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/emoji.json");
}
}   // namespace

EmojiPicker::EmojiPicker(QObject *parent) : QObject(parent)
{
    s_instance = this;
    load();
    loadRecent();
}

EmojiPicker *EmojiPicker::instance()
{
    return s_instance;
}

EmojiPicker *EmojiPicker::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance) new EmojiPicker();
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

void EmojiPicker::load()
{
    QFile f(QStringLiteral(":/zirah/emoji/emoji.json"));
    if (!f.open(QIODevice::ReadOnly)) {
        qWarning() << "zirah-shell: emoji: no list";
        return;
    }
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    for (const QString &tab : {QStringLiteral("emoji"), QStringLiteral("kaomoji"), QStringLiteral("symbols")}) {
        QVariantList groups;
        for (const QJsonValue &g : o.value(tab).toArray()) {
            const QJsonObject go = g.toObject();
            QVariantList items;
            for (const QJsonValue &it : go.value(QStringLiteral("items")).toArray()) {
                const QJsonArray a = it.toArray();
                const QString e = a.at(0).toString();
                const bool tone = a.size() > 2 && a.at(2).toInt() == 1;
                if (tone) m_takesTone.insert(e, true);
                items.append(QVariantMap{{"e", e}, {"n", a.at(1).toString()}, {"tone", tone},
                                         {"k", a.size() > 3 ? a.at(3).toString() : QString()}});
            }
            groups.append(QVariantMap{{"name", go.value(QStringLiteral("name")).toString()},
                                      {"icon", go.value(QStringLiteral("icon")).toString()}, {"items", items}});
        }
        m_data.insert(tab, groups);
    }
}

int EmojiPicker::tone() const
{
    ShellController *c = ShellController::instance();
    return c ? qBound(0, c->prefs().value(QStringLiteral("emoji.tone")).toInt(), 5) : 0;
}

void EmojiPicker::setTone(int tone)
{
    if (ShellController *c = ShellController::instance()) c->setPref(QStringLiteral("emoji.tone"), qBound(0, tone, 5));
    emit listChanged();
}

QString EmojiPicker::withTone(const QString &e, bool takesTone) const
{
    const int t = tone();
    if (!takesTone || t == 0) return e;
    // The tone goes after the first character (people, hands)
    const QList<uint> cps = e.toUcs4();
    if (cps.isEmpty()) return e;
    QList<uint> out{cps.first(), uint(kTones[t - 1])};
    for (int i = 1; i < cps.size(); ++i)
        if (cps.at(i) != 0xFE0F) out.append(cps.at(i));   // the tone replaces the emoji style selector
    return QString::fromUcs4(reinterpret_cast<const char32_t *>(out.constData()), out.size());
}

QVariantList EmojiPicker::groups() const
{
    QVariantList out;
    for (const QVariant &g : m_data.value(m_tab)) {
        QVariantMap gm = g.toMap();
        if (m_tab == QLatin1String("emoji") && tone() != 0) {
            QVariantList items;
            for (const QVariant &it : gm.value(QStringLiteral("items")).toList()) {
                QVariantMap im = it.toMap();
                im.insert(QStringLiteral("e"), withTone(im.value(QStringLiteral("e")).toString(), im.value(QStringLiteral("tone")).toBool()));
                items.append(im);
            }
            gm.insert(QStringLiteral("items"), items);
        }
        out.append(gm);
    }
    return out;
}

QVariantList EmojiPicker::search(const QString &words) const
{
    const QStringList parts = words.toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.isEmpty()) return {};
    // Best first: the name itself, a name that starts with it, a whole word
    // of the name, then anything that contains every word typed
    QList<QPair<int, QVariantMap>> found;
    const QString first = parts.first();
    for (const QVariant &g : m_data.value(m_tab)) {
        for (const QVariant &it : g.toMap().value(QStringLiteral("items")).toList()) {
            QVariantMap im = it.toMap();
            const QString name = im.value(QStringLiteral("n")).toString().toLower();
            const QString hay = name + QLatin1Char(' ') + im.value(QStringLiteral("k")).toString().toLower() + QLatin1Char(' ')
                                + g.toMap().value(QStringLiteral("name")).toString().toLower();
            bool all = true;
            for (const QString &p : parts) all = all && hay.contains(p);
            if (!all) continue;
            const QStringList nameWords = name.split(QRegularExpression(QStringLiteral("[^\\p{L}\\p{N}]+")), Qt::SkipEmptyParts);
            const int score = name == words.toLower().trimmed() ? 0 : name.startsWith(first) ? 1 : nameWords.contains(first) ? 2 : 3;
            if (m_tab == QLatin1String("emoji"))
                im.insert(QStringLiteral("e"), withTone(im.value(QStringLiteral("e")).toString(), im.value(QStringLiteral("tone")).toBool()));
            found.append({score, im});
        }
    }
    std::stable_sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    QVariantList out;
    for (const auto &f : found) {
        out.append(f.second);
        if (out.size() >= 60) break;
    }
    return out;
}

QVariantList EmojiPicker::recent() const
{
    // Used often and lately: count, then how recent
    QList<Used> used = m_used;
    std::sort(used.begin(), used.end(), [](const Used &a, const Used &b) {
        return a.count != b.count ? a.count > b.count : a.last > b.last;
    });
    QVariantList out;
    for (const Used &u : used) {
        if (out.size() >= 16) break;
        out.append(QVariantMap{{"e", withTone(u.text, m_takesTone.value(u.text))}, {"n", u.name}});
    }
    return out;
}

void EmojiPicker::setTab(const QString &tab)
{
    if (tab == m_tab || !m_data.contains(tab)) return;
    m_tab = tab;
    emit openChanged();
    emit listChanged();
}

void EmojiPicker::toggle()
{
    m_open = !m_open;
    emit openChanged();
}

void EmojiPicker::close()
{
    if (!m_open) return;
    m_open = false;
    emit openChanged();
}

void EmojiPicker::pick(const QString &text, const QString &name)
{
    close();
    if (text.isEmpty()) return;
    // Remember the emoji without its tone (the tone is the person's choice)
    if (m_tab == QLatin1String("emoji")) {
        QString base = text;
        for (char32_t t : kTones) base.remove(QString::fromUcs4(&t, 1));
        bool found = false;
        for (Used &u : m_used) {
            if (u.text == base || withTone(u.text, true) == text) { ++u.count; u.last = QDateTime::currentSecsSinceEpoch(); found = true; break; }
        }
        if (!found) m_used.append({m_takesTone.contains(base) ? base : text, name, 1, QDateTime::currentSecsSinceEpoch()});
        if (m_used.size() > 60) {
            std::sort(m_used.begin(), m_used.end(), [](const Used &a, const Used &b) { return a.last > b.last; });
            m_used = m_used.mid(0, 60);
        }
        saveRecent();
        emit listChanged();
    }
    Typing *typing = Typing::instance();
    ClipboardWatch *watch = ClipboardWatch::instance();
    if (!typing) return;
    typing->insert(text, [typing, watch, text] {
        // No text box: by the clipboard, then the copy before comes back
        if (!watch) return;
        const QHash<QString, QByteArray> before = watch->lastData();
        watch->setText(text, QStringLiteral("emoji"));
        typing->pasteKeys(150);
        if (!before.isEmpty())
            QTimer::singleShot(1500, watch, [watch, before] { watch->setData(before, QStringLiteral("restore")); });
    });
}

void EmojiPicker::clearRecent()
{
    m_used.clear();
    saveRecent();
    emit listChanged();
}

void EmojiPicker::loadRecent()
{
    QFile f(recentPath());
    if (!f.open(QIODevice::ReadOnly)) return;
    for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array()) {
        const QJsonObject o = v.toObject();
        m_used.append({o.value(QStringLiteral("e")).toString(), o.value(QStringLiteral("n")).toString(),
                       o.value(QStringLiteral("count")).toInt(), qint64(o.value(QStringLiteral("last")).toDouble())});
    }
}

void EmojiPicker::saveRecent()
{
    QJsonArray list;
    for (const Used &u : m_used) list.append(QJsonObject{{"e", u.text}, {"n", u.name}, {"count", u.count}, {"last", double(u.last)}});
    QDir().mkpath(QFileInfo(recentPath()).absolutePath());
    QSaveFile f(recentPath());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(list).toJson(QJsonDocument::Compact));
        f.commit();
    }
}
