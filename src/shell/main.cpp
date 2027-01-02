// zirah-shell: the Zirah desktop's top bar, dock, launcher and panels.
// Runs once per session (started by Wayfire's autostart). A second invocation
// with --toggle-launcher (or another action) talks to the running shell over
// the session bus and exits.
#include "../capture/capture.h"
#include "buscaller.h"
#include "cloudsclient.h"
#include "a11ykeys.h"
#include "warnings.h"
#include "plugins.h"
#include "chromiumflags.h"
#include "clipboard.h"
#include "diary.h"
#include "emoji.h"
#include "keysheet.h"
#include "signins.h"
#include "lookup.h"
#include "typing.h"
#include "activation.h"
#include "drives.h"
#include "travelguard.h"
#include "friendhelp.h"
#include "voicetyping.h"
#include "readaloud.h"
#include "fullframes.h"
#include "texturesheets.h"
#include "wallpaperonce.h"
#include "iconprovider.h"
#include "shell.h"
#include "professoracts.h"
#include "guide.h"
#include "sessionsettings.h"
#include "notifications.h"
#include "netextras.h"
#include "netnotes.h"
#include "remotedesktop.h"
#include "wifiagent.h"
#include "netcontrol.h"
#include "cameraguard.h"
#include "btagent.h"
#include "uninstall.h"
#include "maclink.h"
#include "aiclient.h"
#include "workflowbridge.h"   // Zirah Workflows
#include "lendshell.h"        // Lend it safely
#include <LayerShellQt/Shell>
#include <LayerShellQt/Window>
#include <QCommandLineParser>
#include <QtConcurrent/QtConcurrentRun>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QRegularExpression>
#include <QQmlContext>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQuickItemGrabResult>
#include <QPainter>
#include <QScreen>
#include <QTimer>
#include <QDebug>
#include <QEvent>
#include <algorithm>
#include <functional>
#include <memory>
#include <QElapsedTimer>

// True when a real GPU driver is bound to the first DRM card. Without one,
// Qt Quick draws with its software renderer (plain shared-memory buffers),
// which is faster and more reliable than OpenGL on a CPU rasterizer.
static bool gpuAccelerated()
{
    const QDir drm("/sys/class/drm");
    for (const QString &card : drm.entryList({"card*"}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (card.contains('-')) continue;
        const QString driver = QFileInfo(QFile::symLinkTarget(drm.filePath(card + "/device/driver"))).fileName();
        if (driver.isEmpty()) continue;
        static const QStringList software{"virtio_gpu", "virtio-pci", "bochs-drm", "bochs", "simpledrm",
                                          "simple-framebuffer", "vkms", "cirrus", "vboxvideo", "vmwgfx"};
        return !software.contains(driver);
    }
    return false;
}

// The shell's D-Bus face: org.zirah.Shell at /org/zirah/Shell.
class ShellBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Shell")
public:
    explicit ShellBus(ShellController *c) : m_c(c) {}
public slots:
    void ToggleLauncher() { m_c->toggleLauncher(); }
    // Super+Space and Super+S: the launcher straight into search (again: closed)
    void OpenSearch() { m_c->openSearch(); }
    // "Find Similar" in Files and Pictures (search by meaning, src/meaning): the box with this file in it
    void FindSimilar(const QString &path) { if (path.startsWith(QLatin1Char('/'))) m_c->findSimilar(path.left(4096)); }
    // Super+V and Super+.: clipboard history and the emoji picker
    void OpenClipboard() { m_c->openClipboard(); }
    void OpenEmoji() { m_c->openEmoji(); }
    // Super+Shift+D: Zirah Dictionary's Look up card, for a word or ("") the selected one
    void LookUp(const QString &word) { m_c->closePanels(); LookUpCard::instance()->show(word.left(80)); }
    void ToggleOverview() { m_c->toggleOverview(); }
    void ToggleWindows() { m_c->toggleWindowsOverview(); }
    void ClosePanels() { m_c->closePanels(); }
    void TogglePanel(const QString &name) { m_c->togglePanel(name); }
    // A person's keyboard, mouse, shortcut and idle settings (Control Panel)
    QString SetCompositorOption(const QString &key, const QString &value)
    {
        const QString why = m_c->session()->setOption(key, value);
        if (key == QLatin1String("input/cursor_size")) m_c->pointerChanged();
        return why;
    }
    QString SetShortcut(const QString &id, const QString &keys) { return m_c->session()->setShortcut(id, keys); }
    void SuspendShortcuts(bool on) { m_c->session()->suspendShortcuts(on); }
    void SetPower(const QString &key, int value) { m_c->session()->setPower(key, value); }
    // Control Panel › Desktop & Dock, Accessibility, Language & Region ("" or why not)
    QString SetPref(const QString &key, const QString &value) { return m_c->setPref(key, value); }
    // A hot corner (Wayfire runs "zirah-shell --corner tl --corner-screen 2": on that
    // screen, Wayfire's output ID), the invert key
    void Corner(const QString &which) { m_c->corner(which); }
    void CornerOn(const QString &which, int screen) { m_c->corner(which, screen); }
    void ToggleInvert() { m_c->toggleInvert(); }
    // The input plugin's keys and gestures when the shell wasn't watching yet
    void InputAction(const QString &what) { m_c->inputAction(what); }
    // Visual alerts: an app rang (Terminal's bell); the shell flashes its
    // window or the screen if the person asked for that (a11ykeys.h)
    void Alert(const QString &appId) { if (A11yKeys *a = A11yKeys::instance()) a->alert(appId); }
    // A Windows app closed by itself, as its diary has it now (src/diary): perhaps there's
    // a day before its update to offer. Only a hint: what it offers comes from the diary
    void LockerAppStopped(const QString &key) { if (LockerDiary *d = LockerDiary::instance()) d->fellOver(key); }
    // The window in front, pinned on top of the others or not (its shortcut)
    void PinOnTop() { m_c->toggleOnTop(m_c->focused().value(QStringLiteral("id")).toInt()); }
    // A right click on a Zirah app's own title row: the Window card of the window in
    // front, under its row, x from its left on the screen (TitleBar.qml, CommandHub)
    void WindowMenu(int x) { if (const int id = m_c->focused().value(QStringLiteral("id")).toInt()) m_c->openWindowMenu(id, qBound(0, x, 100000), -1); }
    // Control Panel › Notifications: everything the page shows, as JSON
    QString NotificationSettings()
    {
        NotificationServer *n = NotificationServer::instance();
        if (!n) return QStringLiteral("{}");
        return QString::fromUtf8(QJsonDocument(QJsonObject{{"doNotDisturb", n->doNotDisturb()}, {"quietReason", n->quietReason()},
                                                            {"settings", QJsonObject::fromVariantMap(n->settings())},
                                                            {"apps", QJsonArray::fromVariantList(n->apps())}}).toJson(QJsonDocument::Compact));
    }
    QString SetNotificationSetting(const QString &key, const QString &value)
    {
        NotificationServer *n = NotificationServer::instance();
        return n ? n->setSetting(key, value) : QStringLiteral("The notification server isn’t running.");
    }
    QString SetAppNotifications(const QString &appKey, const QString &mode)
    {
        NotificationServer *n = NotificationServer::instance();
        return n ? n->setAppMode(appKey, mode) : QStringLiteral("The notification server isn’t running.");
    }
    void ClearNotifications() { if (NotificationServer *n = NotificationServer::instance()) n->clearAll(); }
    // The name of the app whose window has the keyboard ("" for none): Ask
    // Zirah's Super+Shift+Space says where the selected text came from
    QString FocusedApp() { return m_c->focused().value(QStringLiteral("name")).toString(); }
    void Lock() { m_c->lock(); }
    // Log out, Restart, Shut down, asked as the power menu asks (Control Panel ›
    // Language & Region: "Log out now", for a new language)
    void AskPower(const QString &what) { m_c->askPower(what); }
    void Dump() { m_c->dump(); }
    void Repaint() { m_c->requestRepaint(); }
    // Lend it safely: the Lend sheet (the lock screen's Lend button runs zirah-shell --lend once unlocked)
    void Lend() { m_c->closePanels(); LendDesk::create(qmlEngine(m_c), nullptr)->openSheet(); }
    // A lending's note again (Security Center › Lending's "Open the note"): an id yyyyMMdd-HHmmss
    void LendNote(const QString &id) { m_c->closePanels(); LendDesk::create(qmlEngine(m_c), nullptr)->openNote(id.left(15)); }
    // Remote desktop stopped as its line stopped too often: Control Panel ›
    // Remote access's Try again (remotedesktop.h; nothing else changes)
    void TryRemoteDesktopAgain() { if (RemoteDesktop *r = RemoteDesktop::instance()) r->tryAgain(); }
    void SetTheme(const QString &name) { m_c->setThemeName(name); }
    void SetDockPosition(const QString &position) { m_c->setDockPosition(position); }
    // Lockers: an app from a Linux box on the dock, or off it
    void SetPinned(const QString &appId, bool on)
    {
        QStringList p = m_c->pinned();
        if (on && !p.contains(appId)) p << appId;
        if (!on) p.removeAll(appId);
        // Its entry was written just now: read it at once, not when the folders are next looked at
        if (on && m_c->app(appId).value(QStringLiteral("id")).toString() != appId) m_c->reloadApps();
        m_c->setPinned(p);
    }
    void SetAccent(const QString &color) { m_c->setAccent(color); }
    void SetEffects(const QString &level) { m_c->setEffects(level); }
    void SetReduceMotion(bool on) { m_c->setReduceMotion(on); }
    void SetDark(bool on) { m_c->setDark(on); }
    void SetFonts(const QString &ui, const QString &mono) { m_c->setFonts(ui, mono); }
    void SetTextSize(const QString &size) { m_c->setTextSize(size); }
    void SetNightLight(bool on) { m_c->setNightLight(on); }
    void SetNightLightOptions(const QString &mode, const QString &from, const QString &to, int temperature)
    {
        m_c->setNightLightOptions(mode, from, to, temperature);
    }
    // Control Panel › Displays changed ~/.config/zirah/displays.json (the main screen, mirroring, places)
    void ApplyDisplays() { m_c->applyDisplays(); }
    QString NightLightStatus() { return m_c->nightLightStatus(); }
    void SetWallpaper(const QString &theme, const QString &value) { m_c->setWallpaper(theme, value); }
    // From Files and the desktop: copy the picture into your wallpapers and show it
    QString SetWallpaperFromFile(const QString &path) { return m_c->setWallpaperFromFile(path); }
    // Zirah Help (guide.h): "Show me on my screen" for one of its pages, the tour again,
    // a question for the professor; an app's marked button was pressed (helpmark.h);
    // Help at an app's or a page's own page
    void ShowMe(const QString &page, int step) { if (Guide *g = Guide::instance()) g->showPage(page, step); }
    void StartTour() { if (Guide *g = Guide::instance()) emit g->tourRequested(); }
    void MarkPressed(int n) { if (Guide *g = Guide::instance()) g->markPressed(n); }
    void MarkPlaced(int n, int x, int y, int w, int h) { if (Guide *g = Guide::instance()) g->markPlaced(n, QRect(x, y, w, h)); }
    void Professor() { if (Guide *g = Guide::instance()) emit g->keyPressed(); }
    // "Get help from a friend" (src/friend): its window, which asks first; and Security
    // Center's "Change back" for something in a visit's record ("" or why not)
    void HelpFromAFriend() { if (FriendHelp *f = FriendHelp::instance()) f->open(); }
    QString HelpPutBack(const QString &visit, int row) { FriendHelp *f = FriendHelp::instance(); return f ? f->putBack(visit, row) : QStringLiteral("The desktop isn't ready."); }
    void OpenHelp(const QString &about) { if (Guide *g = Guide::instance()) g->openHelp(about); }
    void AskProfessor(const QString &question) { if (Guide *g = Guide::instance()) emit g->asked(question.simplified().left(300)); }
    // "Ask about it" in the weekly report (src/report): his card, about that week; and
    // whether the AI that would answer is on
    void AskAboutWeek(const QString &week)
    {
        static const QRegularExpression ok(QStringLiteral("^\\d{4}-W\\d{2}$"));
        if (Guide *g = Guide::instance(); g && ok.match(week).hasMatch()) emit g->askedAboutWeek(week);
    }
    bool ProfessorAnswers()
    {
        const AiClient *ai = AiClient::instance();
        return ai && ai->present() && ai->on() && QStringList{"asleep", "ready", "working", "starting", "broken"}.contains(ai->state());
    }
    // The professor's list (professoracts.h), for the Ask Professor window: the
    // same things done the same way as from his card. Answers {ok, said, sub, why, undo} as JSON.
    // Any program of the person's may call it, as it may SetDark, Lock or securityd's
    // SetSiteRule itself (docs/design.md, "Who may ask the shell"); one journal line
    // names the program that asked, never what it asked, so a surprise can be traced.
    QString ProfessorDo(const QString &json, const QDBusMessage &msg)
    {
        const zirah::BusCaller who = zirah::busCaller(QDBusConnection::sessionBus(), msg);   // (nobody when the bus can't say)
        const QString program = who.known() ? QFile::symLinkTarget(QStringLiteral("/proc/%1/exe").arg(who.pid)) : QString();
        qInfo().noquote() << "zirah-shell: the professor's list was asked by" << (program.isEmpty() ? QStringLiteral("a program it couldn't name") : program);
        const QVariantMap a = QJsonDocument::fromJson(json.toUtf8()).object().toVariantMap();
        msg.setDelayedReply(true);
        ProfessorActs::instance()->run(a, [msg](const QVariantMap &r) {
            QDBusConnection::sessionBus().send(msg.createReply(QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(r)).toJson(QJsonDocument::Compact))));
        });
        return {};
    }
    // The comfort settings as they are now, in a line for the model
    QString ProfessorSettingsNow() { return ProfessorActs::instance()->settingsNow(); }
    // From zirah-open (Zirah Camera read a Wi-Fi code): the card asks whether to join; "" or why not
    QString JoinWifiCode(const QString &code) { return CameraGuard::instance() ? CameraGuard::instance()->askWifi(code) : QStringLiteral("The desktop isn't ready."); }
    void SetSlideshow(const QString &interval, const QString &source) { m_c->setSlideshow(interval, source); }
    // Top bar: style, activity, size, meter.NAME (on/off), item.NAME (symbol/reading), layout,
    // preset, show.ITEM, light.NAME, keyboard (shell.h)
    void SetTopBar(const QString &key, const QString &value) { m_c->setTopBar(key, value); }
    // Control Panel's "Arrange on the bar…": the bar becomes editable (ArrangeBar.qml)
    void ArrangeTopBar() { m_c->arrangeBar(true); }
    // Ask to uninstall an app (Control Panel › Software): the shell's dialog takes it from there
    void Uninstall(const QString &appId)
    {
        if (Uninstaller *u = Uninstaller::instance()) u->ask(appId, QStringLiteral("Software"));
    }
    // The open windows as JSON: [{ id, pid, title, app, name }], for Task Manager
    QString Windows()
    {
        QJsonArray list;
        for (const QVariant &v : m_c->windows()) {
            const QVariantMap w = v.toMap();
            list.append(QJsonObject{{"id", w.value("id").toInt()}, {"pid", w.value("pid").toInt()}, {"title", w.value("title").toString()},
                                    {"app", w.value("app").toString()}, {"name", w.value("name").toString()}});
        }
        return QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact));
    }
private:
    ShellController *m_c;
};

// For pictures without a compositor (QT_QPA_PLATFORM=offscreen, a screen of
// the wanted size): ZIRAH_SHELL_PICTURE=out.png draws every shell surface
// where layer-shell would place it, on one screen-sized picture, after
// ZIRAH_SHELL_PICTURE_DELAY ms (3000), and quits. ZIRAH_SHELL_PICTURE_OPEN
// opens a panel first ("ai", "launcher", "quick:bt" …), ZIRAH_SHELL_PICTURE_TYPE
// types into the launcher and ZIRAH_SHELL_PICTURE_EXPLAIN explains a
// security question (with ZIRAH_SECURITY_SAMPLE's made-up questions).
// Nothing is registered on any bus meanwhile.
static bool pictureMode() { return !qEnvironmentVariableIsEmpty("ZIRAH_SHELL_PICTURE"); }
static void takePicture()
{
    const QString open = qEnvironmentVariable("ZIRAH_SHELL_PICTURE_OPEN");
    const QString typed = qEnvironmentVariable("ZIRAH_SHELL_PICTURE_TYPE");
    QTimer::singleShot(600, [open, typed] {
        // (the made-up notifications first, so a panel opened next has them)
        if (const QString notify = qEnvironmentVariable("ZIRAH_SHELL_PICTURE_NOTIFY"); !notify.isEmpty() && NotificationServer::instance())
            NotificationServer::instance()->sample(notify);
        // The helper's warnings (warnings.h), before a panel too (the clock's lists them): stopped,
        // stoppedwaiting, stoppedsent, why, third, frozen, battery, battery3, battery2, disk, empty
        if (const QString what = qEnvironmentVariable("ZIRAH_SHELL_PICTURE_WARNING"); !what.isEmpty()) Warnings::create(nullptr, nullptr)->sample(what);
        // Sign-ins coming back to Linux boxes (signins.h, before its card opens): "port" (the light; with _OPEN=signin its card), "which", "sent"
        if (const QString signin = qEnvironmentVariable("ZIRAH_SHELL_PICTURE_SIGNIN"); !signin.isEmpty()) SignIns::create(nullptr, nullptr)->picture(signin);
        // "arrange": arranging the top bar (ArrangeBar.qml); "quick:bt": Quick settings, with the page
        // behind a tile; a panel by its name otherwise
        if (ShellController *c = ShellController::instance(); c && open == QLatin1String("arrange")) c->arrangeBar(true);
        // "goodbye": the screen logging out shows (GoodbyeScreen.qml), without logging out
        else if (ShellController *c = ShellController::instance(); c && open == QLatin1String("goodbye")) c->sampleLeaving();
        else if (ShellController *c = ShellController::instance(); c && !open.isEmpty()) c->setOpenPanel(open.section(QLatin1Char(':'), 0, 0));
        if (const QString face = open.section(QLatin1Char(':'), 1); open.startsWith(QLatin1String("quick:")))
            QTimer::singleShot(300, [face] {
                for (QWindow *w : QGuiApplication::topLevelWindows())
                    for (QObject *o : w->findChildren<QObject *>()) if (o->property("face").isValid() && o->property("tilesH").isValid()) o->setProperty("face", face);
            });
        // Typing's windows (typing.h, clipboard.h, emoji.h), with made-up content
        if (open.startsWith(QLatin1String("clipboard")) && ClipboardHistory::instance()) ClipboardHistory::instance()->toggle();
        if (open == QLatin1String("emoji") && EmojiPicker::instance()) EmojiPicker::instance()->toggle();
        if (open.startsWith(QLatin1String("keyboard")) && Typing::instance()) Typing::instance()->setKeyboardShown(true);
        // The shortcut sheet (keysheet.h): "held", "kept find=colour", "held mac ctrl app=org.zirah.Files"
        if (const QString keys = qEnvironmentVariable("ZIRAH_SHELL_PICTURE_SHEET"); !keys.isEmpty()) KeySheet::create(nullptr, nullptr)->sample(keys);
        const QString explain = qEnvironmentVariable("ZIRAH_SHELL_PICTURE_EXPLAIN");
        for (QWindow *w : QGuiApplication::topLevelWindows()) {
            const QString type = QString::fromLatin1(w->metaObject()->className());
            if (!typed.isEmpty() && type.startsWith(QLatin1String("Launcher"))) QMetaObject::invokeMethod(w, "typeText", Q_ARG(QVariant, typed));
            // A friend who helps (src/friend): point, use, see, paused, window, ask, file
            if (const QString friends = qEnvironmentVariable("ZIRAH_SHELL_PICTURE_FRIEND"); !friends.isEmpty() && type.startsWith(QLatin1String("TopBar"))) FriendHelp::create(nullptr, nullptr)->sample(friends);
            // The weekly report (src/report): "card", or a week his card is about ("2026-W52", with _ASK)
            if (const QString weekly = qEnvironmentVariable("ZIRAH_SHELL_PICTURE_WEEKLY"); !weekly.isEmpty()) {
                if (weekly == QLatin1String("card") && type.startsWith(QLatin1String("SecurityPrompts"))) QMetaObject::invokeMethod(w, "showWeekly");
                if (QObject *panel = w->findChild<QObject *>(QStringLiteral("professorPanel")); panel && weekly != QLatin1String("card")) QMetaObject::invokeMethod(panel, "aboutWeek", Q_ARG(QVariant, weekly));
            }
            // Ask Professor (ProfessorPanel.qml), with a question asked
            if (const QString ask = qEnvironmentVariable("ZIRAH_SHELL_PICTURE_ASK"); !ask.isEmpty())
                if (QObject *panel = w->findChild<QObject *>(QStringLiteral("professorPanel"))) QMetaObject::invokeMethod(panel, "ask", Q_ARG(QVariant, ask));
            // The tour and Show me (GuideHost.qml): "tour 1.5", "show older 0"
            if (const QString guide = qEnvironmentVariable("ZIRAH_SHELL_PICTURE_GUIDE"); !guide.isEmpty())
                if (QObject *host = w->findChild<QObject *>(QStringLiteral("guideHost"))) QMetaObject::invokeMethod(host, "picture", Q_ARG(QVariant, guide));
            if (!explain.isEmpty() && type.startsWith(QLatin1String("SecurityPrompts"))) QMetaObject::invokeMethod(w, "explainQuestion", Q_ARG(QVariant, explain));
            // A notification's "⋯" menu, on a banner or in the clock's list (NotifyMenu.qml)
            if (qEnvironmentVariable("ZIRAH_SHELL_PICTURE_NOTIFY") == QLatin1String("menu") && type.startsWith(QLatin1String("SecurityPrompts")))
                QMetaObject::invokeMethod(w, "pictureMenu");
            if (qEnvironmentVariable("ZIRAH_SHELL_PICTURE_NOTIFY") == QLatin1String("list"))
                if (QObject *panel = w->findChild<QObject *>(QStringLiteral("clockPanel"))) QMetaObject::invokeMethod(panel, "pictureMenu");
        }
    });
    const int delay = qEnvironmentVariableIntValue("ZIRAH_SHELL_PICTURE_DELAY") > 0 ? qEnvironmentVariableIntValue("ZIRAH_SHELL_PICTURE_DELAY") : 3000;
    QTimer::singleShot(delay, [] {
        using LW = LayerShellQt::Window;
        // Each surface's content, with its transparency (a window's own grab
        // has none on the offscreen platform)
        QList<QQuickWindow *> windows;
        for (QWindow *w : QGuiApplication::topLevelWindows())
            if (auto *qw = qobject_cast<QQuickWindow *>(w); qw && qw->isVisible() && qw->contentItem()) windows << qw;
        std::stable_sort(windows.begin(), windows.end(), [](QQuickWindow *a, QQuickWindow *b) { return LW::get(a)->layer() < LW::get(b)->layer(); });
        auto *images = new QHash<QQuickWindow *, QImage>;
        auto *left = new int(int(windows.size()));
        auto compose = [windows, images, left] {
            if (--*left > 0) return;
            const QSize screen = QGuiApplication::primaryScreen()->size();
            int topZone = 0;
            for (QQuickWindow *qw : windows)
                if (LW *lw = LW::get(qw); lw->exclusionZone() > 0 && (lw->anchors() & LW::AnchorTop)) topZone = std::max(topZone, int(lw->exclusionZone()));
            QImage canvas(screen, QImage::Format_ARGB32_Premultiplied);
            canvas.fill(Qt::black);
            QPainter p(&canvas);
            for (QQuickWindow *qw : windows) {
                LW *lw = LW::get(qw);
                QImage img = images->value(qw);
                // (the bar's surface is taller than the bar: only its zone shows)
                if (lw->exclusionZone() > 0 && (lw->anchors() & LW::AnchorTop)) img = img.copy(0, 0, img.width(), int(lw->exclusionZone() * img.devicePixelRatio()));
                const auto a = lw->anchors();
                const QMargins m = lw->margins();
                const int zone = lw->exclusionZone() == 0 ? topZone : 0;   // a zone of 0 keeps out of the bar's
                const int x = (a & LW::AnchorLeft) && (a & LW::AnchorRight) ? m.left()
                            : (a & LW::AnchorRight) ? screen.width() - qw->width() - m.right()
                            : (a & LW::AnchorLeft) ? m.left() : (screen.width() - qw->width()) / 2;
                const int y = (a & LW::AnchorTop) ? m.top() + ((a & LW::AnchorBottom) ? 0 : zone)
                            : (a & LW::AnchorBottom) ? screen.height() - qw->height() - m.bottom() : (screen.height() - qw->height()) / 2;
                p.drawImage(x, y, img);
            }
            p.end();
            canvas.save(qEnvironmentVariable("ZIRAH_SHELL_PICTURE"));
            QCoreApplication::exit(0);
        };
        if (windows.isEmpty()) { QCoreApplication::exit(1); return; }
        for (QQuickWindow *qw : std::as_const(windows)) {
            const QSharedPointer<QQuickItemGrabResult> r = qw->contentItem()->grabToImage(qw->size());
            if (!r) { compose(); continue; }
            QObject::connect(r.data(), &QQuickItemGrabResult::ready, qw, [r, qw, images, compose] {
                images->insert(qw, r->image());
                compose();
            });
        }
    });
}

// The wait screen (zirah-wait-screen --desktop, src/greeter/waitscreen.cpp)
// covers the desktop after login until it is drawn: told so by
// $XDG_RUNTIME_DIR/zirah-desktop-ready, made once every window showing from
// the start (each screen's wallpaper, the top bar, the dock) has put its first
// picture out. After 20 s whatever happened, so it never covers a desktop
// that is there.
static void tellWhenDrawn()
{
    const QString dir = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (!dir.startsWith(u'/')) return;
    auto told = std::make_shared<bool>(false);
    // (how long it took, in the session's log: zirah-session.log)
    auto since = std::make_shared<QElapsedTimer>();
    since->start();
    auto tell = [dir, told, since] {
        if (*told) return;
        *told = true;
        qInfo("zirah-shell: the desktop is drawn, %lld ms after it began", static_cast<long long>(since->elapsed()));
        QFile f(dir + QStringLiteral("/zirah-desktop-ready"));
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) qWarning() << "zirah-shell: can't say the desktop is drawn:" << f.errorString();
    };
    auto left = std::make_shared<int>(0);
    // One more frame of a window, counted once: frameSwapped comes from the
    // render thread, queued, and a window that swaps twice before the first
    // call runs has two calls on their way however soon it's disconnected
    // (25 Dec 2026: the desktop was said to be drawn before its photo was on)
    auto afterFrame = [](QQuickWindow *qw, std::function<void()> then) {
        auto once = std::make_shared<QMetaObject::Connection>();
        auto done = std::make_shared<bool>(false);
        *once = QObject::connect(qw, &QQuickWindow::frameSwapped, qw, [once, done, then] {
            if (*done) return;
            *done = true;
            QObject::disconnect(*once);
            then();
        }, Qt::QueuedConnection);
    };
    for (QWindow *w : QGuiApplication::topLevelWindows()) {
        auto *qw = qobject_cast<QQuickWindow *>(w);
        if (!qw || !qw->isVisible()) continue;
        ++*left;
        afterFrame(qw, [left, tell] { if (--*left == 0) tell(); });
    }
    // A wallpaper's photo loads in the background (src/ui/Wallpaper.qml): on a
    // slow (emulated) computer the drawn circles showed for 5 s after sign-in
    // (24 Dec 2026), and after logging out and in again they still showed
    // through the cross-fade (0.9.8: the photo was looked at once, could be on
    // before its window had its size, and was decoded again after). Now the
    // photos of the windows showing are looked for at each look, a screen's
    // desktop made again having a new one, and each must be on (Wallpaper.qml's
    // "settled", nothing above it see-through, its window on the screen at a
    // size) at two looks in a row; then one more frame of each of their windows.
    // (looked for from the window: a QML window's items are the window's
    // children, not its content item's, so 0.9.8 never found one to wait for)
    const bool anyPhoto = [] {
        for (QWindow *w : QGuiApplication::topLevelWindows())
            if (auto *qw = qobject_cast<QQuickWindow *>(w); qw && qw->isVisible()
                && qw->findChild<QQuickItem *>(QStringLiteral("wallpaperPhoto")))
                return true;
        return false;
    }();
    if (anyPhoto) {
        ++*left;
        auto *look = new QTimer(qApp);
        look->setInterval(100);
        auto inARow = std::make_shared<int>(0);
        QObject::connect(look, &QTimer::timeout, look, [look, inARow, left, tell, afterFrame] {
            QList<QQuickWindow *> windows;
            for (QWindow *w : QGuiApplication::topLevelWindows()) {
                auto *qw = qobject_cast<QQuickWindow *>(w);
                if (!qw || !qw->isVisible()) continue;
                for (QQuickItem *p : qw->findChildren<QQuickItem *>(QStringLiteral("wallpaperPhoto"))) {
                    if (!p->isVisible()) continue;
                    bool whole = p->property("settled").toBool() && qw->isExposed() && qw->width() > 1 && qw->height() > 1;
                    for (QQuickItem *up = p->parentItem(); whole && up; up = up->parentItem()) whole = up->opacity() >= 0.999;
                    if (!whole) { *inARow = 0; return; }
                    if (!windows.contains(qw)) windows << qw;
                }
            }
            if (++*inARow < 2) return;
            look->stop();
            look->deleteLater();
            qInfo("zirah-shell: the wallpaper is on in %d window(s)", int(windows.size()));
            if (windows.isEmpty()) { if (--*left == 0) tell(); return; }
            auto frames = std::make_shared<int>(int(windows.size()));
            for (QQuickWindow *qw : windows) {
                afterFrame(qw, [frames, left, tell] { if (--*frames == 0 && --*left == 0) tell(); });
                qw->update();
            }
        });
        look->start();
    }
    if (*left == 0) tell();
    QTimer::singleShot(20000, qApp, tell);
}

static int sendAction(const QString &method, const QVariantList &args = {})
{
    QDBusInterface shell("org.zirah.Shell", "/org/zirah/Shell", "org.zirah.Shell");
    if (!shell.isValid()) { qWarning("zirah-shell: the shell is not running"); return 1; }
    QDBusReply<void> r = shell.callWithArgumentList(QDBus::Block, method, args);
    return r.isValid() ? 0 : 1;
}

/** What's set in the environment for the desktop's own windows (main) isn't for the programs it starts itself:
    they'd get a layer instead of a window, and be drawn without the graphics card. Qt has read both by the time
    the first surface is on the screen, so they're taken out again then. */
class OwnSettings : public QObject
{
public:
    using QObject::QObject;
    bool eventFilter(QObject *on, QEvent *event) override
    {
        const auto *window = event->type() == QEvent::Expose ? qobject_cast<QWindow *>(on) : nullptr;
        if (!window || !window->isExposed()) return false;
        qunsetenv("QT_WAYLAND_SHELL_INTEGRATION");
        qunsetenv("QT_QUICK_BACKEND");
        qApp->removeEventFilter(this);
        deleteLater();
        return false;
    }
};

int main(int argc, char *argv[])
{
    // Installed setgid zirah-shell (src/capture/capture.h, "Starting a
    // protected desktop program"): the code-loading variables go first, then
    // the shell proper connects to the compositor and keeps its group only
    // if that is the session's Wayfire and Wayfire started it. Services take
    // answers to security questions only from a shell that kept it. Run with
    // an action (--lock, --repaint…) it only passes it on: no group needed.
    ZirahCapture::cleanStart(argc, argv);
    if (argc > 1) ZirahCapture::giveUpGroup();
    else ZirahCapture::connectProtected(ZirahCapture::Protected::Shell);
    // The desktop before this one stopped by itself (zirah-desktop-keeper): what ended it,
    // for the professor only, and not for the programs started from here
    const QByteArray stopped = qgetenv("ZIRAH_SHELL_STOPPED");
    qunsetenv("ZIRAH_SHELL_STOPPED");

    // Must come before the application object: it switches Qt's Wayland
    // windows to the layer-shell protocol.
    LayerShellQt::Shell::useLayerShell();
    if (!gpuAccelerated() && !qEnvironmentVariableIsSet("QT_QUICK_BACKEND"))
        qputenv("QT_QUICK_BACKEND", "software");
    // Kept for the programs started from here too: Zirah's own set the same
    zirah::smallTextureSheets();

    QGuiApplication app(argc, argv);
    app.installEventFilter(new OwnSettings(&app));
    app.setApplicationName("zirah-shell");
    // A Wi-Fi card that falls over by itself is restarted from here (docs/design.md, "When Wi-Fi stops")
    NetControl::mendCardsInThisProgram();
    app.setDesktopFileName("org.zirah.Shell");
    app.setQuitOnLastWindowClosed(false);

    QCommandLineParser parser;
    parser.setApplicationDescription("The Zirah desktop shell");
    parser.addHelpOption();
    QCommandLineOption launcherOpt("toggle-launcher", "Open or close the launcher of the running shell");
    QCommandLineOption searchOpt("search", "Open the running shell's launcher in search, or close it");
    QCommandLineOption clipboardOpt("clipboard", "Open or close clipboard history (Super+V)");
    QCommandLineOption emojiOpt("emoji", "Open or close the emoji picker (Super+.)");
    QCommandLineOption lookUpOpt("look-up", "Look up the selected word, or the word after it, in the dictionary (Super+Shift+D)");
    QCommandLineOption overviewOpt("toggle-overview", "Open or close the overview of the running shell");
    QCommandLineOption windowsOpt("toggle-windows", "Show all windows of this desktop");
    QCommandLineOption lockOpt("lock", "Lock the screen");
    QCommandLineOption dumpOpt("dump", "Make the running shell write its state to its log (for debugging)");
    QCommandLineOption themeOpt("set-theme", "Switch the running shell to a theme (Frosted, Glass, Gel, Unix Classic, Gray Classic, Mono)", "name");
    QCommandLineOption repaintOpt("repaint", "Make the running shell repaint the whole screen (used after the screen locks)");
    QCommandLineOption dockOpt("set-dock", "Move the running shell's dock (bottom, left, right)", "position");
    QCommandLineOption powerOpt("power-menu", "Open the running shell's power menu (the power button)");
    QCommandLineOption cornerOpt("corner", "A hot corner was reached (tl, bl, br)", "corner");
    QCommandLineOption cornerScreenOpt("corner-screen", "With --corner: the screen it's on (Wayfire's output ID)", "id");
    QCommandLineOption invertOpt("invert", "Invert the screen's colours, or put them back");
    QCommandLineOption pinOpt("pin-on-top", "Pin the window in front on top of the others, or unpin it");
    QCommandLineOption inputOpt("input-action", "What a Mac keyboard's key or a touchpad gesture asked for (src/input-plugin)", "name");
    QCommandLineOption lendOpt("lend", "Open the running shell's Lend this computer sheet");
    QCommandLineOption lendNoteOpt("lend-note", "Open the running shell's note of a lending (its id, yyyyMMdd-HHmmss)", "id");
    QCommandLineOption professorOpt("professor", "Open or close Ask Professor, or give the keyboard to the card that's up (Super+F1)");
    parser.addOptions({clipboardOpt, emojiOpt, lookUpOpt, inputOpt, professorOpt, lendOpt, lendNoteOpt});
    parser.addOptions({pinOpt, launcherOpt, searchOpt, overviewOpt, windowsOpt, lockOpt, dumpOpt, repaintOpt, themeOpt, dockOpt, powerOpt, cornerOpt, cornerScreenOpt, invertOpt});
    parser.process(app);
    if (parser.isSet(launcherOpt)) return sendAction("ToggleLauncher");
    if (parser.isSet(searchOpt)) return sendAction("OpenSearch");
    if (parser.isSet(clipboardOpt)) return sendAction("OpenClipboard");
    if (parser.isSet(emojiOpt)) return sendAction("OpenEmoji");
    if (parser.isSet(professorOpt)) return sendAction("Professor");
    // (with a word after it: that word, from an app's right-click Look Up)
    if (parser.isSet(lookUpOpt)) return sendAction("LookUp", {parser.positionalArguments().join(QLatin1Char(' ')).left(80)});
    if (parser.isSet(overviewOpt)) return sendAction("ToggleOverview");
    if (parser.isSet(windowsOpt)) return sendAction("ToggleWindows");
    if (parser.isSet(lockOpt)) return sendAction("Lock");
    if (parser.isSet(dumpOpt)) return sendAction("Dump");
    if (parser.isSet(repaintOpt)) return sendAction("Repaint");
    if (parser.isSet(lendOpt)) return sendAction("Lend");
    if (parser.isSet(lendNoteOpt)) {
        const QString id = parser.value(lendNoteOpt);
        if (!QRegularExpression(QStringLiteral("^\\d{8}-\\d{6}$")).match(id).hasMatch()) { qWarning("zirah-shell: --lend-note wants a lending's id, yyyyMMdd-HHmmss"); return 2; }
        return sendAction("LendNote", {id});
    }
    if (parser.isSet(themeOpt)) return sendAction("SetTheme", {parser.value(themeOpt)});
    if (parser.isSet(dockOpt)) return sendAction("SetDockPosition", {parser.value(dockOpt)});
    if (parser.isSet(powerOpt)) return sendAction("TogglePanel", {QStringLiteral("power")});
    if (parser.isSet(cornerOpt) && parser.isSet(cornerScreenOpt))
        return sendAction("CornerOn", {parser.value(cornerOpt), parser.value(cornerScreenOpt).toInt()});
    if (parser.isSet(cornerOpt)) return sendAction("Corner", {parser.value(cornerOpt)});
    if (parser.isSet(invertOpt)) return sendAction("ToggleInvert");
    if (parser.isSet(pinOpt)) return sendAction("PinOnTop");
    if (parser.isSet(inputOpt)) return sendAction("InputAction", {parser.value(inputOpt)});

    QIcon::setFallbackThemeName("Adwaita");
    QIcon::setThemeName("Papirus");
    // Apps started from the launcher, dock and desktop come forward with a
    // token for the click (src/common/activation.h), also when already open
    zirah::useActivationTokens();

    QQmlApplicationEngine engine;
    engine.addImageProvider("icon", new IconProvider);
    // The same, under the name Zirah.Ui's AppIcon uses in every program
    engine.addImageProvider("themeicon", new IconProvider);
    // Clipboard history's pictures (clipboard.h)
    engine.addImageProvider("clipboard", new ClipboardImages);
    // Each screen's wallpaper, kept only on the graphics card (wallpaperonce.h)
    engine.addImageProvider("wallpaper", new zirah::WallpaperImages);

    // One controller for the whole shell.
    ShellController *controller = nullptr;
    registerClouds(engine);   // the Clouds singleton: the top bar's cloud capsule (src/clouds)
    engine.loadFromModule("Zirah.Shell", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    zirah::paintWholeFramesForAllWindows();
    if (!pictureMode()) tellWhenDrawn();
    controller = ShellController::instance();
    if (!controller) { qWarning("zirah-shell: controller not created"); return 1; }
    if (pictureMode()) {
        takePicture();
        return app.exec();
    }

    ShellBus bus(controller);
    QDBusConnection session = QDBusConnection::sessionBus();
    if (!session.registerObject("/org/zirah/Shell", &bus, QDBusConnection::ExportAllSlots)
        || !session.registerService("org.zirah.Shell"))
        qWarning() << "zirah-shell: could not register on the session bus:" << session.lastError().message();
    // Remote desktop's door (opened when the security service says it's on)
    RemoteDesktop::create(nullptr, nullptr);
    // The Wi-Fi password and Bluetooth pairing questions, for every app
    WifiAgent::create(nullptr, nullptr);
    // The camera's questions (WirePlumber's Zirah hook) and Wi-Fi codes (Zirah Camera)
    CameraGuard::create(nullptr, nullptr);
    BtAgent::create(nullptr, nullptr);
    // Zirah for Mac: the clipboard, Finder drops and the window's sharpness (maclink.h; nothing elsewhere)
    MacLink::create(nullptr, nullptr);
    // The desktop's notification server (org.freedesktop.Notifications)
    if (!NotificationServer::create(nullptr, nullptr)->registerOnBus())
        qWarning() << "zirah-shell: could not become the notification server:" << session.lastError().message();
    // Typing help (sticky, slow and bounce keys) and visual alerts (a11ykeys.h)
    A11yKeys::create(nullptr, nullptr);
    // Voice typing: Ctrl twice from the start (voicetyping.h)
    VoiceTyping::create(nullptr, nullptr);
    // Read aloud: Super+R and Zirah's apps (org.zirah.Shell.ReadAloud, readaloud.h)
    ReadAloud::create(nullptr, nullptr);
    // Apps that stop or freeze, the battery, the disk (warnings.h)
    Warnings::create(nullptr, nullptr);
    if (!stopped.isEmpty()) QTimer::singleShot(2500, Warnings::instance(), [signal = stopped.toInt()] { Warnings::instance()->desktopCameBack(signal); });
    // The network's notes: a VPN that dropped, a metered network, the hotspot
    // turning itself off (NetExtras is the QML singleton the panels use)
    NetNotes netNotes(engine.singletonInstance<NetExtras *>("Zirah.Shell", "NetExtras"));
    // Travel mode: what the desktop holds while away, and the trip's drive back in (src/travel)
    TravelGuard *travelGuard = TravelGuard::create(nullptr, nullptr);
    // Help from a friend: the line, the covers, the key that stops it (src/friend)
    FriendHelp::create(nullptr, nullptr);
    // Widgets on the desktop and plugins on the bar: the widget host, a child
    // without the shell's group or descriptors (plugins.h, src/widgets/CONTRACT.md),
    // once the desktop is drawn
    QTimer::singleShot(4000, PluginHost::create(nullptr, nullptr), &PluginHost::start);
    // Drives you plug in are mounted for you (the desktop, Files, Backup)
    DriveMounter drives;
    QObject::connect(&drives, &DriveMounter::mounted, travelGuard, &TravelGuard::driveHere);
    QObject::connect(travelGuard, &TravelGuard::wanted, &drives, &DriveMounter::mountNow);
    QTimer::singleShot(7000, travelGuard, &TravelGuard::atStart);
    QObject::connect(&drives, &DriveMounter::mounted, controller, &ShellController::offerStickCheck);
    // Chromium-based and Electron apps already installed get Wayland's and the
    // input method's switches, a little after login (chromiumflags.h)
    QTimer::singleShot(20000, [] { (void)QtConcurrent::run([] { zirah::chromium::sweep(); }); });

    // Zirah Workflows: its keys, the top bar's pill, the clipboard box (workflowbridge.h)
    WorkflowBridge::create(nullptr, nullptr);

    return app.exec();
}

#include "main.moc"
