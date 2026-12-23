// The host's side of keys for widgets (src/widgets/CONTRACT.md, "Keys for
// widgets"): which keys a widget may use, getting them from the keyring for
// its courier, the key card, what widgets.json keeps about their use, and
// Control Panel's preview couriers. A key goes from the keyring to a
// courier's stdin and nowhere else: never into a log, widgets.json, a line
// to a widget or the shell, or the bus.
#include "children.h"
#include "host.h"
#include "zwidget.h"
#include "opener.h"

#include <QUuid>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

#include <memory>
#include <sys/socket.h>
#include <unistd.h>

namespace zirah::widgets {

using zirah::widgetnet::KeySpec;

namespace {
QString howWords(const KeySpec &k)
{
    switch (k.how) {
    case KeySpec::Bearer: return QStringLiteral("Authorization: Bearer");
    case KeySpec::Query: return QStringLiteral("?") + k.name;
    case KeySpec::Header: return k.name;
    }
    return {};
}
} // namespace

QList<KeySpec> Host::keySpecsOf(const QString &widget) const
{
    if (widget.startsWith(QLatin1String("shared/"))) {
        // What was agreed when it was added, never what its files say now
        const Added a = m_store.added.value(widget);
        return zirah::widgetnet::parseKeys(a.keys, a.online);
    }
    if (widget.startsWith(QLatin1String("own/"))) {
        QFile f(dirOf(widget) + QStringLiteral("/widget.qml"));
        if (!f.open(QIODevice::ReadOnly)) return {};
        const zwidget::Lists l = zwidget::scan(QString::fromUtf8(f.read(256 * 1024)));
        return zirah::widgetnet::parseKeys(l.keys, l.online);
    }
    return {};
}

bool Host::isKey(const QString &text) const { return !zirah::widgetnet::cleanKey(text).isEmpty(); }

// The id a widget's keyring items carry (Store::keyIds); a new one when
// `create` and it has none yet
QString Host::keyIdOf(const QString &widget, bool create)
{
    QString id = m_store.keyIds.value(widget);
    if (id.isEmpty() && create && Store::isWidgetId(widget)) {
        id = QUuid::createUuid().toString(QUuid::Id128);
        m_store.keyIds.insert(widget, id);
        m_store.save();
    }
    return id;
}

// Every key of a widget from the keyring, then done(keys, the sites with none)
void Host::fetchKeys(const QString &widget, Fetched done)
{
    const QList<KeySpec> specs = keySpecsOf(widget);
    if (specs.isEmpty()) return done({}, {});
    const QString id = keyIdOf(widget, false);
    if (id.isEmpty()) {
        // (never given a key: nothing to ask the keyring)
        QList<QPair<KeySpec, QByteArray>> none;
        QStringList missing;
        for (const KeySpec &spec : specs) {
            none << qMakePair(spec, QByteArray());
            missing << spec.host;
        }
        return done(none, missing);
    }
    struct Gathered {
        QList<QPair<KeySpec, QByteArray>> keys;
        QStringList missing;
        int left = 0;
    };
    auto g = std::make_shared<Gathered>();
    g->left = int(specs.size());
    for (const KeySpec &spec : specs) {
        m_keyBox->get(widget, id, spec.host, [this, g, spec, widget, done](int code, QByteArray key) {
            QByteArray clean = code == 0 ? zirah::widgetnet::cleanKey(QString::fromLatin1(key)) : QByteArray();
            wipe(key);
            if (clean.isEmpty()) {
                g->missing << spec.host;
                // Gone from the keyring (removed in another way): so is what was shown about it
                if (code == 4 && m_store.keys.value(widget).contains(spec.host) && !m_store.keys.value(widget).value(spec.host).set.isEmpty()) {
                    KeyUse &u = m_store.keys[widget][spec.host];
                    u.set.clear();
                    u.ending.clear();
                    m_store.save();
                }
            }
            g->keys << qMakePair(spec, clean);
            wipe(clean);
            if (--g->left == 0) {
                done(g->keys, g->missing);
                for (auto &k : g->keys) wipe(k.second);
            }
        });
    }
}

// A widget's keys to every placement's courier, and its face's state
void Host::loadKeys(const QString &widget)
{
    fetchKeys(widget, [this, widget](const QList<QPair<KeySpec, QByteArray>> &keys, const QStringList &missing) {
        m_missing.insert(widget, missing);
        for (WalledWidget *w : std::as_const(m_walled))
            if (w && w->setup().widget == widget && w->hasKeys()) w->setKeys(keys);
        keyStatesOf(widget, missing);
    });
}

void Host::keyStatesOf(const QString &widget, const QStringList &missing)
{
    QString state, host;
    const QList<KeySpec> specs = keySpecsOf(widget);
    for (const KeySpec &k : specs)
        if (missing.contains(k.host)) {
            state = QStringLiteral("missing");
            host = k.host;
            break;
        }
    if (state.isEmpty())
        for (const KeySpec &k : specs)
            if (m_store.keys.value(widget).value(k.host).refused) {
                state = QStringLiteral("refused");
                host = k.host;
                break;
            }
    if (host.isEmpty() && !specs.isEmpty()) host = specs.first().host;
    for (WalledWidget *w : std::as_const(m_walled))
        if (w && w->setup().widget == widget && w->hasKeys()) w->keyState(state, host);
}

void Host::keyUsed(const QString &widget, const QString &host, int status)
{
    KeyUse &u = m_store.keys[widget][host];
    u.count(QDateTime::currentDateTime());
    if (u.refused && status >= 200 && status < 300) {
        u.refused = false;
        keyStatesOf(widget, m_missing.value(widget));
    }
    if (!m_usageSave.isActive()) m_usageSave.start();
}

void Host::keyNeeded(const QString &widget, const QString &host, const QString &why)
{
    if (why == QLatin1String("refused")) {
        KeyUse &u = m_store.keys[widget][host];
        if (!u.refused) {
            u.refused = true;
            m_store.save();
            emit changed();
        }
    } else if (!m_missing.value(widget).contains(host)) {
        m_missing[widget] << host;
    }
    keyStatesOf(widget, m_missing.value(widget));
}

void Host::keyAsked(const QString &widget)
{
    // (asked by the widget itself: no other widget's key is offered)
    const QList<KeySpec> specs = keySpecsOf(widget);
    for (const KeySpec &k : specs)
        if (m_missing.value(widget).contains(k.host)) return askKey(widget, k.host, true);
    for (const KeySpec &k : specs)
        if (m_store.keys.value(widget).value(k.host).refused) return askKey(widget, k.host, true);
    if (!specs.isEmpty()) askKey(widget, specs.first().host, true);
}

void Host::askKey(const QString &widget, const QString &host, bool byWidget)
{
    if (!Store::isWidgetId(widget) || dirOf(widget).isEmpty()) return;
    const QList<KeySpec> specs = keySpecsOf(widget);
    const auto it = std::find_if(specs.begin(), specs.end(), [&host](const KeySpec &k) { return k.host == host; });
    if (it == specs.end()) return;
    // Another widget with a key for the same site, sent the same way, may
    // lend it (copied: P3); only when the person asked from Control Panel,
    // never when the widget asked (a widget can make its own site refuse)
    QVariantList reuse;
    if (!byWidget)
        for (auto w = m_store.keys.begin(); w != m_store.keys.end(); ++w) {
            if (w.key() == widget || w->value(host).set.isEmpty() || dirOf(w.key()).isEmpty()) continue;
            const QList<KeySpec> theirs = keySpecsOf(w.key());
            const bool same = std::any_of(theirs.begin(), theirs.end(), [&it](const KeySpec &k) {
                return k.host == it->host && k.how == it->how && k.name == it->name;
            });
            if (same) reuse << QVariantMap{{QStringLiteral("widget"), w.key()}, {QStringLiteral("title"), titleOf(w.key())}};
        }
    m_keyCard = {{QStringLiteral("widget"), widget}, {QStringLiteral("title"), titleOf(widget)}, {QStringLiteral("host"), host},
                 {QStringLiteral("how"), int(it->how)}, {QStringLiteral("header"), howWords(*it)}, {QStringLiteral("link"), it->link},
                 {QStringLiteral("reuse"), reuse}, {QStringLiteral("changing"), !m_store.keys.value(widget).value(host).set.isEmpty()},
                 {QStringLiteral("screen"), primaryScreen()}};
    emit keyCardChanged();
}

void Host::cancelKey()
{
    if (m_keyCard.isEmpty()) return;
    m_keyCard.clear();
    emit keyCardChanged();
}

void Host::openKeyLink(const QString &link)
{
    QStringList shown{m_keyCard.value(QStringLiteral("link")).toString()};
    for (const QVariant &k : m_card.value(QStringLiteral("keys")).toList()) shown << k.toMap().value(QStringLiteral("link")).toString();
    if (link.isEmpty() || !shown.contains(link)) return;
    const QUrl u(link, QUrl::StrictMode);
    if (!u.isValid() || u.scheme() != QLatin1String("https")) return;
    QString app = zirah::defaultAppForType(QStringLiteral("x-scheme-handler/https"));
    if (app.isEmpty()) app = QStringLiteral("firefox-esr");
    const QStringList argv = zirah::appCommand(app, u.toString(QUrl::FullyEncoded));
    if (!argv.isEmpty()) zirah::launchDetached(argv, app);
}

void Host::keyKept(const QString &widget, const QString &host, const QString &ending, bool ok)
{
    if (!ok) {
        if (m_keyCard.value(QStringLiteral("widget")).toString() == widget) {
            m_keyCard.insert(QStringLiteral("busy"), false);
            m_keyCard.insert(QStringLiteral("error"), tr("Zirah couldn’t keep the key in your keyring."));
            emit keyCardChanged();
        }
        return;
    }
    KeyUse &u = m_store.keys[widget][host];
    u.set = QDate::currentDate().toString(Qt::ISODate);
    u.ending = ending;
    u.refused = false;
    m_store.save();
    if (m_keyCard.value(QStringLiteral("widget")).toString() == widget && m_keyCard.value(QStringLiteral("host")).toString() == host) {
        m_keyCard.clear();
        emit keyCardChanged();
    }
    loadKeys(widget);
    emit changed();
}

void Host::saveKey(const QString &text)
{
    const QString widget = m_keyCard.value(QStringLiteral("widget")).toString(), host = m_keyCard.value(QStringLiteral("host")).toString();
    if (widget.isEmpty() || m_keyCard.value(QStringLiteral("busy")).toBool()) return;
    QByteArray key = zirah::widgetnet::cleanKey(text);
    if (key.isEmpty()) {
        m_keyCard.insert(QStringLiteral("error"), tr("That doesn’t look like a key: paste it again."));
        emit keyCardChanged();
        return;
    }
    m_keyCard.insert(QStringLiteral("busy"), true);
    m_keyCard.remove(QStringLiteral("error"));
    emit keyCardChanged();
    const QString ending = zirah::widgetnet::endingOf(key);
    const QString label = tr("Widget key: %1 (%2)").arg(titleOf(widget), host);
    m_keyBox->put(widget, keyIdOf(widget, true), host, label, key, [this, widget, host, ending](bool ok) { keyKept(widget, host, ending, ok); });
    wipe(key);
}

void Host::reuseKey(const QString &fromWidget)
{
    const QString widget = m_keyCard.value(QStringLiteral("widget")).toString(), host = m_keyCard.value(QStringLiteral("host")).toString();
    if (widget.isEmpty() || fromWidget == widget || !Store::isWidgetId(fromWidget) || m_store.keys.value(fromWidget).value(host).set.isEmpty()) return;
    // only one the card offered
    const QVariantList offered = m_keyCard.value(QStringLiteral("reuse")).toList();
    if (!std::any_of(offered.begin(), offered.end(), [&fromWidget](const QVariant &v) { return v.toMap().value(QStringLiteral("widget")).toString() == fromWidget; }))
        return;
    m_keyCard.insert(QStringLiteral("busy"), true);
    emit keyCardChanged();
    const QString label = tr("Widget key: %1 (%2)").arg(titleOf(widget), host);
    const QString fromId = keyIdOf(fromWidget, false);
    if (fromId.isEmpty()) return keyKept(widget, host, {}, false);
    m_keyBox->get(fromWidget, fromId, host, [this, widget, host, label](int code, QByteArray key) {
        QByteArray clean = code == 0 ? zirah::widgetnet::cleanKey(QString::fromLatin1(key)) : QByteArray();
        wipe(key);
        if (clean.isEmpty()) return keyKept(widget, host, {}, false);
        const QString ending = zirah::widgetnet::endingOf(clean);
        m_keyBox->put(widget, keyIdOf(widget, true), host, label, clean, [this, widget, host, ending](bool ok) { keyKept(widget, host, ending, ok); });
        wipe(clean);
    });
}

void Host::removeKey(const QString &widget, const QString &host)
{
    if (!Store::isWidgetId(widget) || !zirah::widgetnet::isHostName(host)) return;
    m_keyBox->remove(widget, keyIdOf(widget, false), host, [this, widget, host](bool) {
        if (m_store.keys.contains(widget)) {
            m_store.keys[widget].remove(host);
            if (m_store.keys.value(widget).isEmpty()) m_store.keys.remove(widget);
        }
        m_store.save();
        loadKeys(widget);
        emit changed();
    });
}

// Removing a widget removes its keys
void Host::forgetKeys(const QString &widget)
{
    // Its id goes at once (a widget of that name later gets a new one and
    // never finds these items); the items themselves are kept in
    // widgets.json's "forget" until the keyring has said they're gone (it
    // may be locked, or not answer): tried again at the next start
    const QString id = m_store.keyIds.take(widget);
    if (!id.isEmpty()) {
        const QPair<QString, QString> f{widget, id};
        if (!m_store.forget.contains(f)) m_store.forget << f;
        m_keyBox->remove(widget, id, {}, [this, f](bool ok) {
            if (ok && m_store.forget.removeAll(f)) m_store.save();
        });
    }
    m_store.keys.remove(widget);
    m_missing.remove(widget);
    if (m_keyCard.value(QStringLiteral("widget")).toString() == widget) cancelKey();
}

// A widget whose folder went another way (an own one deleted in Files):
// its keys go too, so one made again under that name starts without them.
// Only a folder that's gone counts (not a widget.qml being saved again),
// and nothing of the own widgets while their folder isn't there at all
void Host::forgetGoneKeys()
{
    const bool ownThere = QFileInfo(Store::ownDir()).isDir();
    const QStringList had = m_store.keyIds.keys();
    bool any = false;
    for (const QString &widget : had) {
        bool gone = false;
        if (widget.startsWith(QLatin1String("own/")))
            gone = ownThere && !QFileInfo(Store::ownDir() + u'/' + widget.mid(4)).exists();
        else if (widget.startsWith(QLatin1String("shared/")))
            gone = !m_store.added.contains(widget);
        if (gone) {
            forgetKeys(widget);
            any = true;
        }
    }
    if (any) m_store.save();
}

void Host::retryForget()
{
    const QList<QPair<QString, QString>> forget = m_store.forget;
    for (const auto &f : forget)
        m_keyBox->remove(f.first, f.second, {}, [this, f](bool ok) {
            if (ok && m_store.forget.removeAll(f)) m_store.save();
        });
}

QString Host::keysOf(const QString &widget) const
{
    QJsonArray out;
    const QDate today = QDate::currentDate();
    for (const KeySpec &k : keySpecsOf(widget)) {
        const KeyUse u = m_store.keys.value(widget).value(k.host);
        const bool set = !u.set.isEmpty() && !m_missing.value(widget).contains(k.host);
        QJsonArray days;
        int week = 0;
        for (int n : u.week(today)) {
            days << n;
            week += n;
        }
        const QString how = k.how == KeySpec::Bearer ? QStringLiteral("bearer") : k.how == KeySpec::Query ? QStringLiteral("query") : QStringLiteral("header");
        out << QJsonObject{{QStringLiteral("host"), k.host}, {QStringLiteral("how"), how}, {QStringLiteral("name"), k.name},
                           {QStringLiteral("link"), k.link}, {QStringLiteral("set"), set}, {QStringLiteral("since"), u.set},
                           {QStringLiteral("ending"), set ? u.ending : QString()},
                           {QStringLiteral("state"), !set ? QStringLiteral("missing") : u.refused ? QStringLiteral("refused") : QStringLiteral("ok")},
                           {QStringLiteral("days"), days}, {QStringLiteral("week"), week}, {QStringLiteral("last"), u.last}};
    }
    return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
}

// Control Panel's live pictures of an own widget: a courier of its own, with
// the widget's keys, a few requests a minute, for three minutes at most
int Host::previewCourier(const QString &widget)
{
    if (!widget.startsWith(QLatin1String("own/")) || dirOf(widget).isEmpty()) return -1;
    const QList<KeySpec> specs = keySpecsOf(widget);
    if (specs.isEmpty()) return -1;
    m_previews.removeIf([](const QPointer<QProcess> &p) { return !p; });
    if (m_previews.size() >= 2) {
        if (QProcess *old = m_previews.takeFirst()) old->kill();
    }
    QFile f(dirOf(widget) + QStringLiteral("/widget.qml"));
    if (!f.open(QIODevice::ReadOnly)) return -1;
    const zwidget::Lists l = zwidget::scan(QString::fromUtf8(f.read(256 * 1024)));
    int pair[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair) != 0) return -1;
    auto *c = new QProcess(this);
    startWithSocket(c, pair[1]);
    QStringList keyHosts;
    for (const KeySpec &k : specs) keyHosts << k.host;
    c->setProgram(courierProgram());
    c->setArguments({QStringLiteral("--online"), l.online.join(u','), QStringLiteral("--keys"), keyHosts.join(u','), QStringLiteral("--rate"),
                     QStringLiteral("10")});
    connect(c, &QProcess::finished, c, &QObject::deleteLater);
    connect(c, &QProcess::errorOccurred, c, [c](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) c->deleteLater(); });
    // (its "used" lines are counted as the widget's)
    connect(c, &QProcess::readyReadStandardOutput, this, [this, c, widget, keyHosts] {
        const QByteArray out = c->readAllStandardOutput().left(65536);
        for (const QByteArray &line : out.split('\n')) {
            const QJsonObject o = QJsonDocument::fromJson(line).object();
            const QString host = o.value(QStringLiteral("host")).toString();
            if (o.value(QStringLiteral("t")).toString() == QLatin1String("used") && keyHosts.contains(host))
                keyUsed(widget, host, qBound(0, o.value(QStringLiteral("status")).toInt(), 999));
        }
    });
    c->start(QIODevice::ReadWrite);
    ::close(pair[1]);
    QTimer::singleShot(3 * 60 * 1000, c, [c] { c->kill(); });
    m_previews << c;
    QPointer<QProcess> guard(c);
    fetchKeys(widget, [guard](const QList<QPair<KeySpec, QByteArray>> &keys, const QStringList &) {
        if (!guard || guard->state() != QProcess::Running) return;
        QJsonArray list;
        for (const auto &k : keys) {
            const QString how = k.first.how == KeySpec::Bearer ? QStringLiteral("bearer") : k.first.how == KeySpec::Query ? QStringLiteral("query")
                                                                                                                        : QStringLiteral("header");
            list << QJsonObject{{QStringLiteral("host"), k.first.host}, {QStringLiteral("how"), how}, {QStringLiteral("name"), k.first.name},
                                {QStringLiteral("key"), QString::fromLatin1(k.second)}};
        }
        QByteArray line = QJsonDocument(QJsonObject{{QStringLiteral("t"), QStringLiteral("keys")}, {QStringLiteral("keys"), list}}).toJson(QJsonDocument::Compact) + '\n';
        guard->write(line);
        wipe(line);
    });
    return pair[0];
}

} // namespace zirah::widgets
