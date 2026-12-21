#include "professoracts.h"
#include "clocks.h"
#include "notifications.h"
#include "shell.h"
#include "weeklyclient.h"
#include "../common/professorchat.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>
#include <QTime>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

namespace {
QVariantMap result(bool ok, const QString &said, const QString &sub = {}, const QVariantMap &undo = {}, const QString &why = {})
{
    return {{"ok", ok}, {"said", said}, {"sub", sub}, {"undo", undo}, {"why", why}};
}
QVariantMap failed(const QString &why) { return result(false, QString(), QString(), {}, why); }
QString onOff(bool on) { return on ? QStringLiteral("on") : QStringLiteral("off"); }

// A home folder by the name the model picks from (aid.cpp's "place")
QString placePath(const QString &place)
{
    using SP = QStandardPaths;
    const QHash<QString, SP::StandardLocation> places{{"Home", SP::HomeLocation}, {"Desktop", SP::DesktopLocation}, {"Documents", SP::DocumentsLocation},
                                                     {"Downloads", SP::DownloadLocation}, {"Pictures", SP::PicturesLocation},
                                                     {"Music", SP::MusicLocation}, {"Videos", SP::MoviesLocation}};
    if (!places.contains(place)) return {};
    return SP::writableLocation(places.value(place));
}
QString placeName(const QString &place)
{
    if (place == QLatin1String("Home")) return QObject::tr("your home folder");
    if (place == QLatin1String("Desktop")) return QObject::tr("Desktop");
    if (place == QLatin1String("Documents")) return QObject::tr("Documents");
    if (place == QLatin1String("Downloads")) return QObject::tr("Downloads");
    if (place == QLatin1String("Pictures")) return QObject::tr("Pictures");
    if (place == QLatin1String("Music")) return QObject::tr("Music");
    return QObject::tr("Videos");
}
}   // namespace

ProfessorActs::ProfessorActs(QObject *parent) : QObject(parent) {}

ProfessorActs *ProfessorActs::instance()
{
    static ProfessorActs *acts = new ProfessorActs;
    return acts;
}

ProfessorActs *ProfessorActs::create(QQmlEngine *, QJSEngine *)
{
    ProfessorActs *a = instance();
    QJSEngine::setObjectOwnership(a, QJSEngine::CppOwnership);
    return a;
}

QString ProfessorActs::run(const QVariantMap &action)
{
    const QString ticket = QStringLiteral("act%1").arg(m_next++);
    // Always after this returns, so the caller has its ticket first
    QTimer::singleShot(0, this, [this, ticket, action] { run(action, [this, ticket](const QVariantMap &r) { emit done(ticket, r); }); });
    return ticket;
}

void ProfessorActs::run(const QVariantMap &a, const std::function<void(const QVariantMap &)> &then)
{
    ShellController *c = ShellController::instance();
    if (!c) { then(failed(tr("The desktop isn’t ready yet."))); return; }
    const QString what = a.value(QStringLiteral("do")).toString();

    if (what == QLatin1String("set")) {
        const QString key = a.value(QStringLiteral("key")).toString(), value = a.value(QStringLiteral("value")).toString();
        const bool on = value == QLatin1String("on");
        const bool isOnOff = value == QLatin1String("on") || value == QLatin1String("off");
        auto back = [&](const QString &old) { return QVariantMap{{"do", "set"}, {"key", key}, {"value", old}}; };
        if (key == QLatin1String("theme")) {
            static const QStringList themes{"Frosted", "Glass", "Gel", "Unix Classic", "Gray Classic", "Mono"};
            if (!themes.contains(value)) { then(failed(tr("That isn’t one of Zirah’s themes."))); return; }
            const QString old = c->themeName();
            c->setThemeName(value);
            then(result(true, tr("The theme is %1").arg(value), tr("Control Panel › Appearance"), back(old)));
            return;
        }
        if (key == QLatin1String("dockPosition")) {
            if (value != QLatin1String("bottom") && value != QLatin1String("left") && value != QLatin1String("right")) { then(failed(tr("The dock sits at the bottom, left or right."))); return; }
            const QString old = c->dockPosition();
            c->setDockPosition(value);
            then(result(true, value == QLatin1String("bottom") ? tr("The dock is at the bottom") : value == QLatin1String("left") ? tr("The dock is on the left") : tr("The dock is on the right"),
                        tr("Control Panel › Desktop & Dock"), back(old)));
            return;
        }
        if (key == QLatin1String("topBarSize")) {
            const QString size = value.toLower();
            if (size != QLatin1String("compact") && size != QLatin1String("standard") && size != QLatin1String("large")) { then(failed(tr("The top bar is Compact, Standard or Large."))); return; }
            QString old = c->topBar().value(QStringLiteral("size")).toString();
            old = old.isEmpty() ? QStringLiteral("Standard") : old.left(1).toUpper() + old.mid(1);
            c->setTopBar(QStringLiteral("size"), size);
            then(result(true, tr("The top bar is %1").arg(value), tr("Control Panel › Desktop & Dock"), back(old)));
            return;
        }
        if (key == QLatin1String("textSize")) {
            if (!QStringList{"Small", "Default", "Large", "Larger"}.contains(value)) { then(failed(tr("Text is Small, Default, Large or Larger."))); return; }
            const QString old = c->textSize();
            c->setTextSize(value);
            then(result(true, tr("Text size: %1").arg(value), tr("Control Panel › Fonts. Apps that are open take it at once."), back(old)));
            return;
        }
        if (!isOnOff) { then(failed(tr("That isn’t a choice for this setting."))); return; }
        if (key == QLatin1String("dark")) {
            const bool old = c->dark();
            c->setDark(on);
            then(result(true, on ? tr("The dark look is on") : tr("The dark look is off"), tr("Control Panel › Appearance"), back(onOff(old))));
            return;
        }
        if (key == QLatin1String("nightLight")) {
            const bool old = c->nightLight();
            c->setNightLight(on);
            then(result(true, on ? tr("Night light is on") : tr("Night light is off"), tr("Control Panel › Displays"), back(onOff(old))));
            return;
        }
        if (key == QLatin1String("reduceMotion")) {
            const bool old = c->reduceMotion();
            c->setReduceMotion(on);
            then(result(true, on ? tr("Less motion: on") : tr("Less motion: off"), tr("Control Panel › Accessibility"), back(onOff(old))));
            return;
        }
        if (key == QLatin1String("reduceTransparency")) {
            const QVariant v = c->prefs().value(QStringLiteral("a11y.solid"));
            const bool old = v.toString() == QLatin1String("true") || (v.typeId() == QMetaType::Bool && v.toBool());
            const QString why = c->setPref(QStringLiteral("a11y.solid"), on ? QStringLiteral("true") : QStringLiteral("false"));
            if (!why.isEmpty()) { then(failed(why)); return; }
            then(result(true, on ? tr("Everything is solid, nothing see-through") : tr("See-through panels are back"), tr("Control Panel › Accessibility"), back(onOff(old))));
            return;
        }
        if (key == QLatin1String("doNotDisturb")) {
            NotificationServer *n = NotificationServer::instance();
            if (!n) { then(failed(tr("Notifications aren’t ready yet."))); return; }
            const bool old = n->doNotDisturb();
            n->setDoNotDisturb(on);
            then(result(true, on ? tr("Do not disturb is on") : tr("Do not disturb is off"), tr("Control Panel › Notifications"), back(onOff(old))));
            return;
        }
        if (key == QLatin1String("mute")) {
            const bool old = c->sound().value(QStringLiteral("muted")).toBool();
            if (old != on) c->toggleMute();
            then(result(true, on ? tr("The sound is muted") : tr("The sound is on"), tr("Control Panel › Sound"), back(onOff(old))));
            return;
        }
        then(failed(tr("The professor can’t change that setting.")));
        return;
    }

    if (what == QLatin1String("page")) {
        static const QRegularExpression ok(QStringLiteral("^[a-z][a-z0-9-]{0,30}$"));
        const QString id = a.value(QStringLiteral("id")).toString();
        if (!ok.match(id).hasMatch()) { then(failed(tr("Control Panel has no such page."))); return; }
        c->openSettingsPage(id);
        then(result(true, QString()));
        return;
    }
    if (what == QLatin1String("app")) {
        const QString id = a.value(QStringLiteral("id")).toString();
        if (id.isEmpty() || id.contains(u'/') || c->app(id).isEmpty()) { then(failed(tr("That app isn’t on this computer."))); return; }
        c->closePanels();
        c->launchOrFocus(id);
        then(result(true, QString()));
        return;
    }

    if (what == QLatin1String("volume")) {
        const int p = a.value(QStringLiteral("percent")).toInt();
        if (p < 0 || p > 100) { then(failed(tr("The volume goes from 0 to 100%."))); return; }
        const QVariantMap s = c->sound();
        const int old = s.value(QStringLiteral("percent")).toInt();
        const bool muted = s.value(QStringLiteral("muted")).toBool();
        c->setVolume(p);
        // Louder while muted: the sound comes back too (and goes again with Undo)
        const bool unmute = muted && p > 0 && !a.value(QStringLiteral("muted")).toBool();
        if (unmute || (a.contains(QStringLiteral("muted")) && a.value(QStringLiteral("muted")).toBool() != muted)) c->toggleMute();
        QVariantMap undo{{"do", "volume"}, {"percent", old}};
        if (unmute || a.contains(QStringLiteral("muted"))) undo.insert(QStringLiteral("muted"), muted);
        then(result(true, tr("The volume is %1%").arg(p), tr("Control Panel › Sound"), undo));
        return;
    }
    if (what == QLatin1String("brightness")) {
        const QVariantMap b = c->brightness();
        if (!b.value(QStringLiteral("present")).toBool()) { then(failed(tr("This screen’s brightness is set on the screen itself."))); return; }
        const int p = qBound(1, a.value(QStringLiteral("percent")).toInt(), 100);
        const int old = b.value(QStringLiteral("percent")).toInt();
        c->setBrightness(p);
        then(result(true, tr("The screen is at %1% brightness").arg(p), tr("Control Panel › Displays"), {{"do", "brightness"}, {"percent", old}}));
        return;
    }

    if (what == QLatin1String("timer")) {
        ShellClocks *clocks = ShellClocks::instance();
        const int minutes = a.value(QStringLiteral("minutes")).toInt();
        if (!clocks || !clocks->connected()) { then(failed(tr("Zirah Clocks isn’t running, so the timer can’t start."))); return; }
        if (minutes < 1 || minutes > 24 * 60) { then(failed(tr("A timer runs from a minute to a day."))); return; }
        const QString name = a.value(QStringLiteral("name")).toString().simplified().left(60);
        clocks->ask(QStringLiteral("saveTimer"), QJsonObject{{"timer", QJsonObject{{"name", name}, {"seconds", minutes * 60}}}, {"start", true}},
                    [then, minutes, name](const QJsonObject &r) {
                        if (r.contains(QLatin1String("error"))) { then(failed(r.value(QLatin1String("error")).toString())); return; }
                        const QString said = minutes % 60 == 0 && minutes >= 60
                                                 ? (minutes == 60 ? tr("A 1-hour timer is running") : tr("A %1-hour timer is running").arg(minutes / 60))
                                                 : (minutes == 1 ? tr("A 1-minute timer is running") : tr("A %1-minute timer is running").arg(minutes));
                        then(result(true, said, name.isEmpty() ? tr("Zirah Clocks · the top bar shows it") : name,
                                    {{"do", "timerDelete"}, {"id", r.value(QLatin1String("timerId")).toString()}}));
                    });
        return;
    }
    if (what == QLatin1String("alarm")) {
        ShellClocks *clocks = ShellClocks::instance();
        static const QRegularExpression hm(QStringLiteral("^([01][0-9]|2[0-3]):([0-5][0-9])$"));
        const auto m = hm.match(a.value(QStringLiteral("time")).toString());
        if (!m.hasMatch()) { then(failed(tr("That isn’t a time of day."))); return; }
        if (!clocks || !clocks->connected()) { then(failed(tr("Zirah Clocks isn’t running, so the alarm can’t be set."))); return; }
        const int hour = m.captured(1).toInt(), minute = m.captured(2).toInt();
        const QString name = a.value(QStringLiteral("name")).toString().simplified().left(60);
        clocks->ask(QStringLiteral("saveAlarm"), QJsonObject{{"alarm", QJsonObject{{"hour", hour}, {"minute", minute}, {"name", name}, {"days", QJsonArray()}}}},
                    [then, hour, minute](const QJsonObject &r) {
                        if (r.contains(QLatin1String("error"))) { then(failed(r.value(QLatin1String("error")).toString())); return; }
                        const QTime t(hour, minute);
                        const bool today = t > QTime::currentTime();
                        then(result(true, today ? tr("Alarm at %1 today").arg(QLocale().toString(t, QLocale::ShortFormat))
                                                : tr("Alarm at %1 tomorrow").arg(QLocale().toString(t, QLocale::ShortFormat)),
                                    tr("Zirah Clocks · it rings once"), {{"do", "alarmDelete"}, {"id", r.value(QLatin1String("alarmId")).toString()}}));
                    });
        return;
    }
    if (what == QLatin1String("timerDelete") || what == QLatin1String("alarmDelete")) {
        ShellClocks *clocks = ShellClocks::instance();
        const QString id = a.value(QStringLiteral("id")).toString();
        if (!clocks || id.isEmpty()) { then(failed(tr("Zirah Clocks isn’t running."))); return; }
        const bool timer = what == QLatin1String("timerDelete");
        clocks->ask(timer ? QStringLiteral("timer") : QStringLiteral("deleteAlarm"),
                    timer ? QJsonObject{{"timerId", id}, {"action", "delete"}} : QJsonObject{{"alarmId", id}}, [then, timer](const QJsonObject &r) {
                        if (r.contains(QLatin1String("error"))) { then(failed(r.value(QLatin1String("error")).toString())); return; }
                        then(result(true, timer ? tr("The timer is gone") : tr("The alarm is gone")));
                    });
        return;
    }

    if (what == QLatin1String("folder")) {
        const QString place = a.value(QStringLiteral("place"), QStringLiteral("Documents")).toString();
        const QString dir = placePath(place);
        const QString name = a.value(QStringLiteral("name")).toString().simplified().left(60);
        if (dir.isEmpty()) { then(failed(tr("That isn’t one of your home folders."))); return; }
        if (name.isEmpty() || name.contains(u'/') || name.startsWith(u'.') || name.contains(QChar(0))) { then(failed(tr("A folder needs a name without a slash."))); return; }
        const QString path = dir + QLatin1Char('/') + name;
        if (QFileInfo::exists(path)) { then(failed(tr("%1 already has a “%2”.").arg(placeName(place), name))); return; }
        if (!QDir().mkpath(path)) { then(failed(tr("The folder couldn’t be made in %1.").arg(placeName(place)))); return; }
        then(result(true, tr("New folder “%1”").arg(name), tr("In %1").arg(placeName(place)), {{"do", "folderRemove"}, {"path", path}}));
        return;
    }
    if (what == QLatin1String("folderRemove")) {
        // Only a folder still empty, in the person's home: what was made a moment ago
        const QString path = QFileInfo(a.value(QStringLiteral("path")).toString()).absoluteFilePath();
        const QString home = QDir::homePath() + QLatin1Char('/');
        QDir d(path);
        if (!path.startsWith(home) || !d.exists()) { then(result(true, tr("The folder is gone already"))); return; }
        if (!d.isEmpty()) { then(failed(tr("The folder has things in it now, so it stays."))); return; }
        if (!QDir().rmdir(path)) { then(failed(tr("The folder couldn’t be removed."))); return; }
        then(result(true, tr("The folder is gone")));
        return;
    }
    if (what == QLatin1String("openFolder")) {
        const QString place = a.value(QStringLiteral("place"), QStringLiteral("Home")).toString();
        const QString dir = placePath(place);
        if (dir.isEmpty() || !QFileInfo(dir).isDir()) { then(failed(tr("That folder isn’t there."))); return; }
        c->closePanels();
        c->openFolder(dir);
        then(result(true, tr("Opened %1 in Files").arg(placeName(place))));
        return;
    }
    if (what == QLatin1String("screenshot")) {
        // After his card has gone, so it isn't in the picture
        c->closePanels();
        QTimer::singleShot(450, c, [c] { c->inputAction(QStringLiteral("screenshot-screen")); });
        // Only a key press takes the picture at once; anything else, his card
        // included, gets Zirah's capture card first (src/screenshot)
        then(result(true, tr("Asked for a screenshot"), tr("Press “Take the picture” on the card that opened")));
        return;
    }
    if (what == QLatin1String("showDesktop")) {
        c->closePanels();
        c->showDesktop();
        then(result(true, tr("The windows are out of the way"), QString(), {{"do", "showDesktop"}}));
        return;
    }
    if (what == QLatin1String("lock")) {
        c->closePanels();
        QTimer::singleShot(300, c, [c] { c->lock(); });
        then(result(true, tr("Locked the screen")));
        return;
    }
    // From the weekly report: one place, for one app, in Zirah's firewall (src/report/client)
    if (what == QLatin1String("block") || what == QLatin1String("unblock")) {
        const QString id = a.value(QStringLiteral("id")).toString(), key = id.section(u'|', 0, -2), host = id.section(u'|', -1);
        const bool on = what == QLatin1String("block");
        WeeklyClient::instance()->block(key, host, on, [then, id, host, on](bool ok, const QString &why) {
            if (!ok) { then(failed(why)); return; }
            then(result(true, on ? tr("%1 is blocked", "a site").arg(host) : tr("%1 is let through again", "a site").arg(host), on ? tr("For this app only. It still works.") : QString(),
                        {{"do", on ? "unblock" : "block"}, {"id", id}}));
        });
        return;
    }
    // Ends things or the session: the shell's own question asks once, with a minute's countdown
    if (what == QLatin1String("power")) {
        const QString id = a.value(QStringLiteral("id")).toString();
        if (id != QLatin1String("restart") && id != QLatin1String("shutdown") && id != QLatin1String("logout")) { then(failed(tr("He can restart, shut down or sign out."))); return; }
        c->askPower(id);
        then(result(true, id == QLatin1String("restart") ? tr("Asking you before restarting") : id == QLatin1String("shutdown") ? tr("Asking you before shutting down")
                                                                                                 : tr("Asking you before signing out"),
                    tr("Nothing happens until you say so")));
        return;
    }
    then(failed(tr("The professor can’t do that.")));
}

QVariantMap ProfessorActs::conversation() const { return professorchat::load(); }
void ProfessorActs::saveConversation(const QVariantMap &c) { professorchat::save(c); }

void ProfessorActs::openWindow()
{
    if (ShellController *c = ShellController::instance()) {
        c->closePanels();
        c->launchArgs(QStringLiteral("org.zirah.Ask"), {QStringLiteral("--carry-on")});
    }
}

QString ProfessorActs::settingsNow() const
{
    ShellController *c = ShellController::instance();
    if (!c) return {};
    QStringList out;
    out << QStringLiteral("theme %1").arg(c->themeName()) << (c->dark() ? QStringLiteral("dark look on") : QStringLiteral("dark look off"))
        << (c->nightLight() ? QStringLiteral("night light on") : QStringLiteral("night light off"))
        << QStringLiteral("dock at the %1").arg(c->dockPosition() == QLatin1String("bottom") ? QStringLiteral("bottom") : c->dockPosition())
        << QStringLiteral("text size %1").arg(c->textSize());
    const QString bar = c->topBar().value(QStringLiteral("size")).toString();
    if (!bar.isEmpty()) out << QStringLiteral("top bar %1").arg(bar);
    const QVariantMap s = c->sound();
    if (s.contains(QStringLiteral("percent")))
        out << QStringLiteral("volume %1%%2").arg(s.value(QStringLiteral("percent")).toInt()).arg(s.value(QStringLiteral("muted")).toBool() ? QStringLiteral(" (muted)") : QString());
    const QVariantMap b = c->brightness();
    if (b.value(QStringLiteral("present")).toBool()) out << QStringLiteral("brightness %1%").arg(b.value(QStringLiteral("percent")).toInt());
    if (NotificationServer *n = NotificationServer::instance()) out << (n->doNotDisturb() ? QStringLiteral("Do not disturb on") : QStringLiteral("Do not disturb off"));
    if (c->reduceMotion()) out << QStringLiteral("less motion on");
    return out.join(QStringLiteral("; "));
}
