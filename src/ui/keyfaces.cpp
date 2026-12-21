#include "keyfaces.h"

#include <QRegularExpression>

#include <xkbcommon/xkbcommon-keysyms.h>
#include <xkbcommon/xkbcommon.h>

namespace {
// The keys that type something, by their place (a pc105 keyboard)
const char *const kKeys[] = {
    "TLDE", "AE01", "AE02", "AE03", "AE04", "AE05", "AE06", "AE07", "AE08", "AE09", "AE10", "AE11", "AE12",
    "AD01", "AD02", "AD03", "AD04", "AD05", "AD06", "AD07", "AD08", "AD09", "AD10", "AD11", "AD12", "BKSL",
    "AC01", "AC02", "AC03", "AC04", "AC05", "AC06", "AC07", "AC08", "AC09", "AC10", "AC11",
    "AB01", "AB02", "AB03", "AB04", "AB05", "AB06", "AB07", "AB08", "AB09", "AB10",
};

struct Dead {
    xkb_keysym_t sym;
    char16_t face;      // what the key shows
    char16_t combining; // what it adds to a letter
};
const Dead kDead[] = {
    {XKB_KEY_dead_grave, u'`', 0x0300},      {XKB_KEY_dead_acute, u'´', 0x0301},     {XKB_KEY_dead_circumflex, u'^', 0x0302},
    {XKB_KEY_dead_tilde, u'~', 0x0303},      {XKB_KEY_dead_macron, u'¯', 0x0304},    {XKB_KEY_dead_breve, u'˘', 0x0306},
    {XKB_KEY_dead_abovedot, u'˙', 0x0307},   {XKB_KEY_dead_diaeresis, u'¨', 0x0308}, {XKB_KEY_dead_abovering, u'˚', 0x030A},
    {XKB_KEY_dead_doubleacute, u'˝', 0x030B}, {XKB_KEY_dead_caron, u'ˇ', 0x030C},    {XKB_KEY_dead_cedilla, u'¸', 0x0327},
    {XKB_KEY_dead_ogonek, u'˛', 0x0328},
};

const Dead *deadOf(xkb_keysym_t sym)
{
    for (const Dead &d : kDead)
        if (d.sym == sym) return &d;
    return nullptr;
}

QString faceOf(xkb_keysym_t sym)
{
    if (const Dead *d = deadOf(sym)) return QString(QChar(d->face));
    const uint32_t u = xkb_keysym_to_utf32(sym);
    if (u == 0 || u < 0x20 || u == 0x7F) return {};
    return QString::fromUcs4(reinterpret_cast<const char32_t *>(&u), 1);
}

bool rightToLeft(const QString &text)
{
    for (const QChar c : text)
        if (c.direction() == QChar::DirR || c.direction() == QChar::DirAL) return true;
    return false;
}
}   // namespace

KeyFaces::KeyFaces(QObject *parent) : QObject(parent) {}

KeyFaces::~KeyFaces()
{
    if (m_xkb) xkb_context_unref(m_xkb);
}

QVariantMap KeyFaces::layoutOf(const QString &inputMethod) const
{
    // Fcitx's keyboard ways: keyboard-us, keyboard-ara, keyboard-pk-urd-crulp, keyboard-af-ps
    // (an xkb layout has no "-" in its name; its variant may)
    static const QRegularExpression re(QStringLiteral("^keyboard-([a-z]{2,8})(?:-([A-Za-z0-9_-]{1,40}))?$"));
    const auto m = re.match(inputMethod);
    if (!m.hasMatch()) return {{QStringLiteral("layout"), QStringLiteral("us")}, {QStringLiteral("variant"), QString()}, {QStringLiteral("own"), false}};
    return {{QStringLiteral("layout"), m.captured(1)}, {QStringLiteral("variant"), m.captured(2)}, {QStringLiteral("own"), true}};
}

QVariantMap KeyFaces::faces(const QString &layout, const QString &variant)
{
    const QString key = layout + QLatin1Char(':') + variant;
    if (const auto it = m_cache.constFind(key); it != m_cache.cend()) return *it;
    if (!m_xkb) m_xkb = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (!m_xkb) return {};
    const QByteArray l = layout.toLatin1(), v = variant.toLatin1();
    const xkb_rule_names names = {"evdev", "pc105", l.constData(), v.constData(), ""};
    xkb_keymap *keymap = xkb_keymap_new_from_names(m_xkb, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
    if (!keymap) {
        // (a layout this computer doesn't have: the US faces, said so)
        if (layout == QLatin1String("us") && variant.isEmpty()) return {};
        QVariantMap us = faces(QStringLiteral("us"));
        us[QStringLiteral("missing")] = true;
        return us;
    }
    QVariantMap keys;
    QString all;
    for (const char *name : kKeys) {
        const xkb_keycode_t code = xkb_keymap_key_by_name(keymap, name);
        if (code == XKB_KEYCODE_INVALID) continue;
        const xkb_keysym_t *syms = nullptr;
        xkb_keysym_t base = XKB_KEY_NoSymbol, shift = XKB_KEY_NoSymbol;
        if (xkb_keymap_key_get_syms_by_level(keymap, code, 0, 0, &syms) == 1) base = syms[0];
        if (xkb_keymap_key_get_syms_by_level(keymap, code, 0, 1, &syms) == 1) shift = syms[0];
        if (shift == XKB_KEY_NoSymbol) shift = base;
        const QString b = faceOf(base), s = faceOf(shift);
        all += b;
        keys.insert(QString::fromLatin1(name), QVariantMap{
            {QStringLiteral("code"), int(code)}, {QStringLiteral("base"), b}, {QStringLiteral("shift"), s},
            {QStringLiteral("baseSym"), int(base)}, {QStringLiteral("shiftSym"), int(shift)},
            {QStringLiteral("baseDead"), deadOf(base) != nullptr}, {QStringLiteral("shiftDead"), deadOf(shift) != nullptr}});
    }
    xkb_keymap_unref(keymap);
    QVariantMap out{{QStringLiteral("layout"), layout}, {QStringLiteral("variant"), variant}, {QStringLiteral("keys"), keys},
                    {QStringLiteral("rtl"), rightToLeft(all)}};
    m_cache.insert(key, out);
    return out;
}

QString KeyFaces::compose(int deadSym, const QString &letter) const
{
    const Dead *d = deadOf(xkb_keysym_t(deadSym));
    if (!d) return letter;
    if (letter.isEmpty() || letter == QLatin1String(" ")) return QString(QChar(d->face));   // the accent itself, as on a real keyboard
    const QString joined = (letter + QChar(d->combining)).normalized(QString::NormalizationForm_C);
    // (no single character for it: the accent, then the letter)
    return joined.size() == letter.size() ? joined : QString(QChar(d->face)) + letter;
}
