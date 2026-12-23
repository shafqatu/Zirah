#include "once.h"

#include "../common/once.h"
#include "clipboard.h"
#include "emoji.h"
#include "language.h"
#include "lookup.h"
#include "shell.h"
#include "wayfire.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QProcess>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QScreen>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static OnceLockers *s_instance = nullptr;

namespace {
constexpr int kFileMax = 256 * 1024;     // bytes of one state file
constexpr int kLockersMax = 64;
constexpr int kAgainAfter = 60 * 1000;   // a question put away isn't asked again before this
constexpr int kStart = 3000;             // nothing asks this soon after the shell started
constexpr int kSameClick = 700;          // the chip's press took the panel's keyboard away, and closed it
const QLatin1String kPanel("once:");

QString stateDir()
{
    const QString sample = qEnvironmentVariable("ZIRAH_ONCE_DIR");
    if (!sample.isEmpty()) return sample;
    QString run = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (run.isEmpty()) run = QStringLiteral("/run/user/%1").arg(::getuid());
    return run + QStringLiteral("/zirah-once");
}

// One line of plain words: no control characters, and none that turn the line
// round (a file can be called "invoice<turn>fdp.exe"). The two that join
// letters in Urdu and Hindi stay.
QString plain(const QJsonValue &value, int max)
{
    QString out;
    for (const QChar c : value.toString().left(4 * max)) {
        if (c == u'\u200c' || c == u'\u200d') { out += c; continue; }
        switch (c.category()) {
        case QChar::Other_Control:
        case QChar::Separator_Line:
        case QChar::Separator_Paragraph: out += u' '; break;
        case QChar::Other_Format: break;
        default: out += c;
        }
    }
    out = out.simplified();
    return out.size() > max ? out.left(max - 1) + u'…' : out;
}

// The file as it is now, or {}: a plain file of a sensible size, and nothing
// that could keep the shell waiting (a pipe)
QJsonObject readState(const QString &path)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return {};
    QFile f;
    struct stat st {};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size > kFileMax || !f.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return {};
    }
    return QJsonDocument::fromJson(f.read(kFileMax)).object();
}

double number(const QJsonValue &v, double max)
{
    const double d = v.toDouble(0);
    return std::isfinite(d) ? std::clamp(d, 0.0, max) : 0;
}

// For QML, or {} when it isn't one that's open
QVariantMap locker(const QString &id, const QJsonObject &o)
{
    const QString state = o.value(QLatin1String("state")).toString();
    if (o.value(QLatin1String("id")).toString() != id) return {};
    if (state != QLatin1String("starting") && state != QLatin1String("open") && state != QLatin1String("closing")) return {};
    QString kind = o.value(QLatin1String("kind")).toString();
    if (!QStringList{QStringLiteral("windows"), QStringLiteral("linux"), QStringLiteral("link")}.contains(kind)) kind = QStringLiteral("document");
    QString name = plain(o.value(QLatin1String("name")), 120);
    if (name.isEmpty()) name = plain(QFileInfo(o.value(QLatin1String("file")).toString()).fileName(), 120);
    if (name.isEmpty()) name = id;
    const QString title = plain(o.value(QLatin1String("title")), 120);

    QStringList sites, programs;
    const QJsonArray tried = o.value(QLatin1String("tried")).toArray();
    for (qsizetype i = tried.size() - 1; i >= 0 && sites.size() < 40; --i)
        if (const QString site = plain(tried.at(i).toObject().value(QLatin1String("name")), 80); !site.isEmpty() && !sites.contains(site)) sites << site;
    for (const QJsonValue &v : o.value(QLatin1String("programs")).toArray()) {
        if (const QString p = plain(v, 80); !p.isEmpty() && programs.size() < 200) programs << p;
    }
    const QJsonObject written = o.value(QLatin1String("written")).toObject(), page = o.value(QLatin1String("page")).toObject();
    const double progress = o.value(QLatin1String("progress")).toDouble(-1);
    return {{QStringLiteral("id"), id}, {QStringLiteral("kind"), kind}, {QStringLiteral("state"), state},
            {QStringLiteral("name"), name}, {QStringLiteral("title"), title.isEmpty() ? name : title},
            {QStringLiteral("app"), plain(o.value(QLatin1String("app")), 60)}, {QStringLiteral("from"), plain(o.value(QLatin1String("from")), 60)},
            {QStringLiteral("file"), plain(QFileInfo(o.value(QLatin1String("file")).toString()).fileName(), 120)},
            {QStringLiteral("step"), plain(o.value(QLatin1String("step")), 160)},
            {QStringLiteral("progress"), progress >= 0 && progress <= 1 ? progress : -1.0},
            {QStringLiteral("started"), number(o.value(QLatin1String("started")), 1e11)},
            {QStringLiteral("online"), o.value(QLatin1String("online")).toBool()}, {QStringLiteral("asks"), o.value(QLatin1String("asks")).toBool()},
            {QStringLiteral("sites"), sites}, {QStringLiteral("programs"), programs},
            {QStringLiteral("files"), int(number(written.value(QLatin1String("files")), 1e9))},
            {QStringLiteral("bytes"), number(written.value(QLatin1String("bytes")), 1e15)},
            {QStringLiteral("page"), QVariantMap{{QStringLiteral("host"), plain(page.value(QLatin1String("host")), 120)},
                                                 {QStringLiteral("password"), page.value(QLatin1String("password")).toBool()},
                                                 {QStringLiteral("saved"), page.value(QLatin1String("saved")).toBool()},
                                                 {QStringLiteral("known"), page.value(QLatin1String("known")).toBool()}}}};
}

// The emoji picker, the clipboard or Look up is open: a panel would close it
bool cardOpen()
{
    const EmojiPicker *e = EmojiPicker::instance();
    const ClipboardHistory *c = ClipboardHistory::instance();
    const LookUpCard *l = LookUpCard::existing();
    return (e && e->isOpen()) || (c && c->isOpen()) || (l && l->isOpen());
}
}

OnceLockers::OnceLockers(QObject *parent)
    : QObject(parent), m_dir(stateDir()), m_sample(!qEnvironmentVariableIsEmpty("ZIRAH_ONCE_DIR"))
{
    s_instance = this;
    m_clock.start();
    m_now = QDateTime::currentSecsSinceEpoch();

    // A keeper may write several times in a row: one look at all of them
    m_reread.setSingleShot(true);
    m_reread.setInterval(100);
    connect(&m_reread, &QTimer::timeout, this, &OnceLockers::read);
    m_reset.setSingleShot(true);
    m_reset.setInterval(300);
    connect(&m_reset, &QTimer::timeout, this, &OnceLockers::readSettings);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &path) {
        if (path == m_dir) m_reread.start(); else m_reset.start();
    });
    m_tick.setInterval(15000);
    connect(&m_tick, &QTimer::timeout, this, &OnceLockers::tick);

    const bool picture = !qEnvironmentVariableIsEmpty("ZIRAH_SHELL_PICTURE");
    if (!m_sample && !picture && QFile::exists(QLatin1String(zirah::once::kProgram))) run({QStringLiteral("tidy")});
    watch();
    readSettings();
    read();

    if (ShellController *shell = ShellController::instance()) {
        connect(shell, &ShellController::openPanelChanged, this, &OnceLockers::panelMoved);
        connect(shell->ipc(), &WayfireIpc::connectedChanged, this, [this] { applySettings(true); });
        applySettings(true);
    }
}

OnceLockers *OnceLockers::instance() { return s_instance; }

OnceLockers *OnceLockers::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance) new OnceLockers;
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

// ---- What's open -------------------------------------------------------------------

void OnceLockers::watch()
{
    const QStringList watched = m_watcher.directories();
    if (!watched.contains(m_dir)) {
        if (!m_sample) ::mkdir(QFile::encodeName(m_dir).constData(), 0700);
        if (QFileInfo(m_dir).isDir()) m_watcher.addPath(m_dir);
    }
    const QString settings = QFileInfo(zirah::once::Settings::path()).path();
    if (!watched.contains(settings) && QFileInfo(settings).isDir()) m_watcher.addPath(settings);
}

void OnceLockers::read()
{
    watch();   // (the folder may have gone, and come back)
    static const QRegularExpression wanted(QStringLiteral("^([0-9a-f]{8})\\.json$"));
    QVariantMap lockers;
    for (const QString &file : QDir(m_dir).entryList({QStringLiteral("*.json")}, QDir::Files | QDir::NoSymLinks, QDir::Name)) {
        const QRegularExpressionMatch m = wanted.match(file);
        if (!m.hasMatch() || lockers.size() >= kLockersMax) continue;
        const QString id = m.captured(1);
        QVariantMap one = locker(id, readState(m_dir + QLatin1Char('/') + file));
        if (one.isEmpty()) continue;
        // What was pressed has been done
        const QString busy = m_busy.value(id);
        if (busy == QLatin1String("online") && one.value(QStringLiteral("online")).toBool()) m_busy.remove(id);
        one.insert(QStringLiteral("busy"), m_busy.value(id));
        lockers.insert(id, one);
    }
    QStringList ids = lockers.keys();
    std::stable_sort(ids.begin(), ids.end(), [&lockers](const QString &a, const QString &b) {
        return lockers.value(a).toMap().value(QStringLiteral("started")).toDouble() < lockers.value(b).toMap().value(QStringLiteral("started")).toDouble();
    });
    const auto gone = [&lockers](const QString &id) { return !lockers.contains(id); };
    m_busy.removeIf([&gone](auto it) { return gone(it.key()); });
    m_seen.removeIf([&gone](auto it) { return gone(it.key()); });

    if (lockers != m_lockers) {
        m_lockers = lockers;
        m_now = QDateTime::currentSecsSinceEpoch();
        emit nowChanged();
        emit lockersChanged();
    }
    if (ids != m_ids) {
        m_ids = ids;
        emit idsChanged();
    }
    if (m_ids.isEmpty()) m_tick.stop(); else if (!m_tick.isActive()) m_tick.start();

    ShellController *shell = ShellController::instance();
    if (!shell) return;
    // The panel of one that's gone closes, and the list of none
    if (!m_panel.isEmpty() && gone(m_panel)) shell->closePanels();
    else if (m_ids.isEmpty() && shell->openPanel() == QLatin1String("once")) shell->closePanels();
    // Answered elsewhere (its own window, the command)
    else if (m_asking && !m_panel.isEmpty()) {
        const QVariantMap l = m_lockers.value(m_panel).toMap();
        if (!l.value(QStringLiteral("asks")).toBool() || l.value(QStringLiteral("online")).toBool()) shell->closePanels();
    }
    QMetaObject::invokeMethod(this, &OnceLockers::consider, Qt::QueuedConnection);
}

void OnceLockers::tick()
{
    m_now = QDateTime::currentSecsSinceEpoch();
    emit nowChanged();
    read();
}

QString OnceLockers::sizeText(double bytes) const
{
    // "38 MB", "4.2 MB": one decimal only between 1 and 10 of a unit, from the megabytes up
    const qint64 b = qint64(std::clamp(bytes, 0.0, 1e15));
    const bool decimal = (b >= 1'000'000 && b < 10'000'000) || (b >= 1'000'000'000 && b < 10'000'000'000);
    return QLocale().formattedDataSize(b, decimal ? 1 : 0, QLocale::DataSizeSIFormat);
}

QString OnceLockers::ageText(double started, qint64 now) const
{
    const int minutes = started > 0 ? int(std::clamp((double(now) - started) / 60, 0.0, 60.0 * 24 * 365)) : 0;
    const auto n = [](int v) { return zirah::language::digits(QString::number(v)); };
    if (minutes < 1) return {};
    return minutes < 60 ? tr("%1 min").arg(n(minutes)) : tr("%1 h %2 min").arg(n(minutes / 60), n(minutes % 60));
}

// ---- The panel of one ----------------------------------------------------------------

void OnceLockers::setPill(const QRectF &pill)
{
    if (m_pill == pill) return;
    m_pill = pill;
    emit pillChanged();
}

QRectF OnceLockers::panelAt() const
{
    if (!m_underPill) return m_chip;
    // The bar is turned round in a language read from the right, the panel's place is the screen's
    QRectF at = m_pill;
    if (!zirah::language::rightToLeft()) return at;
    for (const QScreen *s : QGuiApplication::screens())
        if (s->name() == m_panelScreen) at.moveLeft(s->geometry().width() - at.x() - at.width());
    return at;
}

void OnceLockers::openPanel(const QString &id)
{
    ShellController *shell = ShellController::instance();
    if (!shell || !m_lockers.contains(id)) return;
    m_next = id;
    m_underPill = true;
    m_asking = false;
    m_panelScreen = shell->mainScreen();
    shell->setOpenPanel(kPanel + id);
}

void OnceLockers::chipClicked(const QJsonObject &data)
{
    ShellController *shell = ShellController::instance();
    if (!shell || data.value(QLatin1String("kind")).toString() != QLatin1String("chip")) return;
    const QString id = data.value(QLatin1String("once")).toString();
    if (!m_lockers.contains(id)) read();   // (just opened: its file may not have been read yet)
    if (!m_lockers.contains(id)) return;

    const bool shown = m_panel == id;
    // A second click closes it, and so does a first one's press: that gave the
    // window the keyboard, which closed the panel before the click got here
    if (!shown && m_closed == id && m_clock.elapsed() - m_closedAt < kSameClick) { m_closed.clear(); return; }
    if (shown && !m_asking) { shell->closePanels(); return; }

    const auto at = [&data](const char *key) { return int(std::lround(std::clamp(data.value(QLatin1String(key)).toDouble(), -1e5, 1e5))); };
    const QString output = data.value(QLatin1String("output")).toString();
    const QList<QScreen *> screens = QGuiApplication::screens();
    const bool known = std::any_of(screens.begin(), screens.end(), [&output](const QScreen *s) { return s->name() == output; });
    m_chip = QRectF(at("x"), at("y"), at("width"), at("height"));
    m_underPill = !known;
    m_panelScreen = known ? output : shell->mainScreen();
    m_asking = false;
    // (it asked by itself: now it moves to the chip, and takes the keyboard)
    if (shown) { emit panelChanged(); return; }
    m_next = id;
    shell->setOpenPanel(kPanel + id);
}

// The shell's open panel changed: one of ours, or no longer
void OnceLockers::panelMoved()
{
    ShellController *shell = ShellController::instance();
    const QString open = shell->openPanel();
    const QString now = open.startsWith(kPanel) ? open.mid(kPanel.size()) : QString();
    if (now != m_panel) {
        if (!m_panel.isEmpty()) {
            m_closed = m_panel;
            m_closedAt = m_clock.elapsed();
            // Closed, not covered by another panel: a question in it was put away
            if (open.isEmpty() || !now.isEmpty()) seen(m_panel);
        }
        m_panel = now;
        if (now.isEmpty()) {
            m_asking = false;
        } else if (m_next != now) {   // opened by its name (pictures of the shell)
            m_underPill = true;
            m_asking = false;
            m_panelScreen = shell->mainScreen();
        }
        m_next.clear();
        emit panelChanged();
        if (!now.isEmpty() && !m_lockers.contains(now)) QMetaObject::invokeMethod(shell, [shell] { shell->closePanels(); }, Qt::QueuedConnection);
    }
    if (open.isEmpty()) QMetaObject::invokeMethod(this, &OnceLockers::consider, Qt::QueuedConnection);
}

// ---- "Let it go online?" ------------------------------------------------------------

bool OnceLockers::wantsAnswer(const QString &id) const
{
    const QVariantMap l = m_lockers.value(id).toMap();
    if (!l.value(QStringLiteral("asks")).toBool() || l.value(QStringLiteral("online")).toBool() || !l.value(QStringLiteral("busy")).toString().isEmpty()) return false;
    if (l.value(QStringLiteral("kind")).toString() == QLatin1String("link") || l.value(QStringLiteral("state")).toString() == QLatin1String("closing")) return false;
    const auto it = m_seen.constFind(id);
    if (it == m_seen.constEnd()) return true;
    if (m_clock.elapsed() - it->at < kAgainAfter) return false;
    const QStringList sites = l.value(QStringLiteral("sites")).toStringList();
    return std::any_of(sites.begin(), sites.end(), [it](const QString &s) { return !it->sites.contains(s); });
}

// It asks by itself, but never over something the person opened: that closes first
void OnceLockers::consider()
{
    ShellController *shell = ShellController::instance();
    if (!shell || !shell->openPanel().isEmpty() || cardOpen()) return;
    // Not while the desktop comes up: the bar, which it hangs from, has no places yet
    if (const qint64 wait = kStart - m_clock.elapsed(); wait > 0) { QTimer::singleShot(int(wait) + 1, this, &OnceLockers::consider); return; }
    for (const QString &id : std::as_const(m_ids)) {
        if (!wantsAnswer(id)) continue;
        m_next = id;
        m_underPill = true;
        m_asking = true;
        m_panelScreen = shell->mainScreen();
        shell->setOpenPanel(kPanel + id);
        return;
    }
}

void OnceLockers::seen(const QString &id)
{
    const QVariantMap l = m_lockers.value(id).toMap();
    if (!l.value(QStringLiteral("asks")).toBool()) return;
    const QStringList sites = l.value(QStringLiteral("sites")).toStringList();
    m_seen.insert(id, {m_clock.elapsed(), QSet<QString>(sites.begin(), sites.end())});
}

// ---- What's pressed ------------------------------------------------------------------

void OnceLockers::run(const QStringList &args) const
{
    if (m_sample) return;
    if (!QProcess::startDetached(QLatin1String(zirah::once::kProgram), args)) qWarning() << "zirah-shell: zirah-once didn't start" << args;
}

// The button rests until the keeper has done it (or a few seconds, if it can't)
void OnceLockers::pressed(const QString &id, const QString &what)
{
    m_busy.insert(id, what);
    QTimer::singleShot(8000, this, [this, id, what] { if (m_busy.value(id) == what) { m_busy.remove(id); read(); } });
}

void OnceLockers::letOnline(const QString &id)
{
    if (!m_lockers.contains(id) || !m_busy.value(id).isEmpty()) return;
    pressed(id, QStringLiteral("online"));
    run({QStringLiteral("online"), id});
    if (ShellController *shell = ShellController::instance(); shell && m_asking && m_panel == id) shell->closePanels();
    read();
}

void OnceLockers::throwAway(const QString &id)
{
    if (!m_lockers.contains(id) || m_busy.value(id) == QLatin1String("throw")) return;
    pressed(id, QStringLiteral("throw"));
    run({QStringLiteral("throw"), id});
    if (ShellController *shell = ShellController::instance(); shell && m_panel == id) shell->closePanels();
    read();
}

bool OnceLockers::throwAllAway()
{
    if (m_ids.isEmpty()) return false;
    for (const QString &id : std::as_const(m_ids)) pressed(id, QStringLiteral("throw"));
    run({QStringLiteral("throw"), QStringLiteral("all")});
    if (ShellController *shell = ShellController::instance()) shell->closePanels();
    read();
    return true;
}

// ---- The compositor's part --------------------------------------------------------------

void OnceLockers::readSettings()
{
    watch();
    m_copyOut = zirah::once::Settings::load().clipboard == QLatin1String("both");
    applySettings(false);
}

void OnceLockers::applySettings(bool again)
{
    ShellController *shell = ShellController::instance();
    if (!shell || !shell->ipc()->connected()) return;
    // Each by itself: Wayfire refuses them all when it doesn't know one, and
    // reads all its settings again for each, so only what's new is sent
    const auto set = [shell](const QString &option, const QJsonValue &value) {
        shell->ipc()->call(QStringLiteral("wayfire/set-config-options"), QJsonObject{{option, value}}, [option](const QJsonObject &r) {
            if (r.contains(QLatin1String("error"))) qWarning("zirah-shell: %s: %s", qPrintable(option), qPrintable(r.value(QLatin1String("error")).toString()));
        });
    };
    if (again || !m_labelSent) {
        set(QStringLiteral("zirah-decoration/once_label"), tr("Just this once"));
        // (and the Window word after the buttons of every frame Zirah draws: src/decoration)
        set(QStringLiteral("zirah-decoration/menu_label"), tr("Window"));
    }
    m_labelSent = true;
    if (again || m_copyOutSent != m_copyOut) set(QStringLiteral("zirah-desktop/once_copy_out"), m_copyOut);
    m_copyOutSent = m_copyOut;
}
