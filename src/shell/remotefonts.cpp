#include "remotefonts.h"

#include "cjkfonts.h"
#include "cjkletters.h"
#include "notifications.h"
#include "passwordwait.h"
#include "shell.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace
{
const QString kPref = QStringLiteral("remote.fonts");          // ask | offered | yes | no (shell.cpp's prefs)
const QString kAddon = QStringLiteral("fonts-cjk");
const QString kOfferTag = QStringLiteral("remote-fonts-offer");
const QString kNoteTag = QStringLiteral("remote-fonts-note");
const QString kIcon = QStringLiteral("org.zirah.ControlPanel");

QDBusMessage updatesCall(const char *method)
{
    return QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Updates"), QStringLiteral("/org/zirah/Updates"),
                                          QStringLiteral("org.zirah.Updates1"), QString::fromLatin1(method));
}

// The add-on as zirah-updated says it is ({} when it has none of that name)
QJsonObject addonIn(const QString &json)
{
    for (const QJsonValue &v : QJsonDocument::fromJson(json.toUtf8()).array())
        if (v.toObject().value(QLatin1String("name")).toString() == kAddon) return v.toObject();
    return {};
}
}

RemoteFonts *RemoteFonts::instance()
{
    static RemoteFonts *self = new RemoteFonts(QCoreApplication::instance());
    return self;
}

RemoteFonts::RemoteFonts(QObject *parent) : QObject(parent)
{
    m_follow.setInterval(2000);
    connect(&m_follow, &QTimer::timeout, this, &RemoteFonts::follow);
    // A question left from before a restart lost its buttons in the list
    // (notifications.cpp keeps none): it goes, and isn't asked again
    if (NotificationServer *n = NotificationServer::instance()) n->closeTagged(kOfferTag);
}

QString RemoteFonts::choice()
{
    ShellController *c = ShellController::instance();
    return c ? c->prefs().value(kPref).toString() : QString();
}

void RemoteFonts::choose(const QString &what)
{
    if (ShellController *c = ShellController::instance()) c->setPref(kPref, what);
}

void RemoteFonts::working(const QString &id, bool on)
{
    if (on) m_working.insert(id);
    else m_working.remove(id);
}

void RemoteFonts::came(const QString &id, QStringView text)
{
    // Once a run at most, for a connection that may use this screen, while
    // the person hasn't been asked, and only for letters with no font here
    if (m_step != Step::Idle || !m_working.contains(id) || text.isEmpty()) return;
    if (choice() != QLatin1String("ask") || !zirah::cjk::hasLetters(text) || zirah::cjk::present()) return;
    // Only where the update service runs (sealed Zirah: its unit's condition,
    // as Control Panel's Typing card looks): elsewhere there's nothing to get
    if (!QFileInfo(QStringLiteral("/usr/lib/sysupdate.d")).isDir()) {
        m_step = Step::Done;
        return;
    }
    m_step = Step::Checking;
    qInfo("zirah-shell: remote desktop: Chinese, Japanese or Korean letters came, and their fonts aren't here");
    QDBusMessage m = updatesCall("AddonsNamed");
    m.setArguments({QStringList{kAddon}});
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 15000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        m_step = Step::Done;   // (one question to the service a run, whatever it said)
        QDBusPendingReply<QString> r = *w;
        if (r.isError()) {
            qInfo().noquote() << "zirah-shell: remote desktop: no fonts offered; the update service said" << r.error().name();
            return;
        }
        // Not when they're here, on their way, being taken away or failing:
        // Language & Region says so there
        const QJsonObject o = addonIn(r.value());
        const QString state = o.value(QLatin1String("state")).toString();
        if (o.isEmpty() || state != QLatin1String("none") || zirah::cjk::present() || choice() != QLatin1String("ask")) {
            qInfo("zirah-shell: remote desktop: no fonts offered (the add-on: %s)", o.isEmpty() ? "none here" : qPrintable(state.left(16)));
            return;
        }
        offer();
    });
}

void RemoteFonts::listen(NotificationServer *n)
{
    if (m_listening) return;
    m_listening = true;
    // (what's done comes a moment later: the server is in the middle of its
    // list while it says so, and a new note would change it under it)
    connect(n, &NotificationServer::actionInvoked, this, [this](uint id, const QString &key) {
        if (id == 0) return;
        if (id == m_offer) {
            m_offer = 0;   // (before it's closed: the answer stands)
            const bool yes = key == QLatin1String("get");
            QTimer::singleShot(0, this, [this, yes] { answered(yes); });
        } else if (id == m_note && key == QLatin1String("retry")) {
            QTimer::singleShot(0, this, &RemoteFonts::get);
        } else if (id == m_note && key == QLatin1String("settings")) {
            QTimer::singleShot(0, this, [] {
                if (ShellController *c = ShellController::instance()) c->openSettingsPage(QStringLiteral("language/fonts"));
            });
        }
    });
    connect(n, &NotificationServer::closed, this, [this](uint id, uint reason) {
        if (id == 0) return;
        if (id == m_offer) {
            m_offer = 0;
            // Closed by the person (its ✕, Clear all): No thanks. Expired (the
            // person turned these notes off, or the list's days passed): it
            // stays asked, and isn't asked again
            if (reason == 2) QTimer::singleShot(0, this, [this] { answered(false); });
        } else if (id == m_note) {
            m_note = 0;
        }
    });
}

void RemoteFonts::offer()
{
    NotificationServer *n = NotificationServer::instance();
    if (!n) return;
    listen(n);
    choose(QStringLiteral("offered"));   // once: never again, also after a restart
    qInfo("zirah-shell: remote desktop: the fonts for Chinese, Japanese and Korean offered (once)");
    // A banner for half a minute (Do Not Disturb keeps it in the list only), then in the list with its buttons
    // (a short title: the card shows one line of it)
    m_offer = n->notify(tr("Remote desktop"), 0, kIcon, tr("Some letters show as boxes"),
                        tr("They need the fonts for Chinese, Japanese and Korean (55 MB). "
                           "Getting them needs an administrator’s password."),
                        {QStringLiteral("get"), tr("Get the fonts"), QStringLiteral("no"), tr("No, thanks")},
                        {{QStringLiteral("x-zirah-tag"), kOfferTag}}, 30000);
}

void RemoteFonts::answered(bool yes)
{
    choose(yes ? QStringLiteral("yes") : QStringLiteral("no"));
    qInfo("zirah-shell: remote desktop: the fonts for Chinese, Japanese and Korean: %s", yes ? "get them" : "no thanks");
    if (yes) get();
}

void RemoteFonts::tell(const QString &summary, const QString &body, const QStringList &actions)
{
    NotificationServer *n = NotificationServer::instance();
    if (!n) return;
    listen(n);
    m_note = n->notify(tr("Remote desktop"), m_note, kIcon, summary, body, actions, {{QStringLiteral("x-zirah-tag"), kNoteTag}}, -1);
}

// Only on the person's click (Get the fonts, Try again): the add-on, as the
// Typing card asks for it
void RemoteFonts::get()
{
    if (m_asking || m_follow.isActive()) return;
    if (zirah::cjk::present()) {
        tell(tr("The fonts for Chinese, Japanese and Korean are here"), tr("Apps you open from now on show these letters."));
        return;
    }
    m_asking = true;
    QDBusMessage m = updatesCall("InstallAddon");
    m.setArguments({kAddon});
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, ZirahPassword::kCallerWaitMs), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        m_asking = false;
        QDBusPendingReply<> r = *w;
        if (r.isError()) {
            // D-Bus's own words go to the journal, never to the person
            qInfo().noquote() << "zirah-shell: remote desktop: the fonts weren't fetched:" << r.error().name() << r.error().message();
            const bool password = r.error().type() == QDBusError::AccessDenied
                               || r.error().name().startsWith(QLatin1String("org.freedesktop.PolicyKit1.Error"))
                               || r.error().message().contains(QLatin1String("uthoriz"));
            failed(password ? tr("Getting the fonts needs an administrator’s password.")
                            : tr("Zirah couldn’t get the fonts right now. They’re an add-on (55 MB); try again in a while."));
            return;
        }
        // Queued: followed until they're here
        qInfo("zirah-shell: remote desktop: the fonts for Chinese, Japanese and Korean are on their way");
        tell(tr("Getting the fonts for Chinese, Japanese and Korean (55 MB)…"), QString());
        m_since = QDateTime::currentMSecsSinceEpoch();
        m_follow.start();
        follow();
    });
}

void RemoteFonts::follow()
{
    if (!m_follow.isActive() || m_checking) return;
    if (zirah::cjk::present()) {
        m_follow.stop();
        tell(tr("The fonts for Chinese, Japanese and Korean are here"), tr("Apps you open from now on show these letters."));
        return;
    }
    m_checking = true;
    QDBusMessage m = updatesCall("AddonsNamed");
    m.setArguments({QStringList{kAddon}});
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 15000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        m_checking = false;
        if (!m_follow.isActive()) return;
        QDBusPendingReply<QString> r = *w;
        const qint64 waited = QDateTime::currentMSecsSinceEpoch() - m_since;
        const QJsonObject o = r.isError() ? QJsonObject() : addonIn(r.value());
        const QString state = o.value(QLatin1String("state")).toString();
        if (zirah::cjk::present() || state == QLatin1String("on")) {
            m_follow.stop();
            tell(tr("The fonts for Chinese, Japanese and Korean are here"), tr("Apps you open from now on show these letters."));
            return;
        }
        if (o.contains(QLatin1String("error")) || state == QLatin1String("bad")) {
            qInfo().noquote() << "zirah-shell: remote desktop: the fonts add-on failed:" << o.value(QLatin1String("error")).toString()
                              << o.value(QLatin1String("reason")).toString();
            failed(tr("Zirah couldn’t get the fonts right now. They’re an add-on (55 MB); try again in a while."));
            return;
        }
        if (state == QLatin1String("waiting") || state == QLatin1String("ready")) {
            // Fetched, not joined: a live add-on joins within moments, otherwise at the next start
            if (waited > 20000) {
                m_follow.stop();
                tell(tr("The fonts for Chinese, Japanese and Korean are here"), tr("They show after a restart."));
            }
            return;
        }
        if (state == QLatin1String("installing")) return;
        // The service went away, or forgot it
        if (waited > (r.isError() ? 60000 : 15000)) failed(tr("Zirah couldn’t get the fonts right now. They’re an add-on (55 MB); try again in a while."));
    });
}

void RemoteFonts::failed(const QString &why)
{
    m_follow.stop();
    tell(tr("The fonts didn’t come"), why,
         {QStringLiteral("retry"), tr("Try again"), QStringLiteral("settings"), tr("Language & Region…")});
}
