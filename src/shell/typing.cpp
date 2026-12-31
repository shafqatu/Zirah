#include "typing.h"
#include "lockscreen.h"
#include "typingflags.h"

#include "a11ykeys.h"
#include "cjkfonts.h"
#include "passwordboxes.h"
#include "shell.h"
#include "virtualkeyboard.h"

#include <QDBusConnection>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QInputDevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QSaveFile>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <algorithm>
#include <cerrno>
#include <memory>
#include <fcntl.h>
#include <linux/close_range.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

static QVariantMap methodFrom(const QString &entry);
namespace {
Typing *s_instance = nullptr;

const char *kFcitx = "/usr/bin/fcitx5";
// Fcitx's add-ons, and nothing else (--disable=all): the Wayland frontend and
// its input-method-v1 link, the candidate list, keyboard layouts, Zirah's
// own link, and the language engines in the image (fcitx5-chinese-addons,
// fcitx5-hangul, fcitx5-m17n for Pashto phonetic) or in add-ons (Mozc). Never: dbus, dbusfrontend, kimpanel,
// virtualkeyboard, clipboard, notificationitem, xcb/xim, cloudpinyin.
const char *kAddons = "wayland,waylandim,classicui,keyboard,zirah,"
                      "pinyin,table,punctuation,fullwidth,chttrans,pinyinhelper,hangul,mozc,m17n";
constexpr int kMaxCommit = 32 * 1024;     // bigger text goes by the clipboard
constexpr int kWaitMs = 600;              // for a text box to have the focus again

QString configDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/fcitx5");
}

bool writeFile(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(data);
    return f.commit();
}

// Fcitx's settings Zirah decides: Ctrl+Space steps through the ways to type
// (one choice for every window), Super+Space stays search's, Fcitx's own
// "which input method" popups stay off (the shell draws its strip), and no
// input method in password fields
const char *kGlobalConfig =
    "# Written by the Zirah shell (src/shell/typing.cpp); Language & Region › Typing changes it\n"
    "[Hotkey]\nEnumerateWithTriggerKeys=False\nEnumerateSkipFirst=False\nModifierOnlyKeyTimeout=250\n"
    "[Hotkey/TriggerKeys]\n0=Zenkaku_Hankaku\n1=Hangul\n"
    "%ALT%"
    "[Hotkey/EnumerateForwardKeys]\n0=Control+space\n"
    "[Hotkey/EnumerateBackwardKeys]\n0=Control+Shift+space\n"
    "[Hotkey/EnumerateGroupForwardKeys]\n[Hotkey/EnumerateGroupBackwardKeys]\n"
    "[Hotkey/ActivateKeys]\n[Hotkey/DeactivateKeys]\n"
    "[Hotkey/PrevPage]\n0=Up\n[Hotkey/NextPage]\n0=Down\n"
    "[Hotkey/PrevCandidate]\n0=Shift+Tab\n[Hotkey/NextCandidate]\n0=Tab\n"
    "[Hotkey/TogglePreedit]\n"
    "[Behavior]\nActiveByDefault=False\nresetStateWhenFocusIn=No\nShareInputState=All\nPreeditEnabledByDefault=True\n"
    "ShowInputMethodInformation=False\nshowInputMethodInformationWhenFocusIn=False\nCompactInputMethodInformation=True\n"
    "ShowFirstInputMethodInformation=False\nDefaultPageSize=5\nOverrideXkbOption=False\nPreloadInputMethod=True\n"
    "AllowInputMethodForPassword=False\nShowPreeditForPassword=False\nAutoSavePeriod=30\n";
}   // namespace

// ---- Control Panel's door: org.zirah.Shell.Typing at /org/zirah/Shell/Typing
class TypingBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Shell.Typing")
public:
    explicit TypingBus(Typing *t) : QObject(t), m_t(t)
    {
        connect(t, &Typing::methodsChanged, this, &TypingBus::Changed);
        connect(t, &Typing::currentChanged, this, &TypingBus::Changed);
        connect(t, &Typing::readyChanged, this, &TypingBus::Changed);
        connect(t, &Typing::availableChanged, this, &TypingBus::Changed);
    }
public slots:
    /** {"ready", "current", "methods": [...], "available": [...]} as JSON */
    QString State() { return m_t->stateJson(); }
    void SetMethods(const QStringList &ids) { m_t->setMethods(ids); }
    void SwitchTo(const QString &id) { m_t->switchTo(id); }
    /** Ask Fcitx again for what's installed (after an add-on came) */
    void Refresh() { m_t->refresh(); }
signals:
    void Changed();
private:
    Typing *m_t;
};

Typing::Typing(QObject *parent) : QObject(parent)
{
    s_instance = this;
    m_waitTimer.setSingleShot(true);
    connect(&m_waitTimer, &QTimer::timeout, this, [this] { flushWaiting(false); });
    m_switchTimer.setSingleShot(true);
    m_switchTimer.setInterval(1400);
    connect(&m_switchTimer, &QTimer::timeout, this, [this] { m_switching = false; emit switchingChanged(); });

    auto *bus = new TypingBus(this);
    QDBusConnection::sessionBus().registerObject(QStringLiteral("/org/zirah/Shell/Typing"), bus,
                                                 QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals);
    // After the shell's own windows are up: the virtual keyboard, then Fcitx
    // Pictures of the shell (ZIRAH_SHELL_PICTURE): made-up ways to type, and
    // Pinyin composing on the on-screen keyboard's strip
    if (!qEnvironmentVariableIsEmpty("ZIRAH_SHELL_PICTURE")) {
        // (ZIRAH_SHELL_PICTURE_WAYS=pk: Urdu and Pashto, two from one country, and English)
        if (qEnvironmentVariable("ZIRAH_SHELL_PICTURE_WAYS") == QLatin1String("pk")) {
            for (const char *e : {"keyboard-pk-urd-crulp\x1fKeyboard - Urdu (CRULP)\x1f\x1f\x1fur", "m17n_ps_phonetic-pk\x1fPashto phonetic\x1f\x1fپښ\x1fps",
                                  "keyboard-us\x1fKeyboard - English (US)\x1f\x1f\x1f" "en"})
                m_methods.append(methodFrom(QString::fromUtf8(e)));
        } else {
            for (const char *e : {"keyboard-gb\x1fKeyboard - English (UK)\x1f\x1f\x1f" "en", "pinyin\x1fPinyin\x1f拼音\x1f拼\x1fzh_CN",
                                  "mozc\x1fMozc\x1f\x1fあ\x1fja"})
                m_methods.append(methodFrom(QString::fromUtf8(e)));
        }
        zirah::typingflags::addFlags(m_methods, QStringLiteral("pk"));
        m_current = qEnvironmentVariable("ZIRAH_SHELL_PICTURE_OPEN") == QLatin1String("keyboard-pinyin") ? QStringLiteral("pinyin") : m_methods.first().toMap().value("id").toString();
        m_ready = true;
        if (m_current == QLatin1String("pinyin")) {
            m_textFocus = true;
            m_preedit = QStringLiteral("jian'mian");
            m_candidates = {QStringLiteral("见面"), QStringLiteral("见"), QStringLiteral("件"), QStringLiteral("建"), QStringLiteral("间")};
            m_hasNext = true;
        }
        return;
    }
    QTimer::singleShot(0, this, [this] {
        // Language & Region's switch for Shift: Fcitx's settings again, read again
        if (ShellController *c = ShellController::instance()) {
            m_shiftLatin = shiftLatin();
            connect(c, &ShellController::settingsChanged, this, [this] {
                if (shiftLatin() == m_shiftLatin) return;
                m_shiftLatin = shiftLatin();
                writeConfig();
                send({QStringLiteral("reload"), QStringLiteral("all")});
            });
        }
        m_vk = new VirtualKeyboard(this);
        // The shell's own password boxes (the administrator card, Wi-Fi, VPN)
        // reach Fcitx as password boxes every time (passwordboxes.h)
        zirah::keepPasswordBoxesPrivate();
        m_cjkSeen = zirah::cjk::present();
        // An add-on that joins while this session runs (Live=yes): zirah-updated
        // says Changed; the fonts or Fcitx's input methods may be new
        m_systemTimer.setSingleShot(true);
        m_systemTimer.setInterval(1500);
        connect(&m_systemTimer, &QTimer::timeout, this, &Typing::checkSystem);
        QDBusConnection::systemBus().connect(QStringLiteral("org.zirah.Updates"), QStringLiteral("/org/zirah/Updates"),
                                             QStringLiteral("org.zirah.Updates1"), QStringLiteral("Changed"), &m_systemTimer, SLOT(start()));
        start();
    });
}

Typing::~Typing()
{
    m_quitting = true;
    stopFcitx();
    if (s_instance == this) s_instance = nullptr;
}

Typing *Typing::instance()
{
    return s_instance;
}

Typing *Typing::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance) new Typing();
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

QString Typing::currentShort() const
{
    for (const QVariant &v : m_methods) {
        const QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("id")).toString() == m_current) return m.value(QStringLiteral("short")).toString();
    }
    return m_methods.isEmpty() ? QString() : m_methods.first().toMap().value(QStringLiteral("short")).toString();
}

bool Typing::shiftLatin() const
{
    ShellController *c = ShellController::instance();
    return !c || c->prefs().value(QStringLiteral("typing.shiftLatin"), true).toBool();
}

QString Typing::stateJson() const
{
    QJsonObject o{{"ready", m_ready}, {"current", m_current},
                  {"methods", QJsonArray::fromVariantList(m_methods)},
                  {"available", QJsonArray::fromVariantList(m_available)}};
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

bool Typing::touchScreen() const
{
    for (const QInputDevice *d : QInputDevice::devices())
        if (d->type() == QInputDevice::DeviceType::TouchScreen) return true;
    return false;
}

void Typing::setKeyboardShown(bool on)
{
    if (m_keyboardShown == on) return;
    m_keyboardShown = on;
    send({QStringLiteral("osk"), on ? QStringLiteral("1") : QStringLiteral("0")});
    if (!on) {
        m_preedit.clear();
        m_candidates.clear();
        m_hasPrev = m_hasNext = false;
        emit candidatesChanged();
    }
    emit keyboardChanged();
}

// ---- Starting Fcitx ------------------------------------------------------------

void Typing::writeConfig()
{
    const QString dir = configDir();
    // Zirah's global settings, unless the person has never had them: written
    // each start so an old or hand-made file can't move Ctrl+Space or turn the
    // input method on in password fields
    // Shift types English letters for a moment (Language & Region › Typing):
    // Fcitx's "temporarily switch to the first input method" key
    QByteArray global(kGlobalConfig);
    global.replace("%ALT%", shiftLatin() ? "[Hotkey/AltTriggerKeys]\n0=Shift_L\n" : "[Hotkey/AltTriggerKeys]\n");
    writeFile(dir + QStringLiteral("/config"), global);
    // The first list: the keyboard layout Keyboard & Mouse has (Welcome set it)
    const QString profile = dir + QStringLiteral("/profile");
    if (!QFile::exists(profile)) {
        QString layout = ShellController::instance() ? ShellController::instance()->keyboardLayout().toLower() : QString();
        if (layout.isEmpty()) layout = QStringLiteral("us");
        // Someone who reads Urdu, Pashto, Arabic or Hindi first (Welcome): its keyboard second,
        // Ctrl+Space away; passwords are typed on the first (docs/design.md)
        QString second;
        const QString first = qEnvironmentVariable("LANGUAGE", qEnvironmentVariable("LANG")).section(u':', 0, 0).section(u'_', 0, 0).section(u'.', 0, 0);
        if (first == QLatin1String("ur")) second = QStringLiteral("keyboard-pk-urd-crulp");
        else if (first == QLatin1String("ps")) second = QStringLiteral("m17n_ps_phonetic-pk");
        else if (first == QLatin1String("ar")) second = QStringLiteral("keyboard-ara");
        else if (first == QLatin1String("hi")) second = QStringLiteral("m17n_hi_itrans");
        const QByteArray text = (QStringLiteral("[Groups/0]\nName=Default\nDefault Layout=%1\nDefaultIM=\n\n"
                                                "[Groups/0/Items/0]\nName=keyboard-%1\nLayout=\n\n")
                                 + (second.isEmpty() ? QString() : QStringLiteral("[Groups/0/Items/1]\nName=%1\nLayout=\n\n").arg(second))
                                 + QStringLiteral("[GroupOrder]\n0=Default\n")).arg(layout).toUtf8();
        writeFile(profile, text);
    }
    writeLook();
}

void Typing::start()
{
    if (m_fcitx || m_quitting) return;
    if (!QFileInfo(QString::fromLatin1(kFcitx)).isExecutable()) {
        qWarning() << "zirah-shell: typing: Fcitx 5 isn't installed";
        return;
    }
    // At most five starts a minute: something is wrong otherwise
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    m_starts.append(now);
    while (!m_starts.isEmpty() && now - m_starts.first() > 60000) m_starts.removeFirst();
    if (m_starts.size() > 5) {
        qWarning() << "zirah-shell: typing: Fcitx 5 keeps stopping; not starting it again for a minute";
        QTimer::singleShot(60000, this, &Typing::start);
        return;
    }
    writeConfig();
    m_imFiles = inputMethodFiles();

    int sv[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) != 0) {
        qWarning() << "zirah-shell: typing: no socket pair:" << strerror(errno);
        return;
    }
    m_link = sv[0];
    const int theirs = sv[1];
    fcntl(m_link, F_SETFL, fcntl(m_link, F_GETFL) | O_NONBLOCK);
    m_linkNotifier = new QSocketNotifier(m_link, QSocketNotifier::Read, this);
    connect(m_linkNotifier, &QSocketNotifier::activated, this, &Typing::readLink);

    // A clean environment of the shell's choosing: nothing an app could have
    // put in the session's (loader or Fcitx variables, other add-on folders)
    const QProcessEnvironment sys = QProcessEnvironment::systemEnvironment();
    QProcessEnvironment env;
    for (const char *name : {"HOME", "USER", "LOGNAME", "LANG", "LANGUAGE", "LC_ALL", "LC_CTYPE", "LC_MESSAGES",
                             "XDG_RUNTIME_DIR", "WAYLAND_DISPLAY", "XDG_SESSION_TYPE", "XDG_CURRENT_DESKTOP",
                             "XDG_SESSION_ID", "XCURSOR_THEME", "XCURSOR_SIZE"}) {
        const QString n = QString::fromLatin1(name);
        if (sys.contains(n)) env.insert(n, sys.value(n));
    }
    env.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin:/bin"));
    env.insert(QStringLiteral("ZIRAH_TYPING_FD"), QStringLiteral("3"));
    // No X11 here (Zirah has no Xwayland), and no D-Bus doors (Fcitx's D-Bus add-ons are off)
    env.insert(QStringLiteral("DISPLAY"), QString());
    env.remove(QStringLiteral("DISPLAY"));

    m_fcitx = new QProcess(this);
    m_fcitx->setProcessEnvironment(env);
    m_fcitx->setProcessChannelMode(QProcess::ForwardedChannels);
    m_fcitx->setWorkingDirectory(QDir::homePath());
    m_fcitx->setChildProcessModifier([theirs] {
        if (theirs == 3) fcntl(3, F_SETFD, 0);
        else dup2(theirs, 3);
        // Nothing else of the shell's goes along (its Wayland and D-Bus
        // connections): everything above the link closes at exec
        syscall(SYS_close_range, 4u, ~0u, CLOSE_RANGE_CLOEXEC);
    });
    connect(m_fcitx, &QProcess::finished, this, [this](int code, QProcess::ExitStatus st) {
        if (!m_quitting)
            qWarning("zirah-shell: typing: Fcitx 5 stopped (%s %d); starting it again",
                     st == QProcess::CrashExit ? "crash" : "exit", code);
        linkGone();
        m_fcitx->deleteLater();
        m_fcitx = nullptr;
        if (!m_quitting) QTimer::singleShot(1000, this, &Typing::start);
    });
    connect(m_fcitx, &QProcess::errorOccurred, this, [](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) qWarning() << "zirah-shell: typing: Fcitx 5 couldn't start";
    });
    m_fcitx->start(QString::fromLatin1(kFcitx),
                   {QStringLiteral("--disable=all"), QStringLiteral("--enable=%1").arg(QString::fromLatin1(kAddons)),
                    QStringLiteral("--replace")});
    ::close(theirs);
}

void Typing::finish()
{
    // The link closing is Fcitx's sign to save and quit (zirahtyping.cpp),
    // while the compositor is still there; the finished handler tidies up and,
    // quitting, starts no other. Without this the end of a lent desktop
    // signalled Fcitx at the moment Wayfire went, and it crashed now and then
    // (SIGILL on arm64, 0.9.11's check): zirah-lendd waits for it now.
    if (m_quitting) return;
    m_quitting = true;
    linkGone();
}

void Typing::finish(int ms, std::function<void()> done)
{
    finish();
    if (!m_fcitx) {
        QTimer::singleShot(0, this, std::move(done));
        return;
    }
    // Whichever comes first: Fcitx gone, or the time up
    auto once = std::make_shared<std::function<void()>>(std::move(done));
    const auto call = [once] {
        if (!*once) return;
        const std::function<void()> f = std::move(*once);
        *once = nullptr;
        f();
    };
    connect(m_fcitx, &QProcess::finished, this, call);
    QTimer::singleShot(ms, this, call);
}

void Typing::resume()
{
    if (!m_quitting) return;
    m_quitting = false;
    start();   // (or, if it's still going, the finished handler starts it again)
}

void Typing::stopFcitx()
{
    if (m_fcitx) m_fcitx->disconnect(this);
    // The link closing is Fcitx's sign to save its settings and the way to
    // type's history and quit (zirahtyping.cpp); a SIGTERM in the middle of
    // that left the Pinyin history unreadable (sealed test 8 Dec)
    linkGone();
    if (m_fcitx) {
        if (!m_fcitx->waitForFinished(2000)) {
            m_fcitx->terminate();
            if (!m_fcitx->waitForFinished(1500)) m_fcitx->kill();
        }
        delete m_fcitx;
        m_fcitx = nullptr;
    }
}

void Typing::linkGone()
{
    if (m_linkNotifier) {
        m_linkNotifier->setEnabled(false);
        m_linkNotifier->deleteLater();
        m_linkNotifier = nullptr;
    }
    if (m_link >= 0) {
        ::close(m_link);
        m_link = -1;
    }
    if (m_ready) {
        m_ready = false;
        emit readyChanged();
    }
    if (m_textFocus) {
        m_textFocus = false;
        emit focusChanged();
    }
    flushWaiting(false);
}

void Typing::refresh()
{
    // Control Panel asks after an add-on came (the fonts, Mozc): see what's new first
    checkSystem();
    send({QStringLiteral("list")});
}

// Fcitx's input methods and add-ons on this computer, by their files
QStringList Typing::inputMethodFiles()
{
    QStringList out;
    for (const char *dir : {"/usr/share/fcitx5/inputmethod", "/usr/share/fcitx5/addon"})
        out << QDir(QString::fromLatin1(dir)).entryList({QStringLiteral("*.conf")}, QDir::Files, QDir::Name);
    return out;
}

// What joined the running system since: the CJK fonts (their folder), or an
// input method (Mozc). Fcitx reads both only when it starts, so it starts
// again; the way to type in use stays, and the text box in front meets the new
// Fcitx (the refocus at its hello). No logging out.
void Typing::checkSystem()
{
    if (m_quitting) return;
    if (!m_cjkSeen && zirah::cjk::present()) {
        m_cjkSeen = true;
        fontsArrived();   // starts Fcitx again once fontconfig's cache is made; new input methods come with it
        return;
    }
    if (m_fcitx && inputMethodFiles() != m_imFiles) {
        qInfo("zirah-shell: typing: new input methods on this computer; starting Fcitx again");
        restartFcitx();
    }
}

void Typing::fontsArrived()
{
    // The shell's own text (the on-screen keyboard's strip, the top bar's 拼): Qt takes the files now
    zirah::cjk::registerInProcess();
    // Fontconfig's cache for the new folder (the person's own, in ~/.cache/fontconfig),
    // so programs started from now on don't each read 55 MB of fonts first. Then
    // Fcitx again: its candidate window (Pango) reads the system's fonts at start.
    qInfo("zirah-shell: typing: the CJK fonts came; caching them, then starting Fcitx again");
    auto *p = new QProcess(this);
    p->setProcessChannelMode(QProcess::ForwardedChannels);
    connect(p, &QProcess::finished, this, [this, p] {
        p->deleteLater();
        restartFcitx();
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        restartFcitx();
    });
    QTimer::singleShot(30000, p, [p] { if (p->state() != QProcess::NotRunning) p->kill(); });
    p->start(QStringLiteral("fc-cache"), {zirah::cjk::fontDir()});
}

void Typing::restartFcitx()
{
    if (m_quitting) return;
    m_restore = m_current;
    stopFcitx();
    start();
}

// ---- The link ------------------------------------------------------------------

void Typing::send(const QStringList &fields)
{
    if (m_link < 0) return;
    const QByteArray packet = fields.join(QLatin1Char('\t')).toUtf8();
    if (::send(m_link, packet.constData(), size_t(packet.size()), MSG_NOSIGNAL | MSG_DONTWAIT) < 0)
        qWarning() << "zirah-shell: typing: couldn't reach Fcitx:" << strerror(errno);
}

void Typing::readLink()
{
    QByteArray buffer(256 * 1024, Qt::Uninitialized);
    while (m_link >= 0) {
        const ssize_t n = recv(m_link, buffer.data(), size_t(buffer.size()), MSG_DONTWAIT);
        if (n == 0) {
            linkGone();
            return;
        }
        if (n < 0) {
            if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) linkGone();
            return;
        }
        heard(QString::fromUtf8(buffer.constData(), int(n)).split(QLatin1Char('\t')));
    }
}

// The CJK fonts are here (the fonts add-on): until then the top bar says
// "ZH", "JA", "KO" instead of signs that would show as boxes
static bool cjkFonts()
{
    return zirah::cjk::present();
}

static QVariantMap methodFrom(const QString &entry)
{
    const QStringList f = entry.split(QChar(0x1f));
    const QString id = f.value(0), engine = f.value(1), native = f.value(2), label = f.value(3), lang = f.value(4);
    // A name people know: the language, with the engine below it
    QString name = engine, sub = engine, shortName = label;
    if (id.startsWith(QLatin1String("keyboard-"))) {
        name = engine;
        if (name.startsWith(QLatin1String("Keyboard - "))) name = name.mid(11);
        sub = QObject::tr("Keyboard layout");
        shortName = (lang.isEmpty() ? id.mid(9) : lang).left(2).toUpper();
        // Urdu and Pashto say their own names in the top bar
        if (id == QLatin1String("keyboard-pk-urd-crulp")) shortName = QStringLiteral("اردو");
        else if (id == QLatin1String("keyboard-af-ps")) shortName = QStringLiteral("پښتو");
    } else {
        const QString l = lang.toLower();
        const bool traditional = l.startsWith(QLatin1String("zh_tw")) || l.startsWith(QLatin1String("zh_hk")) || id == QLatin1String("cangjie");
        if (l.startsWith(QLatin1String("zh"))) name = traditional ? QObject::tr("Chinese (Traditional)") : QObject::tr("Chinese (Simplified)");
        else if (l.startsWith(QLatin1String("ja"))) name = QObject::tr("Japanese");
        else if (l.startsWith(QLatin1String("ko"))) name = QObject::tr("Korean");
        if (id == QLatin1String("pinyin")) shortName = QStringLiteral("拼");
        else if (id == QLatin1String("mozc")) shortName = QStringLiteral("あ");
        else if (id == QLatin1String("hangul")) shortName = QStringLiteral("한");
        else if (id == QLatin1String("cangjie")) shortName = QStringLiteral("倉");
        // Pashto phonetic (Zirah's own map in m17n): the language, its name in the top bar
        if (id == QLatin1String("m17n_ps_phonetic-pk")) {
            name = QObject::tr("Pashto (phonetic)");
            sub = QObject::tr("Urdu phonetic keys, Pashto letters on Shift");
            shortName = QStringLiteral("پښتو");
        }
        if ((l.startsWith(QLatin1String("zh")) || l.startsWith(QLatin1String("ja")) || l.startsWith(QLatin1String("ko"))) && !cjkFonts())
            shortName = l.left(2).toUpper();
    }
    if (shortName.isEmpty()) shortName = id.left(2).toUpper();
    return QVariantMap{{"id", id}, {"name", name}, {"engine", engine}, {"native", native}, {"lang", lang},
                       {"short", shortName}, {"sub", sub}};
}

void Typing::heard(const QStringList &f)
{
    const QString what = f.value(0);
    if (what == QLatin1String("hello")) {
        m_ready = true;
        emit readyChanged();
        // Fcitx started again (it stopped or was stopped): Wayfire hands it
        // the text box, but the app took no keys until its window was focused
        // afresh. Do that for the person (docs/design.md "Typing").
        if (m_hadFcitx)
            QTimer::singleShot(300, this, [] {
                if (A11yKeys *k = A11yKeys::instance()) k->refocus();
            });
        m_hadFcitx = true;
        send({QStringLiteral("osk"), m_keyboardShown ? QStringLiteral("1") : QStringLiteral("0")});
        send({QStringLiteral("list")});
        // The look may have been written after Fcitx read its settings
        if (!m_look.isEmpty()) send({QStringLiteral("reload"), QStringLiteral("classicui")});
    } else if (what == QLatin1String("methods")) {
        QVariantList list;
        for (int i = 2; i < f.size(); ++i) list.append(methodFrom(f.at(i)));
        zirah::typingflags::addFlags(list);
        m_methods = list;
        emit methodsChanged();
        setCurrent(f.value(1), false);
        // Fcitx started again (restartFcitx): back to the way to type in use before
        if (!m_restore.isEmpty()) {
            const QString want = m_restore;
            m_restore.clear();
            const bool listed = std::any_of(m_methods.cbegin(), m_methods.cend(), [&](const QVariant &m) {
                return m.toMap().value(QStringLiteral("id")).toString() == want; });
            if (want != m_current && listed) switchTo(want);
        }
    } else if (what == QLatin1String("available")) {
        QVariantList list;
        for (int i = 1; i < f.size(); ++i) list.append(methodFrom(f.at(i)));
        zirah::typingflags::addFlags(list);
        m_available = list;
        emit availableChanged();
    } else if (what == QLatin1String("current")) {
        setCurrent(f.value(1), true);
    } else if (what == QLatin1String("focus")) {
        const bool in = f.value(1) == QLatin1String("1");
        const QString purpose = f.value(2, QStringLiteral("normal"));
        const QString program = in ? f.value(3) : QString();
        const QStringList can = in ? f.value(4).split(QLatin1Char(','), Qt::SkipEmptyParts) : QStringList();
        if (in != m_textFocus || purpose != m_purpose || program != m_program || can != m_can) {
            m_textFocus = in;
            m_purpose = purpose;
            m_program = program;
            m_can = can;
            emit focusChanged();
        }
        if (in) flushWaiting(true);
    } else if (what == QLatin1String("panel")) {
        m_preedit = f.value(1);
        m_hasPrev = f.value(2) == QLatin1String("1");
        m_hasNext = f.value(3) == QLatin1String("1");
        m_candidates = f.mid(4);
        emit candidatesChanged();
    } else if (what == QLatin1String("committed")) {
        // Nothing else to do: a text that found no text box was given to the
        // fallback before it was sent (insert() checks the focus first)
        if (f.value(2) == QLatin1String("1")) emit spacedFirst();
    } else if (what == QLatin1String("deleted")) {
        if (!m_takeBackDone) return;
        m_takeBackTimer.stop();
        const bool done = f.value(1) == QLatin1String("1");
        const QString text = m_takeBack;
        const bool keys = m_takeBackKeys;
        auto then = std::move(m_takeBackDone);
        m_takeBackDone = nullptr;
        m_takeBack.clear();
        if (done) { then(true); return; }
        // The box doesn't say what it holds: Backspace, once a character
        // (only when the caller knows nothing moved since)
        if (!keys || m_purpose == QLatin1String("password")) { then(false); return; }
        bool ok = true;
        for (int i = 0; i < int(text.toUcs4().size()) && ok; ++i) ok = pressKeys(QStringLiteral("BackSpace"));
        then(ok);
    }
}

void Typing::setCurrent(const QString &id, bool announce)
{
    if (id.isEmpty() || id == m_current) return;
    const bool first = m_current.isEmpty();
    m_current = id;
    emit currentChanged();
    // Ctrl+Space: the strip shows where you landed (not at start)
    if (announce && !first && m_methods.size() > 1) {
        m_switching = true;
        emit switchingChanged();
        m_switchTimer.start();
    }
}

// ---- Typing for others ------------------------------------------------------------

void Typing::insert(const QString &text, std::function<void()> otherwise)
{
    // Anything earlier still waiting goes its own way first
    if (!m_waiting.isEmpty()) flushWaiting(false);
    if (text.isEmpty()) return;
    if (!m_ready || text.size() > kMaxCommit) {
        if (otherwise) otherwise();
        return;
    }
    m_waiting = text;
    m_otherwise = std::move(otherwise);
    // The panel that had the keyboard closes now; the app's text box gets the
    // focus back a moment later (a "focus" message). If it has it already,
    // still wait a beat: that focus may be the one about to go.
    m_waitTimer.start(m_textFocus && !QGuiApplication::focusWindow() ? 80 : kWaitMs);
}

void Typing::flushWaiting(bool focused)
{
    if (m_waiting.isEmpty()) return;
    // The shell's own windows (Super+V's search box) have text boxes too: only
    // a text box in an app counts, once the shell has let go of the keyboard
    const bool appHasIt = m_textFocus && !QGuiApplication::focusWindow();
    if (focused && !appHasIt) return;
    if (focused && m_waitTimer.isActive() && m_waitTimer.remainingTime() > 60) {
        // Focus came back: type now, after the app settles
        m_waitTimer.start(60);
        return;
    }
    const QString text = m_waiting;
    auto otherwise = std::move(m_otherwise);
    m_waiting.clear();
    m_otherwise = nullptr;
    m_waitTimer.stop();
    if (m_ready && appHasIt && m_purpose != QLatin1String("password")) {
        send({QStringLiteral("commit"), text});
    } else if (otherwise) {
        otherwise();
    }
}

QString Typing::focusedAppId() const
{
    ShellController *c = ShellController::instance();
    return c ? c->focused().value(QStringLiteral("appId")).toString() : QString();
}

void Typing::pasteKeys(int delayMs)
{
    QTimer::singleShot(qMax(0, delayMs), this, [this] {
        const QString app = focusedAppId();
        // Terminals paste with Ctrl+Shift+V (Ctrl+V is a control character there)
        const bool terminal = app == QLatin1String("org.zirah.Terminal") || m_purpose == QLatin1String("terminal");
        pressKeys(terminal ? QStringLiteral("ctrl+shift+v") : QStringLiteral("ctrl+v"));
    });
}

bool Typing::locked() { return zirahLockScreenUp(); }

bool Typing::pressKeys(const QString &combo)
{
    if (!m_vk || zirahLockScreenUp()) return false;
    return m_vk->press(combo);
}

void Typing::switchTo(const QString &id)
{
    send({QStringLiteral("switch"), id});
}

void Typing::next()
{
    send({QStringLiteral("next")});
}

void Typing::setMethods(const QStringList &ids)
{
    QStringList fields{QStringLiteral("methods")};
    for (const QString &id : ids)
        if (!id.contains(QLatin1Char('\t'))) fields.append(id);
    if (fields.size() > 1) send(fields);
}

// ---- The on-screen keyboard -----------------------------------------------------

void Typing::key(const QString &name, const QStringList &mods)
{
    // A key Fcitx's engine doesn't take, Fcitx forwards as a key without a
    // place on the keyboard, and on Wayland that never reached the app
    // (Backspace, Enter, arrows, Ctrl+A on the screen keyboard did nothing;
    // seen in QEMU 21 Dec 2026). So keys that aren't text, and shortcuts, the
    // shell presses itself; letters and punctuation still go to the engine
    // (Pinyin's full-width ，), and so does every key while it's composing
    // (Backspace takes a letter back, space picks a word).
    static const QStringList notText{"BackSpace", "Return", "KP_Enter", "Tab", "space", "Escape", "Delete", "Insert",
                                     "Left", "Right", "Up", "Down", "Home", "End", "Page_Up", "Page_Down"};
    const bool composing = !m_preedit.isEmpty() || !m_candidates.isEmpty();
    if (m_ready && m_textFocus && !composing && (!mods.isEmpty() || notText.contains(name))) {
        QString combo = mods.join(QLatin1Char('+'));
        if (!combo.isEmpty()) combo += QLatin1Char('+');
        if (pressKeys(combo + name)) return;
    }
    if (m_ready && m_textFocus) {
        // Fcitx's key names: "Control+a", "Shift+Tab", "Return"
        QString fk;
        for (const QString &m : mods) {
            const QString low = m.toLower();
            fk += low == QLatin1String("ctrl") ? QStringLiteral("Control+")
                  : low == QLatin1String("shift") ? QStringLiteral("Shift+")
                  : low == QLatin1String("alt") ? QStringLiteral("Alt+")
                  : low == QLatin1String("super") ? QStringLiteral("Super+") : QString();
        }
        send({QStringLiteral("key"), fk + name});
        return;
    }
    QString combo = mods.join(QLatin1Char('+'));
    if (!combo.isEmpty()) combo += QLatin1Char('+');
    pressKeys(combo + name);
}

void Typing::keyText(const QString &text)
{
    if (text.isEmpty()) return;
    if (m_ready && m_textFocus) send({QStringLiteral("commit"), text});
}

void Typing::commit(const QString &text)
{
    if (text.isEmpty() || text.size() > kMaxCommit) return;
    // Never into a password box: a password is typed by the person, key by key
    // (keyText); Fcitx checks again, the box as it is when the text comes
    if (m_ready && m_textFocus && m_purpose != QLatin1String("password")) send({QStringLiteral("words"), text});
}

void Typing::commitSpaced(const QString &text)
{
    if (text.isEmpty() || text.size() > kMaxCommit) return;
    if (m_ready && m_textFocus && m_purpose != QLatin1String("password")) send({QStringLiteral("spaced"), text});
}

bool Typing::showSpoken(const QString &text)
{
    const bool appHasIt = m_textFocus && !QGuiApplication::focusWindow();
    if (!m_ready || !appHasIt || m_purpose == QLatin1String("password") || text.size() > kMaxCommit) return false;
    send({QStringLiteral("preedit"), text});
    return true;
}

void Typing::takeBack(const QString &text, bool keysToo, std::function<void(bool)> done)
{
    if (m_takeBackDone) { auto old = std::move(m_takeBackDone); m_takeBackDone = nullptr; old(false); }
    if (text.isEmpty() || !m_ready || !m_textFocus || m_purpose == QLatin1String("password")) {
        if (done) done(false);
        return;
    }
    m_takeBack = text;
    m_takeBackKeys = keysToo;
    m_takeBackDone = done ? std::move(done) : [](bool) {};
    if (!m_takeBackTimer.isSingleShot()) {
        m_takeBackTimer.setSingleShot(true);
        connect(&m_takeBackTimer, &QTimer::timeout, this, [this] {
            // Fcitx didn't answer: as if it couldn't
            heard({QStringLiteral("deleted"), QStringLiteral("0")});
        });
    }
    m_takeBackTimer.start(800);
    send({QStringLiteral("delete"), text});
}

void Typing::pick(int index)
{
    send({QStringLiteral("pick"), QString::number(index)});
}

void Typing::page(int dir)
{
    send({QStringLiteral("page"), dir > 0 ? QStringLiteral("1") : QStringLiteral("-1")});
}

// ---- Fcitx's look -----------------------------------------------------------------

void Typing::setLook(const QVariantMap &look)
{
    if (look == m_look) return;
    m_look = look;
    writeLook();
    send({QStringLiteral("reload"), QStringLiteral("classicui")});
}

// Fcitx's candidate list in the desktop's look: a theme of Zirah's own
// (~/.local/share/fcitx5/themes/zirah), drawn here from the shell's theme
// tokens (TypingLook.qml), with rounded corners as nine-slice pictures
void Typing::writeLook()
{
    if (m_look.isEmpty()) return;
    const QString themeDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                             + QStringLiteral("/fcitx5/themes/zirah");
    QDir().mkpath(themeDir);
    // Colours come from QML as colours (with their alpha) or as "#RRGGBB"
    const auto color = [this](const char *key, const char *fallback) {
        const QVariant v = m_look.value(QString::fromLatin1(key));
        QColor c = v.typeId() == QMetaType::QColor ? v.value<QColor>() : QColor(v.toString());
        return c.isValid() ? c : QColor(QString::fromLatin1(fallback));
    };
    const QColor bg = color("bg", "#FFFFFF"), border = color("border", "#D0D5DD"), text = color("text", "#0F172A");
    const QColor muted = color("muted", "#64748B"), accent = color("accent", "#2563EB"), accentText = color("accentText", "#FFFFFF");
    const int radius = qBound(0, m_look.value(QStringLiteral("radius"), 8).toInt(), 14);
    const int borderWidth = qBound(1, m_look.value(QStringLiteral("borderWidth"), 1).toInt(), 3);

    const auto slice = [&](const QString &file, const QColor &fill, const QColor &edge, int r, int bw) {
        const int side = 2 * r + 2 * bw + 4;
        QImage img(side, side, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath path;
        const qreal inset = bw / 2.0;
        path.addRoundedRect(QRectF(inset, inset, side - 2 * inset, side - 2 * inset), r, r);
        p.fillPath(path, fill);
        if (bw > 0 && edge.alpha() > 0) {
            p.setPen(QPen(edge, bw));
            p.drawPath(path);
        }
        p.end();
        img.save(themeDir + QLatin1Char('/') + file, "PNG");
        return r + bw + 1;   // the nine-slice margin
    };
    const int panelMargin = slice(QStringLiteral("panel.png"), bg, border, radius, borderWidth);
    const int hlRadius = radius > 0 ? qMax(3, radius - 3) : 0;
    const int hlMargin = slice(QStringLiteral("highlight.png"), accent, Qt::transparent, hlRadius, 0);

    const auto margins = [](int l, int r, int t, int b) {
        return QStringLiteral("Left=%1\nRight=%2\nTop=%3\nBottom=%4\n").arg(l).arg(r).arg(t).arg(b);
    };
    QString conf;
    conf += QStringLiteral("[Metadata]\nName=Zirah\nVersion=1\nAuthor=Zirah\nDescription=The desktop's look (drawn by the Zirah shell)\nScaleWithDPI=True\n\n");
    conf += QStringLiteral("[InputPanel]\nNormalColor=%1\nHighlightCandidateColor=%2\nHighlightColor=%3\nHighlightBackgroundColor=%4\n"
                           "PageButtonAlignment=Last Candidate\nEnableBlur=False\nFullWidthHighlight=False\nSpacing=2\n\n")
                .arg(text.name(), accentText.name(), muted.name(), accent.name());
    conf += QStringLiteral("[InputPanel/TextMargin]\n") + margins(7, 7, 5, 5);
    conf += QStringLiteral("\n[InputPanel/ContentMargin]\n") + margins(panelMargin + 2, panelMargin + 2, panelMargin, panelMargin);
    conf += QStringLiteral("\n[InputPanel/Background]\nImage=panel.png\nColor=%1\n\n[InputPanel/Background/Margin]\n").arg(bg.name())
            + margins(panelMargin, panelMargin, panelMargin, panelMargin);
    conf += QStringLiteral("\n[InputPanel/Highlight]\nImage=highlight.png\nColor=%1\n\n[InputPanel/Highlight/Margin]\n").arg(accent.name())
            + margins(hlMargin, hlMargin, hlMargin, hlMargin);
    conf += QStringLiteral("\n[InputPanel/PrevPage]\nImage=prev.png\n[InputPanel/NextPage]\nImage=next.png\n");
    conf += QStringLiteral("\n[Menu]\nNormalColor=%1\nHighlightCandidateColor=%2\n\n[Menu/Background]\nImage=panel.png\nColor=%3\n\n[Menu/Background/Margin]\n")
                .arg(text.name(), accentText.name(), bg.name())
            + margins(panelMargin, panelMargin, panelMargin, panelMargin);
    conf += QStringLiteral("\n[Menu/ContentMargin]\n") + margins(panelMargin, panelMargin, panelMargin, panelMargin);
    conf += QStringLiteral("\n[Menu/Highlight]\nImage=highlight.png\nColor=%1\n\n[Menu/Highlight/Margin]\n").arg(accent.name())
            + margins(hlMargin, hlMargin, hlMargin, hlMargin);
    conf += QStringLiteral("\n[Menu/Separator]\nColor=%1\n\n[Menu/TextMargin]\n").arg(border.name()) + margins(6, 6, 5, 5);

    // The page arrows: small chevrons in the muted colour
    for (const bool nextArrow : {false, true}) {
        QImage img(12, 16, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(muted, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (nextArrow) p.drawPolyline(QPolygonF({QPointF(4, 4), QPointF(8, 8), QPointF(4, 12)}));
        else p.drawPolyline(QPolygonF({QPointF(8, 4), QPointF(4, 8), QPointF(8, 12)}));
        p.end();
        img.save(themeDir + (nextArrow ? QStringLiteral("/next.png") : QStringLiteral("/prev.png")), "PNG");
    }
    writeFile(themeDir + QStringLiteral("/theme.conf"), conf.toUtf8());

    // classicui.conf: the theme, the theme's font, across or down
    const QString font = m_look.value(QStringLiteral("font"), QStringLiteral("Sans")).toString();
    const double pt = qBound(8.0, m_look.value(QStringLiteral("fontPx"), 14).toDouble() * 0.75, 24.0);
    const bool down = m_look.value(QStringLiteral("vertical")).toBool();
    const QString ui = QStringLiteral("# Written by the Zirah shell (src/shell/typing.cpp)\n"
                                      "Vertical Candidate List=%1\nWheelForPaging=True\nFont=\"%2 %3\"\nMenuFont=\"%2 %3\"\n"
                                      "TrayFont=\"%2 Bold %3\"\nPreferTextIcon=True\nShowLayoutNameInIcon=True\n"
                                      "UseInputMethodLanguageToDisplayText=True\nTheme=zirah\nDarkTheme=zirah\nUseDarkTheme=False\n"
                                      "UseAccentColor=False\nPerScreenDPI=False\nForceWaylandDPI=0\nEnableFractionalScale=True\n")
                           .arg(down ? QStringLiteral("True") : QStringLiteral("False"), font, QString::number(pt, 'f', 1));
    writeFile(configDir() + QStringLiteral("/conf/classicui.conf"), ui.toUtf8());
}

#include "typing.moc"
