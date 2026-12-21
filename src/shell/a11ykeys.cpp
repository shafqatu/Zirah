#include "a11ykeys.h"
#include "notifications.h"
#include "shell.h"
#include "wayfire.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QQmlEngine>
#include <QTimer>

namespace {
A11yKeys *s_instance = nullptr;

QStringList strings(const QVariant &v)
{
    QStringList out;
    for (const QVariant &s : v.toList()) out << s.toString();
    return out;
}
}

A11yKeys::A11yKeys(QObject *parent) : QObject(parent), m_ipc(new WayfireIpc(this))
{
    s_instance = this;
    connect(m_ipc, &WayfireIpc::connectedChanged, this, [this] { if (m_ipc->connected()) connected(); });
    connect(m_ipc, &WayfireIpc::event, this, [this](const QString &name, const QJsonObject &data) {
        if (name == QLatin1String("zirah-a11y")) onEvent(name, data.toVariantMap());
    });
    // The shell's settings and notifications are made beside this one at start
    QTimer::singleShot(0, this, [this] {
        if (ShellController *c = ShellController::instance())
            connect(c, &ShellController::settingsChanged, this, [this] { applyPrefs(false); });
        if (NotificationServer *n = NotificationServer::instance()) {
            connect(n, &NotificationServer::actionInvoked, this, [this](uint id, const QString &key) {
                if (id != m_askNote || !m_askNote) return;
                m_askNote = 0;
                ShellController *c = ShellController::instance();
                if (!c) return;
                if (key == QLatin1String("yes")) c->setPref(m_askWhat == QLatin1String("slow") ? QStringLiteral("a11y.slow") : QStringLiteral("a11y.sticky"), !m_askOn);
                else if (key == QLatin1String("settings")) c->openSettingsPage(QStringLiteral("accessibility/typing"));
            });
            connect(n, &NotificationServer::closed, this, [this](uint id, uint) { if (id == m_askNote) m_askNote = 0; });
            // A notification that asks for a sound: Zirah plays none, but the
            // flash stands in for it
            connect(n, &NotificationServer::rang, this, [this](const QString &appId) { alert(appId); });
        }
    });
    // Pictures of the shell (main.cpp's ZIRAH_SHELL_PICTURE): sticky keys
    // held ("Shift,+Ctrl": + for locked) and a flash ("screen", or
    // "window:x,y,w,h")
    if (!qEnvironmentVariableIsEmpty("ZIRAH_SHELL_PICTURE")) {
        for (const QString &k : qEnvironmentVariable("ZIRAH_SHELL_PICTURE_KEYS").split(QLatin1Char(','), Qt::SkipEmptyParts))
            (k.startsWith(QLatin1Char('+')) ? m_locked : m_latched) << (k.startsWith(QLatin1Char('+')) ? k.mid(1) : k);
        const QString f = qEnvironmentVariable("ZIRAH_SHELL_PICTURE_FLASH");
        if (!f.isEmpty()) QTimer::singleShot(1500, this, [this, f] {
            const QStringList r = f.section(QLatin1Char(':'), 1).split(QLatin1Char(','));
            emit flash(f.section(QLatin1Char(':'), 0, 0), r.size() == 4 ? QRect(r[0].toInt(), r[1].toInt(), r[2].toInt(), r[3].toInt()) : QRect());
        });
    }
}

bool A11yKeys::holdFlash() const { return !qEnvironmentVariableIsEmpty("ZIRAH_SHELL_PICTURE_FLASH"); }

A11yKeys *A11yKeys::instance() { return s_instance; }

A11yKeys *A11yKeys::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance) new A11yKeys(nullptr);
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

void A11yKeys::refocus()
{
    if (m_ipc->connected()) m_ipc->call(QStringLiteral("zirah-a11y/refocus"));
}

void A11yKeys::connected()
{
    m_ipc->call(QStringLiteral("zirah-a11y/watch"), {}, [this](const QJsonObject &r) {
        if (r.contains(QLatin1String("error"))) {
            qWarning("zirah-shell: the typing-help plugin isn't loaded (%s)", qPrintable(r.value(QLatin1String("error")).toString()));
            return;
        }
        QVariantMap state = r.value(QLatin1String("result")).toObject().toVariantMap();
        state.insert(QStringLiteral("kind"), QStringLiteral("mods"));
        onEvent(QStringLiteral("zirah-a11y"), state);
    });
    applyPrefs(true);
}

void A11yKeys::applyPrefs(bool force)
{
    ShellController *c = ShellController::instance();
    if (!c || !m_ipc->connected()) return;
    const QVariantMap p = c->prefs();
    auto num = [&](const char *key, int fallback) { return p.contains(QLatin1String(key)) ? p.value(QLatin1String(key)).toInt() : fallback; };
    const QVariantMap want{
        {QStringLiteral("zirah-a11y/sticky"), p.value(QStringLiteral("a11y.sticky")).toBool()},
        {QStringLiteral("zirah-a11y/slow"), p.value(QStringLiteral("a11y.slow")).toBool()},
        // Kept as tenths of a second (slow) and twentieths (bounce), see shell.cpp's prefSpecs
        {QStringLiteral("zirah-a11y/slow_delay"), qBound(50, num("a11y.slowDelay", 30) * 10, 1000)},
        {QStringLiteral("zirah-a11y/bounce"), p.value(QStringLiteral("a11y.bounce")).toBool()},
        {QStringLiteral("zirah-a11y/bounce_delay"), qBound(0, num("a11y.bounceDelay", 25) * 20, 2000)},
        {QStringLiteral("zirah-a11y/keyboard_shortcut"), p.value(QStringLiteral("a11y.keysShortcut"), true).toBool()}};
    if (!force && want == m_applied) return;
    m_applied = want;
    m_ipc->call(QStringLiteral("wayfire/set-config-options"), QJsonObject::fromVariantMap(want), [](const QJsonObject &r) {
        if (r.contains(QLatin1String("error")))
            qWarning("zirah-shell: typing help: %s", qPrintable(r.value(QLatin1String("error")).toString()));
    });
}

void A11yKeys::onEvent(const QString &, const QVariantMap &data)
{
    const QString kind = data.value(QStringLiteral("kind")).toString();
    if (kind == QLatin1String("mods")) {
        const QStringList latched = strings(data.value(QStringLiteral("latched")));
        const QStringList locked = strings(data.value(QStringLiteral("locked")));
        if (latched == m_latched && locked == m_locked) return;
        m_latched = latched;
        m_locked = locked;
        emit modsChanged();
    } else if (kind == QLatin1String("ask")) {
        ask(data.value(QStringLiteral("what")).toString(), data.value(QStringLiteral("on")).toBool());
    }
}

// Shift five times (sticky keys) or held 8 s (slow keys): a question with
// the answer one click away. Urgent, so it shows even when it's quiet, and
// stays until answered.
void A11yKeys::ask(const QString &what, bool on)
{
    NotificationServer *n = NotificationServer::instance();
    if (!n) return;
    const bool slow = what == QLatin1String("slow");
    QString summary, body;
    if (slow) {
        summary = on ? tr("Turn off slow keys?") : tr("Turn on slow keys?");
        body = on ? tr("You held Shift for eight seconds. Keys count as soon as you press them again.")
                  : tr("You held Shift for eight seconds. With slow keys, a key counts only once you have held it a moment, so brushing a key types nothing.");
    } else {
        summary = on ? tr("Turn off sticky keys?") : tr("Turn on sticky keys?");
        body = on ? tr("You pressed Shift five times. Shortcuts go back to holding the keys together.")
                  : tr("You pressed Shift five times. With sticky keys, press Shift, Ctrl, Alt or Super, let go, then the next key; press one twice to lock it.");
    }
    m_askWhat = slow ? QStringLiteral("slow") : QStringLiteral("sticky");
    m_askOn = on;
    m_askNote = n->notify(tr("Accessibility"), m_askNote, QString(), summary, body,
                          {QStringLiteral("yes"), on ? tr("Turn off") : tr("Turn on"), QStringLiteral("settings"), tr("Settings…"),
                           QStringLiteral("no"), tr("Not now")},
                          {{QStringLiteral("desktop-entry"), QStringLiteral("org.zirah.ControlPanel")}, {QStringLiteral("urgency"), 2}}, 0);
}

void A11yKeys::alert(const QString &appId, int pid)
{
    ShellController *c = ShellController::instance();
    if (!c) return;
    const QString how = c->prefs().value(QStringLiteral("a11y.alert")).toString();
    if (how != QLatin1String("window") && how != QLatin1String("screen")) return;
    // A bell rung over and over (a terminal's "\a" in a loop) flashes at most twice a second
    if (m_lastFlash.isValid() && m_lastFlash.elapsed() < 500) return;
    m_lastFlash.start();
    if (how == QLatin1String("screen")) { emit flash(QStringLiteral("screen"), QRect()); return; }
    // The window that rang: by its process, then by its app (the one in front first)
    QVariantMap best;
    int bestScore = 0;
    for (const QVariant &v : c->windows()) {
        const QVariantMap w = v.toMap();
        if (w.value(QStringLiteral("minimized")).toBool()) continue;
        int score = 0;
        if (pid > 0 && w.value(QStringLiteral("pid")).toInt() == pid) score = 4;
        else if (!appId.isEmpty() && (w.value(QStringLiteral("app")).toString() == appId || w.value(QStringLiteral("appId")).toString() == appId)) score = 2;
        else if (appId.isEmpty() && pid <= 0 && w.value(QStringLiteral("focused")).toBool()) score = 2;
        if (score && w.value(QStringLiteral("focused")).toBool()) ++score;
        if (score > bestScore) { bestScore = score; best = w; }
    }
    if (best.isEmpty()) { emit flash(QStringLiteral("screen"), QRect()); return; }
    emit flash(QStringLiteral("window"), QRect(best.value(QStringLiteral("x")).toInt(), best.value(QStringLiteral("y")).toInt(),
                                               best.value(QStringLiteral("width")).toInt(), best.value(QStringLiteral("height")).toInt()));
}

void A11yKeys::tryAlert(const QString &kind)
{
    if (kind == QLatin1String("screen")) { emit flash(kind, QRect()); return; }
    if (kind != QLatin1String("window")) return;
    ShellController *c = ShellController::instance();
    const QVariantMap w = c ? c->focused() : QVariantMap();
    if (w.isEmpty()) { emit flash(QStringLiteral("screen"), QRect()); return; }
    emit flash(kind, QRect(w.value(QStringLiteral("x")).toInt(), w.value(QStringLiteral("y")).toInt(),
                           w.value(QStringLiteral("width")).toInt(), w.value(QStringLiteral("height")).toInt()));
}
