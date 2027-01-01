#include "phone.h"
#include "buscaller.h"

#include "clipwatch.h"
#include "opener.h"
#include "phonebus.h"
#include "trust.hpp"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

namespace
{
const char *kBridge = "/usr/libexec/zirah-phone-bridge";
}

PhoneLink::PhoneLink(QObject *parent) : QObject(parent)
{
    // Pictures without a phone (the shell's ZIRAH_SHELL_PICTURE): made-up state and cards
    if (const QString sample = qEnvironmentVariable("ZIRAH_PHONE_SAMPLE"); !sample.isEmpty()) {
        QFile f(sample);
        const QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
        m_status = o.value(QLatin1String("status")).toObject().toVariantMap();
        m_cards = o.value(QLatin1String("cards")).toArray().toVariantList();
        m_replying = o.value(QLatin1String("replying")).toString();
        return;
    }
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(phone::bus::kService, phone::bus::kPath, phone::bus::kInterface, QStringLiteral("Changed"), this, SLOT(onChanged()));
    bus.connect(phone::bus::kService, phone::bus::kPath, phone::bus::kInterface, QStringLiteral("Cards"), this, SLOT(onCards()));
    bus.connect(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"), QStringLiteral("org.freedesktop.DBus"),
                QStringLiteral("NameOwnerChanged"), this, SLOT(onOwnerChanged(QString, QString, QString)));
    m_refresh.setSingleShot(true);
    m_refresh.setInterval(250);
    connect(&m_refresh, &QTimer::timeout, this, &PhoneLink::refresh);
    m_cardTimer.setSingleShot(true);
    m_cardTimer.setInterval(150);
    connect(&m_cardTimer, &QTimer::timeout, this, &PhoneLink::fetchCards);
    // After login: the service (started by the session when a phone is linked) and any cards waiting
    QTimer::singleShot(3000, this, [this] { refresh(); fetchCards(); });
}

bool PhoneLink::linked() const
{
    QFile f(QDir::homePath() + QStringLiteral("/.config/zirah/phone.json"));
    if (!f.open(QIODevice::ReadOnly)) return false;
    return !QJsonDocument::fromJson(f.read(1 << 20)).object().value(QLatin1String("phones")).toArray().isEmpty();
}

// The real phone link owns the name: the bridge's own file, unsteered
bool PhoneLink::genuine()
{
#ifdef ZIRAH_PHONE_TESTING
    return true;
#else
    QDBusConnectionInterface *bus = QDBusConnection::sessionBus().interface();
    if (!bus) return false;
    const zirah::BusCaller service = zirah::busCallerOf(QDBusConnection::sessionBus(), phone::bus::kService);
    if (!service.known()) return false;
    if (!zirah_trust::runs(pid_t(service.pid), kBridge)) { qWarning("zirah-shell: org.zirah.Phone (pid %u) isn't %s", service.pid, kBridge); return false; }
    const std::string why = zirah_trust::distrust(pid_t(service.pid), kBridge);
    if (!why.empty()) qWarning("zirah-shell: not showing the phone link's cards: its service %s", why.c_str());
    return why.empty();
#endif
}

void PhoneLink::onChanged() { if (!m_refresh.isActive()) m_refresh.start(); }
void PhoneLink::onCards() { if (!m_cardTimer.isActive()) m_cardTimer.start(); }

void PhoneLink::onOwnerChanged(const QString &name, const QString &, const QString &newOwner)
{
    if (name != phone::bus::kService) return;
    if (newOwner.isEmpty()) {
        m_status.clear();
        m_cards.clear();
        emit statusChanged();
        emit cardsChanged();
        return;
    }
    QTimer::singleShot(800, this, [this] { refresh(); fetchCards(); });
}

void PhoneLink::refresh()
{
    // Nothing linked and nothing running: nothing to show (and nothing started)
    if (!phone::bus::running() && !linked()) {
        if (!m_status.isEmpty()) { m_status.clear(); emit statusChanged(); }
        return;
    }
    phone::bus::call(this, QStringLiteral("Status"), {}, [this](const QJsonValue &v, const QString &err) {
        if (!err.isEmpty() || !genuine()) return;
        m_status = v.toObject().toVariantMap();
        emit statusChanged();
        watchClipboard();
    });
}

// The shared clipboard: copies made here (secrets never come), watched only
// while a linked Android phone shares the clipboard (the user's answer:
// automatic, 4 Dec 2026)
void PhoneLink::watchClipboard()
{
    if (m_watching) return;
    bool want = false;
    for (const QVariant &v : phones()) {
        const QVariantMap p = v.toMap();
        want = want || (p.value(QStringLiteral("kind")).toString() == QLatin1String("android")
                        && p.value(QStringLiteral("shares")).toMap().value(QStringLiteral("clipboard"), true).toBool());
    }
    if (!want) return;
    ClipboardWatch *w = ClipboardWatch::instance();
    if (!w) w = new ClipboardWatch(this);   // (clipboard history makes the same one when it starts)
    connect(w, &ClipboardWatch::copied, this, &PhoneLink::copiedHere);
    m_watching = true;
}

void PhoneLink::fetchCards()
{
    if (!phone::bus::running()) return;
    phone::bus::call(this, QStringLiteral("Cards"), {}, [this](const QJsonValue &v, const QString &err) {
        if (!err.isEmpty() || !genuine()) return;
        QVariantList cards;
        const QJsonArray list = v.toArray();
        for (qsizetype i = list.size() - 1; i >= 0; --i) {   // newest first
            QVariantMap c = list.at(i).toObject().toVariantMap();
            const QString id = c.value(QStringLiteral("id")).toString();
            if (c.value(QStringLiteral("kind")).toString() == QLatin1String("clipboard")) {
                // Onto the clipboard here, once; the card says so without the words
                const QString text = c.take(QStringLiteral("text")).toString();
                if (!m_applied.contains(id)) {
                    m_applied.insert(id);
                    m_before.insert(id, m_lastCopy);
                    if (ClipboardWatch *w = ClipboardWatch::instance(); w && w->ready()) w->setText(text, QStringLiteral("phone"));
                    else if (QClipboard *cb = QGuiApplication::clipboard()) cb->setText(text);
                    m_lastCopy = text;
                }
            }
            cards.append(c);
        }
        m_cards = cards;
        emit cardsChanged();
    });
}

QVariantList PhoneLink::lockCounts() const
{
    QHash<QString, int> n;
    QStringList order;
    for (const QVariant &v : m_cards) {
        const QVariantMap c = v.toMap();
        const QString k = c.value(QStringLiteral("kind")).toString();
        if (k != QLatin1String("text") && k != QLatin1String("note") && k != QLatin1String("missed")) continue;
        const QString p = c.value(QStringLiteral("phoneName")).toString();
        if (!n.contains(p)) order.append(p);
        ++n[p];
    }
    QVariantList out;
    for (const QString &p : std::as_const(order)) out.append(QVariantMap{{QStringLiteral("phone"), p}, {QStringLiteral("count"), n.value(p)}});
    return out;
}

QVariantMap PhoneLink::card(const QString &id) const
{
    for (const QVariant &v : m_cards)
        if (v.toMap().value(QStringLiteral("id")).toString() == id) return v.toMap();
    return {};
}

QVariantMap PhoneLink::replyCard() const { return card(m_replying); }

void PhoneLink::dropCard(const QString &id)
{
    for (qsizetype i = m_cards.size() - 1; i >= 0; --i)
        if (m_cards.at(i).toMap().value(QStringLiteral("id")).toString() == id) m_cards.removeAt(i);
    emit cardsChanged();
    call(QStringLiteral("CardDone"), {id});
}

void PhoneLink::call(const QString &method, const QVariantList &args)
{
    phone::bus::call(this, method, QJsonArray::fromVariantList(args), [](const QJsonValue &, const QString &err) {
        if (!err.isEmpty()) qWarning("zirah-shell: the phone link said: %s", qPrintable(err));
    });
}

void PhoneLink::startReply(const QString &cardId)
{
    m_replying = cardId;
    emit replyingChanged();
}

void PhoneLink::cancelReply()
{
    m_replying.clear();
    emit replyingChanged();
}

void PhoneLink::sendReply(const QString &text)
{
    const QVariantMap c = card(m_replying);
    const QString words = text.trimmed();
    if (!c.isEmpty() && !words.isEmpty()) {
        const QString ph = c.value(QStringLiteral("phone")).toString();
        if (c.value(QStringLiteral("kind")).toString() == QLatin1String("text")) {
            const QJsonObject o{{"phone", ph}, {"thread", c.value(QStringLiteral("thread")).toString()}, {"text", words}};
            phone::bus::call(this, QStringLiteral("Send"), {o});
            call(QStringLiteral("MarkRead"), {ph, c.value(QStringLiteral("thread"))});
        } else {
            call(QStringLiteral("Reply"), {ph, c.value(QStringLiteral("ref")), words});
        }
        dropCard(m_replying);
    }
    cancelReply();
}

void PhoneLink::act(const QString &cardId, const QString &action)
{
    const QVariantMap c = card(cardId);
    if (c.isEmpty()) return;
    call(QStringLiteral("Act"), {c.value(QStringLiteral("phone")), c.value(QStringLiteral("ref")), action});
    dropCard(cardId);
}

void PhoneLink::dismiss(const QString &cardId)
{
    if (cardId == m_replying) cancelReply();
    dropCard(cardId);
}

void PhoneLink::mute(const QString &ph) { call(QStringLiteral("Mute"), {ph}); }
void PhoneLink::ring(const QString &ph, bool on) { call(QStringLiteral("Ring"), {ph, on}); }
void PhoneLink::media(const QString &ph, const QString &action) { call(QStringLiteral("Media"), {ph, action}); }

void PhoneLink::answerPair(const QString &cardId, bool yes)
{
    const QVariantMap c = card(cardId);
    if (c.isEmpty()) return;
    const QString which = c.value(QStringLiteral("phone")).toString();
    dropCard(cardId);
    // Then what it shares, in the Phone window (only once it's really linked)
    phone::bus::call(this, QStringLiteral("AnswerPair"), QJsonArray{which, yes}, [this, which, yes](const QJsonValue &, const QString &err) {
        if (!err.isEmpty()) { qWarning("zirah-shell: the phone link said: %s", qPrintable(err)); return; }
        if (yes) openApp(QStringLiteral("link"), which);
    });
}

void PhoneLink::answerHotspot(const QString &cardId, bool yes)
{
    const QVariantMap c = card(cardId);
    if (c.isEmpty()) return;
    call(QStringLiteral("Hotspot"), {c.value(QStringLiteral("phone")), c.value(QStringLiteral("network")), yes});
    dropCard(cardId);
}

void PhoneLink::undoClipboard(const QString &cardId)
{
    const QString before = m_before.take(cardId);
    if (ClipboardWatch *w = ClipboardWatch::instance(); w && w->ready()) w->setText(before, QStringLiteral("phone"));
    m_lastCopy = before;
    dropCard(cardId);
}

void PhoneLink::copy(const QString &text)
{
    if (ClipboardWatch *w = ClipboardWatch::instance(); w && w->ready()) w->setText(text, QStringLiteral("phone"));
    else if (QClipboard *cb = QGuiApplication::clipboard()) cb->setText(text);
}

void PhoneLink::openLink(const QString &url)
{
    const QUrl u(url, QUrl::StrictMode);
    if (!u.isValid() || (u.scheme() != QLatin1String("https") && u.scheme() != QLatin1String("http"))) return;
    QString app = zirah::defaultAppForType(QStringLiteral("x-scheme-handler/https"));
    if (app.isEmpty()) app = QStringLiteral("firefox-esr");
    const QStringList argv = zirah::appCommand(app, u.toString(QUrl::FullyEncoded));
    if (!argv.isEmpty()) zirah::launchDetached(argv, app);
}

void PhoneLink::showFile(const QString &path)
{
    const QFileInfo fi(path);
    zirah::launchApp(QStringLiteral("org.zirah.Files"), {fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath()});
}

void PhoneLink::openApp(const QString &page, const QString &ph)
{
    QStringList args;
    if (!page.isEmpty()) args << QStringLiteral("--page") << page;
    if (!ph.isEmpty()) args << QStringLiteral("--phone") << ph;
    zirah::launchApp(QStringLiteral("org.zirah.Phone"), args);
}

void PhoneLink::sendClipboard()
{
    if (!m_lastCopy.isEmpty()) call(QStringLiteral("Clipboard"), {m_lastCopy});
}

// A copy made here: to the linked Android phones that share the clipboard
// (never a secret: ClipboardWatch doesn't read those)
void PhoneLink::copiedHere(const QString &text, bool secret)
{
    if (secret || text.isEmpty() || text.size() > 65536) return;
    m_lastCopy = text;
    bool any = false;
    for (const QVariant &v : phones()) {
        const QVariantMap p = v.toMap();
        any = any || (p.value(QStringLiteral("kind")).toString() == QLatin1String("android") && p.value(QStringLiteral("here")).toBool()
                      && p.value(QStringLiteral("shares")).toMap().value(QStringLiteral("clipboard"), true).toBool());
    }
    if (any) call(QStringLiteral("Clipboard"), {text});
}
