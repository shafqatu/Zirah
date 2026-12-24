#include "inputsettings.h"

#include "keynames.h"
#include "shortcuts.h"
#include "wayfireini.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtAlgorithms>

#include <linux/input-event-codes.h>

namespace {
QString sessionPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/session.json");
}

// Wayfire options that hold key bindings but aren't in the table, by section
// (so new keys that would clash with them are refused too)
// Keys that type nothing, so they can be a shortcut on their own
bool isMediaKey(const QString &binding)
{
    static const QStringList media{"KEY_VOLUMEUP", "KEY_VOLUMEDOWN", "KEY_MUTE", "KEY_MICMUTE", "KEY_BRIGHTNESSUP", "KEY_BRIGHTNESSDOWN",
                                   "KEY_SCALE", "KEY_DASHBOARD", "KEY_SEARCH", "KEY_PLAYPAUSE", "KEY_NEXTSONG", "KEY_PREVIOUSSONG", "KEY_STOPCD",
                                   "KEY_CALC"};
    return media.contains(binding.trimmed());
}

bool isBindingOption(const QString &key, const QString &value)
{
    return value.contains(QLatin1String("KEY_")) || value.contains(QLatin1String("BTN_")) || value.startsWith(u'<');
}
}   // namespace

InputSettings::InputSettings(QObject *parent) : QObject(parent)
{
    load();
    readStartupLayout();
    // The shell writes the file as settings change (from here, or Quick settings)
    QDir().mkpath(QFileInfo(sessionPath()).path());
    m_watch.addPath(QFileInfo(sessionPath()).path());
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, [this] { load(); emit changed(); });
    // The keyboards and touchpads there now, and again as they come and go (a
    // Bluetooth Magic Trackpad pairs after the page opened): /dev/input changes
    // at once, udev's notes on the device a moment later, so look twice
    m_devices = scanDevices();
    m_rescan.setSingleShot(true);
    m_rescan.setInterval(700);
    connect(&m_rescan, &QTimer::timeout, this, [this] {
        rescanDevices();
        QTimer::singleShot(2500, this, &InputSettings::rescanDevices);
    });
    if (qEnvironmentVariableIsEmpty("ZIRAH_INPUT_SAMPLE")) {
        m_devWatch.addPath(QStringLiteral("/dev/input"));
        connect(&m_devWatch, &QFileSystemWatcher::directoryChanged, &m_rescan, qOverload<>(&QTimer::start));
    }
}

// ---- devices: touchpads and Mac keyboards ----

QList<InputSettings::Device> InputSettings::scanDevices()
{
    QList<Device> out;
    // Pictures of the page (ZIRAH_INPUT_SAMPLE): made-up devices, a comma-separated
    // list of Apple keyboards by product id ("029a", "0321"), "trackpad" (a Magic
    // Trackpad), "touchpad" (a laptop's) and "keychron" (a keyboard of another make)
    if (const QString sample = qEnvironmentVariable("ZIRAH_INPUT_SAMPLE"); !sample.isEmpty()) {
        for (const QString &raw : sample.split(u',', Qt::SkipEmptyParts)) {
            const QString s = raw.trimmed().toLower();
            Device d;
            if (s == QLatin1String("trackpad")) { d.name = QStringLiteral("Apple Inc. Magic Trackpad"); d.vendor = QStringLiteral("004c"); d.product = QStringLiteral("0265"); d.bus = QStringLiteral("0005"); d.touchpad = d.mouse = true; }
            else if (s == QLatin1String("touchpad")) { d.name = QStringLiteral("SYNA2B46:00 06CB:CDEB Touchpad"); d.vendor = QStringLiteral("06cb"); d.product = QStringLiteral("cdeb"); d.bus = QStringLiteral("0018"); d.touchpad = d.mouse = true; }
            else if (s == QLatin1String("keychron")) { d.name = QStringLiteral("Keychron K2"); d.vendor = QStringLiteral("3434"); d.product = QStringLiteral("0220"); d.bus = QStringLiteral("0003"); d.keyboard = true; }
            else if (s.size() == 4 && s.toUInt(nullptr, 16) > 0) { d.name = QStringLiteral("Apple Inc. Magic Keyboard"); d.vendor = QStringLiteral("05ac"); d.product = s; d.bus = QStringLiteral("0003"); d.keyboard = true; }
            else continue;              // "none": no keyboards or touchpads at all
            out << d;
        }
        return out;
    }
    auto readFile = [](const QString &path) {
        QFile f(path);
        // (sysfs files say they're empty: read them whole, never line by line)
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString();
    };
    const QDir sys(QStringLiteral("/sys/class/input"));
    for (const QString &input : sys.entryList({QStringLiteral("input*")}, QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        const QString dir = sys.filePath(input);
        const QStringList events = QDir(dir).entryList({QStringLiteral("event*")}, QDir::Dirs | QDir::NoDotAndDotDot | QDir::System);
        if (events.isEmpty()) continue;
        Device d;
        d.name = readFile(dir + QStringLiteral("/name"));
        d.vendor = readFile(dir + QStringLiteral("/id/vendor")).toLower();
        d.product = readFile(dir + QStringLiteral("/id/product")).toLower();
        d.bus = readFile(dir + QStringLiteral("/id/bustype")).toLower();
        // What it is, as udev noted it on its event node (/run/udev/data/c13:<minor>)
        const QString dev = readFile(dir + u'/' + events.first() + QStringLiteral("/dev"));   // "13:67"
        QFile udev(QStringLiteral("/run/udev/data/c%1").arg(dev));
        const QByteArray props = !dev.isEmpty() && udev.open(QIODevice::ReadOnly) ? udev.readAll() : QByteArray();
        d.touchpad = props.contains("E:ID_INPUT_TOUCHPAD=1");
        d.mouse = props.contains("E:ID_INPUT_MOUSE=1");
        // A keyboard with real keys (not a power button or a remote's few)
        int keys = 0;
        for (const QString &word : readFile(dir + QStringLiteral("/capabilities/key")).split(u' ', Qt::SkipEmptyParts))
            keys += qPopulationCount(word.toULongLong(nullptr, 16));
        d.keyboard = props.contains("E:ID_INPUT_KEYBOARD=1") && keys >= 40;
        if (d.keyboard || d.touchpad) out << d;
    }
    return out;
}

void InputSettings::rescanDevices()
{
    const QList<Device> now = scanDevices();
    if (now == m_devices) return;
    m_devices = now;
    emit changed();
}

namespace {
bool appleVendor(const QString &vendor) { return vendor == QLatin1String("05ac") || vendor == QLatin1String("004c"); }
QStringList extraMacKeyboards(const QString &option)
{
    QStringList out;
    for (const QString &n : option.split(u',', Qt::SkipEmptyParts)) if (!n.trimmed().isEmpty()) out << n.trimmed();
    return out;
}
}

bool InputSettings::isMacKeyboard(const Device &d) const
{
    if (!d.keyboard || d.touchpad || d.mouse) return false;
    return appleVendor(d.vendor) || extraMacKeyboards(value(QStringLiteral("zirah-input/mac_keyboards"))).contains(d.name);
}

bool InputSettings::touchpad() const
{
    for (const Device &d : m_devices) if (d.touchpad) return true;
    return false;
}

bool InputSettings::magicTrackpad() const
{
    for (const Device &d : m_devices) if (d.touchpad && appleVendor(d.vendor)) return true;
    return false;
}

QVariantList InputSettings::macKeyboards() const
{
    // Apple's keyboards by product id; Linux 6.12's driver doesn't know the
    // USB-C ones with Touch ID yet, so their fn key never reaches Zirah
    static const QHash<QString, const char *> models{
        {"0267", QT_TR_NOOP("Magic Keyboard (2015)")}, {"026c", QT_TR_NOOP("Magic Keyboard (2015)")},
        {"029c", QT_TR_NOOP("Magic Keyboard")}, {"029a", QT_TR_NOOP("Magic Keyboard with Touch ID")},
        {"029f", QT_TR_NOOP("Magic Keyboard with Touch ID and Numeric Keypad")},
        {"0320", QT_TR_NOOP("Magic Keyboard (USB‑C)")}, {"0321", QT_TR_NOOP("Magic Keyboard with Touch ID (USB‑C)")},
        {"0322", QT_TR_NOOP("Magic Keyboard with Touch ID and Numeric Keypad (USB‑C)")}};
    QVariantList out;
    QStringList seen;
    for (const Device &d : m_devices) {
        if (!isMacKeyboard(d)) continue;
        const bool apple = appleVendor(d.vendor);
        // One keyboard can be several devices (its keys, its media keys): once by name
        const QString model = apple && models.contains(d.product) ? tr(models.value(d.product)) : d.name;
        if (seen.contains(d.name + u'\n' + model)) continue;
        seen << d.name + u'\n' + model;
        const bool noFn = apple && (d.product == QLatin1String("0321") || d.product == QLatin1String("0322"));
        out << QVariantMap{{"name", d.name}, {"model", model}, {"apple", apple}, {"hasFnKey", !noFn}};
    }
    return out;
}

QVariantList InputSettings::otherKeyboards() const
{
    const QStringList extra = extraMacKeyboards(value(QStringLiteral("zirah-input/mac_keyboards")));
    QVariantList out;
    QStringList seen;
    for (const Device &d : m_devices) {
        if (!d.keyboard || d.touchpad || d.mouse || appleVendor(d.vendor) || seen.contains(d.name) || d.name.contains(u',')) continue;
        // Plugged in or paired (USB, Bluetooth): a laptop's own keyboard is what it is
        if (d.bus != QLatin1String("0003") && d.bus != QLatin1String("0005")) continue;
        seen << d.name;
        out << QVariantMap{{"name", d.name}, {"mac", extra.contains(d.name)}};
    }
    return out;
}

void InputSettings::setMacKeyboard(const QString &name, bool on)
{
    if (name.isEmpty() || name.contains(u',')) return;
    QStringList extra = extraMacKeyboards(value(QStringLiteral("zirah-input/mac_keyboards")));
    if (on == extra.contains(name)) return;
    if (on) extra << name; else extra.removeAll(name);
    setOption(QStringLiteral("zirah-input/mac_keyboards"), extra.join(u','));
}

void InputSettings::load()
{
    QFile f(sessionPath());
    const QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
    m_options = o.value(QLatin1String("options")).toObject();
    m_shortcuts = o.value(QLatin1String("shortcuts")).toObject();
}

QString InputSettings::value(const QString &key) const
{
    return m_options.contains(key) ? m_options.value(key).toString() : WayfireIni::shipped(key);
}

QString InputSettings::callShell(const QString &method, const QVariantList &args)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface()->isServiceRegistered(QStringLiteral("org.zirah.Shell"))) return QStringLiteral("no-shell");
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"),
                                                    QStringLiteral("org.zirah.Shell"), method);
    m.setArguments(args);
    const QDBusMessage r = bus.call(m, QDBus::Block, 3000);
    if (r.type() == QDBusMessage::ErrorMessage) return r.errorMessage();
    return r.arguments().isEmpty() ? QString() : r.arguments().first().toString();
}

QString InputSettings::setOption(const QString &key, const QString &v)
{
    // Back to Zirah's own value: no override at all
    const QString stored = v == WayfireIni::shipped(key) ? QString() : v;
    QString why = callShell(QStringLiteral("SetCompositorOption"), {key, stored});
    if (why == QLatin1String("no-shell")) {
        // No desktop running (a test on its own): keep it for the next login
        if (stored.isEmpty()) m_options.remove(key); else m_options.insert(key, stored);
        QFile in(sessionPath());
        QJsonObject o = in.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(in.readAll()).object() : QJsonObject();
        in.close();
        o.insert(QStringLiteral("options"), m_options);
        QSaveFile out(sessionPath());
        if (out.open(QIODevice::WriteOnly)) { out.write(QJsonDocument(o).toJson()); out.commit(); }
        why.clear();
    }
    load();
    emit changed();
    return why;
}

void InputSettings::set(const QString &name, const QVariant &v)
{
    static const QHash<QString, QString> keys{
        {"repeatDelay", "input/kb_repeat_delay"}, {"repeatRate", "input/kb_repeat_rate"}, {"numLock", "input/kb_numlock_default_state"},
        {"mouseSpeed", "input/mouse_cursor_speed"}, {"mouseNatural", "input/mouse_natural_scroll"}, {"leftHanded", "input/left_handed_mode"},
        {"cursorSize", "input/cursor_size"}, {"tapToClick", "input/tap_to_click"}, {"touchNatural", "input/natural_scroll"},
        {"typingOff", "input/disable_touchpad_while_typing"}, {"touchSpeed", "input/touchpad_cursor_speed"},
        {"macKeys", "zirah-input/mac_keys"}, {"fnKeysFirst", "zirah-input/fkeys_first"}, {"gestures", "zirah-input/gestures"},
        {"threeFingerDrag", "zirah-input/three_finger_drag"}};
    // Three fingers drag: the swipes take four, Wayfire's desktop swipe (vswipe) too
    if (name == QLatin1String("threeFingerDrag")) setOption(QStringLiteral("vswipe/fingers"), v.toBool() ? QStringLiteral("4") : QStringLiteral("3"));
    // Gestures off: the left/right desktop swipe (Wayfire's vswipe) stops too
    if (name == QLatin1String("gestures")) setOption(QStringLiteral("vswipe/enable_horizontal"), v.toBool() ? QStringLiteral("true") : QStringLiteral("false"));
    if (name == QLatin1String("twoFingerRightClick")) { setOption(QStringLiteral("input/click_method"), v.toBool() ? QStringLiteral("clickfinger") : QStringLiteral("button-areas")); return; }
    const QString key = keys.value(name);
    if (key.isEmpty()) return;
    QString s;
    switch (v.typeId()) {
    case QMetaType::Bool: s = v.toBool() ? QStringLiteral("true") : QStringLiteral("false"); break;
    case QMetaType::Double: case QMetaType::Float: s = QString::number(qBound(-1.0, v.toDouble(), 1.0), 'f', 2); break;
    default: s = QString::number(v.toInt()); break;
    }
    if (name == QLatin1String("repeatDelay")) s = QString::number(qBound(150, v.toInt(), 1000));
    if (name == QLatin1String("repeatRate")) s = QString::number(qBound(5, v.toInt(), 60));
    if (name == QLatin1String("cursorSize")) s = QString::number(QList<int>{24, 32, 48}.contains(v.toInt()) ? v.toInt() : 24);
    setOption(key, s);
}

// ---- layouts ----

QVariantList InputSettings::allLayouts() const
{
    static QVariantList list;
    if (!list.isEmpty()) return list;
    QFile f(QStringLiteral("/usr/share/X11/xkb/rules/evdev.lst"));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return list;
    bool inLayouts = false;
    QList<QPair<QString, QString>> found;
    for (const QByteArray &raw : f.readAll().split('\n')) {
        const QString line = QString::fromUtf8(raw);
        if (line.startsWith(u'!')) { inLayouts = line.trimmed() == QLatin1String("! layout"); continue; }
        if (!inLayouts || line.trimmed().isEmpty()) continue;
        const QString t = line.trimmed();
        const int sp = t.indexOf(u' ');
        if (sp > 0) found << qMakePair(t.left(sp), t.mid(sp).trimmed());
    }
    std::sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.second.localeAwareCompare(b.second) < 0; });
    for (const auto &p : found) list << QVariantMap{{"value", p.first}, {"label", p.second}, {"sub", p.first}};
    return list;
}

QVariantList InputSettings::layouts() const
{
    QHash<QString, QString> names;
    for (const QVariant &v : allLayouts()) names.insert(v.toMap().value("value").toString(), v.toMap().value("label").toString());
    QVariantList out;
    for (const QString &code : value(QStringLiteral("input/xkb_layout")).split(u',', Qt::SkipEmptyParts))
        out << QVariantMap{{"code", code.trimmed()}, {"name", names.value(code.trimmed(), code.trimmed())}};
    return out;
}

void InputSettings::addLayout(const QString &code)
{
    QStringList codes = value(QStringLiteral("input/xkb_layout")).split(u',', Qt::SkipEmptyParts);
    static const QRegularExpression ok(QStringLiteral("^[a-z]{2,8}$"));
    if (!ok.match(code).hasMatch() || codes.contains(code) || codes.size() >= 4) return;
    codes << code;
    setOption(QStringLiteral("input/xkb_layout"), codes.join(u','));
    // Two or more: Alt+Shift switches between them
    QStringList opts = value(QStringLiteral("input/xkb_options")).split(u',', Qt::SkipEmptyParts);
    if (!opts.contains(QLatin1String("grp:alt_shift_toggle"))) {
        opts.removeIf([](const QString &o) { return o.startsWith(QLatin1String("grp:")); });
        opts << QStringLiteral("grp:alt_shift_toggle");
        setOption(QStringLiteral("input/xkb_options"), opts.join(u','));
    }
}

void InputSettings::removeLayout(const QString &code)
{
    QStringList codes = value(QStringLiteral("input/xkb_layout")).split(u',', Qt::SkipEmptyParts);
    if (codes.size() <= 1 || !codes.removeOne(code)) return;
    setOption(QStringLiteral("input/xkb_layout"), codes.join(u','));
    if (codes.size() == 1) {
        QStringList opts = value(QStringLiteral("input/xkb_options")).split(u',', Qt::SkipEmptyParts);
        opts.removeIf([](const QString &o) { return o.startsWith(QLatin1String("grp:")); });
        setOption(QStringLiteral("input/xkb_options"), opts.join(u','));
    }
}

// ---- shortcuts ----

QString InputSettings::shortcutValue(const QString &id) const
{
    const Shortcuts::Entry *e = Shortcuts::byId(id);
    if (!e) return {};
    if (*e->option) return value(QString::fromLatin1(e->option));
    return m_shortcuts.contains(id) ? m_shortcuts.value(id).toString() : QString::fromLatin1(e->keys);
}

QStringList InputSettings::labelsFor(const QString &binding) const
{
    QStringList out;
    for (const QString &tok : binding.section(u'|', 0, 0).split(u' ', Qt::SkipEmptyParts)) out << KeyNames::capFor(tok);
    return out;
}

QVariantList InputSettings::shortcutGroups() const
{
    static const QList<QPair<const char *, QString>> titles{
        {"apps", tr("APPS AND THE SCREEN")}, {"switching", tr("SWITCHING")}, {"windows", tr("WINDOWS")}, {"mouse", tr("WITH THE MOUSE")}};
    QVariantList groups;
    for (const auto &t : titles) {
        QVariantList items;
        for (const Shortcuts::Entry &e : Shortcuts::all()) {
            if (qstrcmp(e.group, t.first) != 0) continue;
            const QString id = QString::fromLatin1(e.id);
            const QString b = shortcutValue(id);
            const QStringList alts = b.split(u'|', Qt::SkipEmptyParts);
            QString also;
            if (alts.size() > 1) {
                QStringList caps;
                for (const QString &tok : alts.at(1).split(u' ', Qt::SkipEmptyParts)) caps << KeyNames::capFor(tok);
                also = tr("or %1").arg(caps.join(u'+'));
            }
            const QString shipped = *e.option ? WayfireIni::shipped(QString::fromLatin1(e.option)) : QString::fromLatin1(e.keys);
            items << QVariantMap{{"id", id}, {"what", tr(e.what)}, {"keys", b == QLatin1String("none") ? QStringList() : labelsFor(b)},
                                 {"also", also}, {"binding", b}, {"editable", e.editable}, {"changed", normalized(b) != normalized(shipped)}};
        }
        groups << QVariantMap{{"title", t.second}, {"items", items}};
    }
    return groups;
}

bool InputSettings::anyShortcutChanged() const
{
    for (const Shortcuts::Entry &e : Shortcuts::all()) {
        const QString id = QString::fromLatin1(e.id);
        const QString shipped = *e.option ? WayfireIni::shipped(QString::fromLatin1(e.option)) : QString::fromLatin1(e.keys);
        if (normalized(shortcutValue(id)) != normalized(shipped)) return true;
    }
    return false;
}

QString InputSettings::normalized(const QString &binding)
{
    // "<super> <shift> KEY_A" and "<shift> <super> KEY_A" are the same keys
    QStringList alts;
    for (const QString &alt : binding.split(u'|', Qt::SkipEmptyParts)) {
        QStringList toks = alt.split(u' ', Qt::SkipEmptyParts);
        std::sort(toks.begin(), toks.end());
        alts << toks.join(u' ');
    }
    return alts.join(u'|');
}

QString InputSettings::bindingFor(int nativeScanCode, int modifiers) const
{
    const QString key = KeyNames::all().value(nativeScanCode - 8);   // XKB keycodes are evdev's plus 8
    if (key.isEmpty()) return {};
    QStringList parts;
    if (modifiers & Qt::MetaModifier) parts << QStringLiteral("<super>");
    if (modifiers & Qt::ControlModifier) parts << QStringLiteral("<ctrl>");
    if (modifiers & Qt::AltModifier) parts << QStringLiteral("<alt>");
    if (modifiers & Qt::ShiftModifier) parts << QStringLiteral("<shift>");
    parts << key;
    return parts.join(u' ');
}

QString InputSettings::setShortcut(const QString &id, const QString &binding)
{
    const Shortcuts::Entry *e = Shortcuts::byId(id);
    if (!e || !e->editable) return tr("This one can’t be changed.");
    // A letter on its own would stop that letter from typing
    static const QRegularExpression fkey(QStringLiteral("^KEY_F\\d+$"));     // F1–F24, not the letter F
    if (!binding.contains(u'<') && !fkey.match(binding.trimmed()).hasMatch() && !isMediaKey(binding))
        return tr("Use Super, Ctrl or Alt with it, or a function key: on its own it would stop typing.");
    const QString want = normalized(binding);
    // Already used by another of the desktop's shortcuts?
    for (const Shortcuts::Entry &o : Shortcuts::all()) {
        if (o.id == e->id) continue;
        for (const QString &alt : shortcutValue(QString::fromLatin1(o.id)).split(u'|', Qt::SkipEmptyParts))
            if (normalized(alt) == want) return tr("Already used for “%1”.").arg(tr(o.what));
    }
    // Or by one of Wayfire's own that isn't listed (quarters of the screen, …)
    const QHash<QString, QString> ini = WayfireIni::read();
    for (auto it = ini.begin(); it != ini.end(); ++it) {
        if (!isBindingOption(it.key(), it.value())) continue;
        bool listed = false;
        for (const Shortcuts::Entry &o : Shortcuts::all()) if (it.key() == QLatin1String(o.option)) listed = true;
        if (listed) continue;
        for (const QString &alt : value(it.key()).split(u'|', Qt::SkipEmptyParts))
            if (normalized(alt) == want) return tr("Already used by another of the desktop’s shortcuts.");
    }
    const QString why = callShell(QStringLiteral("SetShortcut"), {id, binding});
    load();
    emit changed();
    return why == QLatin1String("no-shell") ? tr("The desktop isn’t running, so shortcuts can’t change now.") : why;
}

void InputSettings::resetShortcuts()
{
    for (const Shortcuts::Entry &e : Shortcuts::all())
        if (e.editable) callShell(QStringLiteral("SetShortcut"), {QString::fromLatin1(e.id), QString()});
    load();
    emit changed();
}

void InputSettings::waitForKeys(bool on) { callShell(QStringLiteral("SuspendShortcuts"), {on}); }

// ---- the keyboard at start-up and on the login screen ----

void InputSettings::readStartupLayout()
{
    // localed's X11 layout: the login screen's keyboard, and (sealed Zirah
    // on a disk) the start-up screen's, which zirah-settings-helper keeps the same
    auto prop = [](const char *name) {
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.locale1"), QStringLiteral("/org/freedesktop/locale1"),
                                                        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
        m << QStringLiteral("org.freedesktop.locale1") << QString::fromLatin1(name);
        const QDBusMessage r = QDBusConnection::systemBus().call(m, QDBus::Block, 3000);
        return r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()
                   ? r.arguments().first().value<QDBusVariant>().variant().toString() : QString();
    };
    const QString layout = prop("X11Layout").section(u',', 0, 0).trimmed();
    m_startupLayout = layout.isEmpty() ? QStringLiteral("us") : layout;
    m_startupVariant = prop("X11Variant").section(u',', 0, 0).trimmed();
}

QString InputSettings::startupLayoutName() const
{
    for (const QVariant &v : allLayouts())
        if (v.toMap().value("value").toString() == m_startupLayout) return v.toMap().value("label").toString();
    return m_startupLayout;
}

void InputSettings::useAtStartup(const QString &code)
{
    static const QRegularExpression ok(QStringLiteral("^[a-z]{2,8}$"));
    if (m_startupBusy || !ok.match(code).hasMatch()) return;
    m_startupBusy = true;
    m_startupError.clear();
    emit changed();
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus st) {
        m_startupBusy = false;
        if (st != QProcess::NormalExit || code != 0) {
            const QStringList lines = QString::fromUtf8(p->readAllStandardError()).trimmed().split(u'\n');
            m_startupError = code == 126 || code == 127 ? tr("That needs an administrator’s password.")
                           : lines.isEmpty() || lines.last().isEmpty() ? tr("The keyboard at start-up wasn’t changed.") : lines.last();
        }
        p->deleteLater();
        readStartupLayout();
        emit changed();
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        m_startupBusy = false;
        m_startupError = tr("The keyboard at start-up wasn’t changed: pkexec isn’t there.");
        p->deleteLater();
        emit changed();
    });
    p->start(QStringLiteral("pkexec"), {QStringLiteral("/usr/libexec/zirah/zirah-settings-helper"), QStringLiteral("keyboard"), code});
}
