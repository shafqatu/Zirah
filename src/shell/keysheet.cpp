#include "keysheet.h"

#include "a11ykeys.h"
#include "keynames.h"
#include "sessionsettings.h"
#include "shell.h"
#include "typing.h"
#include "wayfire.h"

#include <QFile>
#include <QJsonArray>
#include <QPointer>

using namespace sheet;

static QPointer<KeySheet> s_sheet;

KeySheet::KeySheet(QObject *parent) : QObject(parent)
{
    s_sheet = this;
    QFile f(QStringLiteral(":/zirah/appkeys.json"));
    QString error;
    if (f.open(QIODevice::ReadOnly)) m_apps = readApps(f.readAll(), &error);
    if (m_apps.isEmpty()) qWarning("zirah-shell: the apps' shortcuts can't be read: %s", qPrintable(error));
    m_sticky.setSingleShot(true);
    connect(&m_sticky, &QTimer::timeout, this, [this] {
        const A11yKeys *a = A11yKeys::instance();
        if (!a || !a->latched().contains(QLatin1String("Super")) || !m_up.isEmpty()) return;
        m_bySticky = true;
        ShellController *c = ShellController::instance();
        if (!c || !c->ipc()) return;
        c->ipc()->call(QStringLiteral("zirah-input/keyboard"), {}, [this](const QJsonObject &r) {
            if (!m_bySticky || !m_up.isEmpty()) return;
            m_kb = Keyboard::fromJson(r.value(QLatin1String("result")).toObject());
            // Sticky keys' Super is Super on every keyboard, a Mac's too
            m_kb.mac = false;
            show(QStringLiteral("held"));
            stickyChanged();
        });
    });
    // (made first here when nothing else has yet)
    if (A11yKeys *a = A11yKeys::create(nullptr, nullptr)) connect(a, &A11yKeys::modsChanged, this, &KeySheet::stickyChanged);
    if (ShellController *c = ShellController::instance())
        connect(c, &ShellController::settingsChanged, this, &KeySheet::viewChanged);
}

KeySheet::~KeySheet() = default;

KeySheet *KeySheet::instance() { return s_sheet; }

KeySheet *KeySheet::create(QQmlEngine *, QJSEngine *)
{
    KeySheet *s = s_sheet ? s_sheet.data() : new KeySheet(ShellController::instance());
    QJSEngine::setObjectOwnership(s, QJSEngine::CppOwnership);
    return s;
}

// ---- when it's up ----

void KeySheet::holdEvent(const QJsonObject &e)
{
    const QString what = e.value(QLatin1String("what")).toString();
    auto modsOf = [](const QJsonArray &a) {
        int m = 0;
        for (const QJsonValue &v : a) {
            const QString s = v.toString();
            m |= s == QLatin1String("ctrl") ? Ctrl : s == QLatin1String("alt") ? Alt : s == QLatin1String("shift") ? Shift : 0;
        }
        return m;
    };
    if (what == QLatin1String("on")) {
        if (m_up == QLatin1String("kept")) { setMods(modsOf(e.value(QLatin1String("mods")).toArray())); return; }
        m_kb = Keyboard::fromJson(e);
        m_mods = modsOf(e.value(QLatin1String("mods")).toArray());
        show(QStringLiteral("held"));
    } else if (what == QLatin1String("mods")) {
        if (!m_up.isEmpty()) setMods(modsOf(e.value(QLatin1String("mods")).toArray()));
    } else if (what == QLatin1String("key")) {
        // The key did what it does; one with nothing to do changes nothing
        const int code = e.value(QLatin1String("key")).toInt();
        const QString name = code == KEY_ESC ? QStringLiteral("KEY_ESC") : KeyNames::all().value(code);
        const Item item = m_layers.value(m_mods).value(name);
        if (item.does == QLatin1String("keep")) return;   // Super+/ itself (keep())
        if (!item.id.isEmpty() || code == KEY_ESC) away();
    } else if (what == QLatin1String("click")) {
        away();
    } else if (what == QLatin1String("off")) {
        if (m_up == QLatin1String("held")) away();
        else if (!m_up.isEmpty()) setMods(0);
    }
}

// Sticky keys: Super tapped stays down by itself until the next key
void KeySheet::stickyChanged()
{
    const A11yKeys *a = A11yKeys::instance();
    ShellController *c = ShellController::instance();
    if (!a || !c) return;
    const int wait = qRound(c->prefs().value(QStringLiteral("sheet.hold")).toString().toDouble() * 1000);   // ("off" is 0)
    // (Super locked by a second tap stays for many keys: no sheet over them)
    if (!a->latched().contains(QLatin1String("Super"))) {
        m_sticky.stop();
        if (m_bySticky) { m_bySticky = false; if (m_up == QLatin1String("held")) away(); }
        return;
    }
    if (m_up.isEmpty() && !m_bySticky && wait > 0 && !m_sticky.isActive()) m_sticky.start(qMax(400, wait));
    if (m_bySticky && !m_up.isEmpty()) {
        const QStringList down = a->latched() + a->locked();
        setMods((down.contains(QLatin1String("Ctrl")) ? Ctrl : 0) | (down.contains(QLatin1String("Alt")) ? Alt : 0)
                | (down.contains(QLatin1String("Shift")) ? Shift : 0));
    }
}

void KeySheet::show(const QString &how)
{
    if (ShellController *c = ShellController::instance(); c && m_up.isEmpty())
        m_appId = c->focused().value(QStringLiteral("appId")).toString();
    m_query.clear();
    m_found.clear();
    m_fitting.clear();
    m_hits = 0;
    rebuild();
    if (m_up != how) { m_up = how; emit upChanged(); }
    emit queryChanged();
}

void KeySheet::keep()
{
    if (m_up == QLatin1String("kept")) { away(); return; }
    if (m_up == QLatin1String("held")) { m_mods = 0; m_bySticky = false; show(QStringLiteral("kept")); return; }
    ShellController *c = ShellController::instance();
    m_mods = 0;
    if (!c || !c->ipc() || !c->ipc()->connected()) { show(QStringLiteral("kept")); return; }
    c->ipc()->call(QStringLiteral("zirah-input/keyboard"), {}, [this](const QJsonObject &r) {
        m_kb = Keyboard::fromJson(r.value(QLatin1String("result")).toObject());
        if (m_up.isEmpty()) show(QStringLiteral("kept"));
    });
}

void KeySheet::away()
{
    if (m_up.isEmpty()) return;
    m_up.clear();
    m_mods = 0;
    emit upChanged();
}

// ---- what it shows ----

QString KeySheet::view() const
{
    const ShellController *c = ShellController::instance();
    return c && c->prefs().value(QStringLiteral("sheet.view")).toString() == QLatin1String("list") ? QStringLiteral("list") : QStringLiteral("keys");
}

void KeySheet::setView(const QString &view)
{
    if (ShellController *c = ShellController::instance()) c->setPref(QStringLiteral("sheet.view"), view);
}

QStringList KeySheet::mods() const
{
    QStringList out;
    if (m_mods & Ctrl) out << QStringLiteral("ctrl");
    if (m_mods & Alt) out << QStringLiteral("alt");
    if (m_mods & Shift) out << QStringLiteral("shift");
    return out;
}

QStringList KeySheet::heldCaps() const
{
    QStringList out{m_kb.cap(QStringLiteral("super"))};
    for (const QString &m : mods()) out << (m == QLatin1String("shift") && m_mods != Shift ? QStringLiteral("⇧") : m_kb.cap(m));
    return out;
}

QStringList KeySheet::keepCaps() const
{
    // (on a Mac keyboard with ⌃, which may be held already: ShortcutSheet.qml)
    for (auto l = m_layers.begin(); l != m_layers.end(); ++l)
        for (auto it = l->begin(); it != l->end(); ++it)
            if (it->does == QLatin1String("keep")) return capsFor(m_kb, l.key(), it.key());
    return {};
}

static QString place(int mods, const QString &key) { return QString::number(mods) + u'/' + key; }

QVariantMap KeySheet::described(const Item &item, int mods, const QString &key) const
{
    QStringList caps = capsFor(m_kb, mods, key);
    // One line for the four quarters
    if (item.id == QLatin1String("quarter-tl")) caps.last() = QStringLiteral("← → ↑ ↓");
    return {{QStringLiteral("at"), place(mods, key)}, {QStringLiteral("word"), item.word}, {QStringLiteral("full"), item.full},
            {QStringLiteral("pic"), item.pic}, {QStringLiteral("caps"), caps}};
}

void KeySheet::rebuild()
{
    const ShellController *c = ShellController::instance();
    QHash<QString, QString> bindings;
    if (c) {
        const SessionSettings *s = c->session();
        for (const QString &id : ids()) {
            const QString keys = s->keysOf(id), option = optionOf(id);
            const QString b = !keys.isEmpty() || option.isEmpty() ? keys : s->option(option);
            if (!b.isEmpty() && b != QLatin1String("none")) bindings.insert(id, b);
        }
    }
    m_app = appFor(m_apps, m_appId);
    m_layers = layersFor(m_kb, bindings, m_app, isTerminal(m_appId));

    m_rows.clear();
    for (const QList<Key> &row : rowsFor(m_kb)) {
        QVariantList r;
        for (const Key &k : row)
            r << QVariantMap{{QStringLiteral("key"), k.key}, {QStringLiteral("role"), k.role}, {QStringLiteral("cap"), k.cap}, {QStringLiteral("width"), k.width}};
        m_rows << QVariant(r);
    }

    auto appRow = [&](int n) {
        const AppKey &k = m_app.keys[n];
        return QVariantMap{{QStringLiteral("at"), QStringLiteral("app/%1").arg(n)}, {QStringLiteral("full"), k.full}, {QStringLiteral("pic"), QString()},
                           {QStringLiteral("caps"), capsForCombo(m_kb, k.combo)}};
    };
    // Two that need no Super, in the order people meet them
    QVariantList others;
    auto other = [&](const QString &full, const QStringList &caps) {
        if (!caps.isEmpty()) others << QVariantMap{{QStringLiteral("at"), QString()}, {QStringLiteral("full"), full}, {QStringLiteral("pic"), QString()}, {QStringLiteral("caps"), caps}};
    };
    if (m_kb.mac) {
        other(tr("All desktops"), {QStringLiteral("⌃"), QStringLiteral("↑")});
        other(tr("All windows"), {QStringLiteral("⌃"), QStringLiteral("↓")});
    } else {
        other(tr("Next window"), withoutSuper(m_kb, bindings.value(QStringLiteral("switcher"))));
        other(tr("Screenshot"), withoutSuper(m_kb, bindings.value(QStringLiteral("screenshot"))));
    }

    // Under the keyboard
    QVariantList best;
    if (m_kb.mac) {
        // The app's are on the keys already; Zirah's are with ⌃
        const Layer l = m_layers.value(Ctrl);
        for (const char *id : {"terminal", "clipboard", "half-left", "scale", "lock", "showdesktop"})
            for (auto it = l.begin(); it != l.end(); ++it)
                if (it->id == QLatin1String(id)) { best << described(it.value(), Ctrl, it.key()); break; }
    } else {
        for (int n = 0; n < m_app.keys.size() && best.size() < 6; ++n) best << appRow(n);
    }
    m_strip = {{QStringLiteral("title"), m_kb.mac ? tr("Zirah itself: hold ⌃ too") : m_app.title}, {QStringLiteral("keys"), best},
               {QStringLiteral("otherTitle"), m_kb.mac ? tr("Without ⌘") : tr("Without Super")}, {QStringLiteral("others"), others}};

    // The list: what opens, this window, all of them and the screen, the app
    QHash<QString, QVariantList> groups;
    for (const Row &r : listOf(m_layers))
        if (r.item.group != QLatin1String("app") || groups.value(r.item.group).size() < 11) groups[r.item.group] << described(r.item, r.mods, r.key);
    if (!m_kb.mac)
        for (int n = 0; n < m_app.keys.size() && n < 10; ++n) groups[QStringLiteral("app")] << appRow(n);
    auto column = [](std::initializer_list<std::pair<QString, QVariantList>> parts) {
        QVariantList out;
        for (const auto &[title, rows] : parts)
            if (!rows.isEmpty()) out << QVariantMap{{QStringLiteral("title"), title}, {QStringLiteral("rows"), rows}};
        return QVariant(out);
    };
    m_columns = {column({{tr("Open and find"), groups.value(QStringLiteral("open"))}}),
                 column({{tr("This window"), groups.value(QStringLiteral("win"))}}),
                 column({{tr("All your windows"), groups.value(QStringLiteral("all"))}, {tr("The screen"), groups.value(QStringLiteral("screen"))}}),
                 column({{m_app.title, groups.value(QStringLiteral("app"))}, {m_kb.mac ? tr("Without ⌘") : tr("Any time"), others}})};
    emit boardChanged();
    relight();
}

void KeySheet::relight()
{
    m_lit.clear();
    m_few.clear();
    const Layer l = m_layers.value(m_mods);
    for (auto it = l.begin(); it != l.end(); ++it) m_lit.insert(it.key(), described(it.value(), m_mods, it.key()));
    // Each thing once, the list's order
    QList<Row> rows = listOf(Layers{{m_mods, l}});
    for (const Row &r : rows) m_few << described(r.item, r.mods, r.key);
    m_more.clear();
    for (const auto &[name, bit] : {std::pair<const char *, int>{"ctrl", Ctrl}, {"alt", Alt}, {"shift", Shift}})
        m_more.insert(QString::fromLatin1(name), m_mods & bit ? 0 : int(m_layers.value(m_mods | bit).size()));
    emit litChanged();
}

void KeySheet::setMods(int mods)
{
    if (mods == m_mods) return;
    m_mods = mods;
    relight();
}

void KeySheet::toggleMod(const QString &mod)
{
    const int bit = mod == QLatin1String("ctrl") ? Ctrl : mod == QLatin1String("alt") ? Alt : mod == QLatin1String("shift") ? Shift : 0;
    if (bit) setMods(m_mods ^ bit);
}

// ---- finding one ----

void KeySheet::setQuery(const QString &query)
{
    if (query == m_query) return;
    m_query = query;
    refind();
}

void KeySheet::refind()
{
    m_found.clear();
    QStringList names;
    int where = -1, bestRank = INT_MAX;
    if (!m_query.trimmed().isEmpty()) {
        for (auto l = m_layers.begin(); l != m_layers.end(); ++l)
            for (auto it = l->begin(); it != l->end(); ++it) {
                if (!fits(m_query, it.value())) continue;
                m_found.insert(place(l.key(), it.key()), true);
                // (one line in the list stands for the four quarters)
                if (!names.contains(it->full)) names << it->full;
                if (it->rank < bestRank) { bestRank = it->rank; where = l.key(); }
            }
        for (int n = 0; n < m_app.keys.size(); ++n) {
            const AppKey &k = m_app.keys[n];
            if (!fits(m_query, k.word + u' ' + k.full + u' ' + k.also)) continue;
            m_found.insert(QStringLiteral("app/%1").arg(n), true);
            if (!names.contains(k.full)) names << k.full;
        }
    }
    m_hits = int(names.size());
    m_fitting.clear();
    for (const Row &r : listOf(m_layers)) {
        if (m_fitting.size() >= 6 || !m_found.contains(place(r.mods, r.key))) continue;
        QVariantMap row = described(r.item, r.mods, r.key);
        row.insert(QStringLiteral("caps"), QStringList{m_kb.cap(QStringLiteral("super"))} + row.value(QStringLiteral("caps")).toStringList());
        m_fitting << row;
    }
    if (!m_kb.mac)
        for (int n = 0; n < m_app.keys.size() && m_fitting.size() < 6; ++n)
            if (m_found.contains(QStringLiteral("app/%1").arg(n)))
                m_fitting << QVariantMap{{QStringLiteral("at"), QStringLiteral("app/%1").arg(n)}, {QStringLiteral("full"), m_app.keys[n].full}, {QStringLiteral("pic"), QString()},
                                         {QStringLiteral("caps"), capsForCombo(m_kb, m_app.keys[n].combo)}};
    // The keyboard turns to the modifiers the first one needs
    const Layer now = m_layers.value(m_mods);
    const bool here = std::any_of(now.keyBegin(), now.keyEnd(), [this](const QString &key) { return m_found.contains(place(m_mods, key)); });
    if (m_query.trimmed().isEmpty()) setMods(0);
    else if (!here && where >= 0) setMods(where);
    emit queryChanged();
}

void KeySheet::pressFound()
{
    // As the list shows them: the desktop's first, then the app's
    for (const Row &r : listOf(m_layers))
        if (m_found.contains(place(r.mods, r.key))) { press(place(r.mods, r.key)); return; }
    if (!m_found.isEmpty()) press(m_found.firstKey());
}

// ---- doing one ----

void KeySheet::press(const QString &at)
{
    QString does;
    const QString what = at.section(u'/', 1);
    if (at.startsWith(QLatin1String("app/"))) {
        const int n = what.toInt();
        if (n < 0 || n >= m_app.keys.size()) return;
        does = QStringLiteral("type:") + typed(m_app.keys[n].combo);
    } else {
        does = m_layers.value(at.section(u'/', 0, 0).toInt()).value(what).does;
    }
    if (does.isEmpty()) return;
    if (does == QLatin1String("keep")) { if (m_up != QLatin1String("kept")) keep(); return; }
    const bool kept = m_up == QLatin1String("kept");
    away();
    // Kept open, the sheet had the keyboard: the window in front gets it back first
    QTimer::singleShot(kept ? 200 : 40, this, [this, does] { doIt(does); });
}

void KeySheet::doIt(const QString &does)
{
    ShellController *c = ShellController::instance();
    if (!c) return;
    const QString what = does.section(u':', 1);
    if (does.startsWith(QLatin1String("action:"))) {
        c->inputAction(what);
    } else if (does.startsWith(QLatin1String("keys:"))) {
        c->ipc()->call(QStringLiteral("zirah-input/press"), QJsonObject{{QStringLiteral("binding"), what}}, [what](const QJsonObject &r) {
            if (!r.value(QLatin1String("result")).toObject().value(QLatin1String("done")).toBool())
                qWarning("zirah-shell: the shortcut sheet: nothing took %s", qPrintable(what));
        });
    } else if (does.startsWith(QLatin1String("type:"))) {
        if (Typing *t = Typing::instance()) t->pressKeys(what);
    }
}

void KeySheet::change()
{
    away();
    if (ShellController *c = ShellController::instance()) c->openSettingsPage(QStringLiteral("input/shortcuts"));
}

// ---- for pictures ----

void KeySheet::sample(const QString &words)
{
    QJsonObject letters;
    const bool german = words.contains(QLatin1String("german"));
    for (auto it = KeyNames::all().begin(); it != KeyNames::all().end(); ++it) {
        const QString c = KeyNames::capFor(it.value());
        if (c.size() == 1 && it.key() < 60 && !it.value().startsWith(QLatin1String("KEY_KP"))) letters.insert(QString::number(it.key()), c.toLower());
    }
    if (german) {
        static const QHash<int, QString> de{{KEY_Y, "z"}, {KEY_Z, "y"}, {KEY_LEFTBRACE, "ü"}, {KEY_RIGHTBRACE, "+"}, {KEY_SEMICOLON, "ö"}, {KEY_APOSTROPHE, "ä"},
                                            {KEY_MINUS, "ß"}, {KEY_EQUAL, "´"}, {KEY_GRAVE, "^"}, {KEY_SLASH, "-"}, {KEY_BACKSLASH, "#"}, {KEY_102ND, "<"}};
        for (auto it = de.begin(); it != de.end(); ++it) letters.insert(QString::number(it.key()), it.value());
    }
    m_kb = Keyboard::fromJson({{QStringLiteral("mac"), words.contains(QLatin1String("mac"))}, {QStringLiteral("iso"), german}, {QStringLiteral("letters"), letters}});
    m_mods = 0;
    QString find;
    for (const QString &w : words.split(u' ', Qt::SkipEmptyParts)) {
        if (w == QLatin1String("ctrl")) m_mods |= Ctrl;
        else if (w == QLatin1String("alt")) m_mods |= Alt;
        else if (w == QLatin1String("shift")) m_mods |= Shift;
        else if (w == QLatin1String("list")) setView(QStringLiteral("list"));
        else if (w.startsWith(QLatin1String("app="))) m_appId = w.mid(4);
        else if (w.startsWith(QLatin1String("find="))) find = w.mid(5);
    }
    const QString app = m_appId;
    const int mods = m_mods;
    show(words.startsWith(QLatin1String("kept")) ? QStringLiteral("kept") : QStringLiteral("held"));
    m_appId = app;
    m_mods = mods;
    rebuild();
    if (!find.isEmpty()) setQuery(find);
}
