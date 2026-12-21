#include "settingsportal.h"
#include "dbustypes.h"

#include <QColor>
#include <QMetaProperty>
#include <QTimer>

namespace portal
{
namespace
{
const QString kAppearance = QStringLiteral("org.freedesktop.appearance");
const QString kInterface = QStringLiteral("org.gnome.desktop.interface");
const QString kWm = QStringLiteral("org.gnome.desktop.wm.preferences");
const QString kA11y = QStringLiteral("org.gnome.desktop.a11y.interface");

bool wanted(const QString &ns, const QStringList &patterns)
{
    if (patterns.isEmpty()) return true;
    for (const QString &p : patterns) {
        if (p.isEmpty() || p == ns) return true;
        if (p.endsWith(QLatin1Char('*')) && ns.startsWith(p.chopped(1))) return true;
    }
    return false;
}

// Variants in a{sv} compare by their D-Bus value
bool same(const QVariant &a, const QVariant &b)
{
    if (a.metaType() != b.metaType()) return false;
    if (a.canConvert<Colour>() && a.metaType() == QMetaType::fromType<Colour>()) {
        const Colour x = a.value<Colour>(), y = b.value<Colour>();
        return qFuzzyCompare(x.r + 1, y.r + 1) && qFuzzyCompare(x.g + 1, y.g + 1) && qFuzzyCompare(x.b + 1, y.b + 1);
    }
    return a == b;
}
}

SettingsPortal::SettingsPortal(AppsContext *ctx, QObject *parent) : QObject(parent), m_ctx(ctx)
{
    m_last = values();
    if (!m_ctx->look) return;
    // Any of the look's properties changing: tell apps what changed
    const QMetaObject *mo = m_ctx->look->metaObject();
    const QMetaMethod slot = metaObject()->method(metaObject()->indexOfSlot("lookChanged()"));
    for (int i = mo->propertyOffset(); i < mo->propertyCount(); ++i) {
        const QMetaProperty p = mo->property(i);
        if (p.hasNotifySignal()) connect(m_ctx->look, p.notifySignal(), this, slot);
    }
}

SettingsMap SettingsPortal::values() const
{
    QObject *look = m_ctx->look;
    const bool dark = look && look->property("dark").toBool();
    const QColor accent = look ? look->property("accent").value<QColor>() : QColor(QStringLiteral("#2563EB"));
    const bool contrast = look && look->property("contrast").toBool();
    const bool reduce = look && look->property("reduceMotion").toBool();
    const QString font = look ? look->property("font").toString() : QStringLiteral("Inter");
    const QString monoFont = look ? look->property("monoFont").toString() : QString();
    const double scale = look ? qMax(0.5, look->property("textScale").toDouble()) : 1.0;
    // Zirah's text is 13 px; as points at 96 dpi (GTK's font names), at the person's size
    const int points = qMax(8, qRound(13 * scale * 0.75));
    const int cursorSize = qEnvironmentVariableIntValue("XCURSOR_SIZE") > 0 ? qEnvironmentVariableIntValue("XCURSOR_SIZE") : 24;
    const QString cursorTheme = qEnvironmentVariableIsEmpty("XCURSOR_THEME") ? QStringLiteral("Adwaita") : qEnvironmentVariable("XCURSOR_THEME");

    SettingsMap out;
    out.insert(kAppearance, {
        // 0 no preference, 1 dark, 2 light: a Zirah theme is one or the other
        {QStringLiteral("color-scheme"), uint(dark ? 1 : 2)},
        {QStringLiteral("accent-color"), QVariant::fromValue(Colour{accent.redF(), accent.greenF(), accent.blueF()})},
        {QStringLiteral("contrast"), uint(contrast ? 1 : 0)},
        {QStringLiteral("reduced-motion"), uint(reduce ? 1 : 0)},
    });
    QVariantMap iface{
        {QStringLiteral("color-scheme"), dark ? QStringLiteral("prefer-dark") : QStringLiteral("default")},
        {QStringLiteral("gtk-theme"), dark ? QStringLiteral("Adwaita-dark") : QStringLiteral("Adwaita")},
        {QStringLiteral("icon-theme"), dark ? QStringLiteral("Papirus-Dark") : QStringLiteral("Papirus")},
        {QStringLiteral("cursor-theme"), cursorTheme},
        {QStringLiteral("cursor-size"), cursorSize},
        {QStringLiteral("enable-animations"), !reduce},
        {QStringLiteral("text-scaling-factor"), scale},
        {QStringLiteral("toolbar-style"), QStringLiteral("both-horiz")},
    };
    if (!font.isEmpty()) {
        iface.insert(QStringLiteral("font-name"), QStringLiteral("%1 %2").arg(font).arg(points));
        iface.insert(QStringLiteral("document-font-name"), QStringLiteral("%1 %2").arg(font).arg(points));
    }
    if (!monoFont.isEmpty()) iface.insert(QStringLiteral("monospace-font-name"), QStringLiteral("%1 %2").arg(monoFont).arg(points));
    out.insert(kInterface, iface);
    // Zirah's window buttons are on the left: close, minimize, maximize
    out.insert(kWm, {{QStringLiteral("button-layout"), QStringLiteral("close,minimize,maximize:")}});
    out.insert(kA11y, {{QStringLiteral("high-contrast"), contrast}});
    return out;
}

SettingsMap SettingsPortal::readAll(const QStringList &namespaces) const
{
    SettingsMap out;
    const SettingsMap all = values();
    for (auto it = all.begin(); it != all.end(); ++it)
        if (wanted(it.key(), namespaces)) out.insert(it.key(), it.value());
    return out;
}

bool SettingsPortal::read(const QString &ns, const QString &key, QVariant *value) const
{
    const SettingsMap all = values();
    const auto it = all.find(ns);
    if (it == all.end() || !it->contains(key)) return false;
    *value = it->value(key);
    return true;
}

void SettingsPortal::lookChanged()
{
    // Several properties change at once with a theme: once, after they settled
    static bool queued = false;
    if (queued) return;
    queued = true;
    QTimer::singleShot(0, this, [this] {
        queued = false;
        const SettingsMap now = values();
        for (auto ns = now.begin(); ns != now.end(); ++ns)
            for (auto kv = ns->begin(); kv != ns->end(); ++kv) {
                const QVariant before = m_last.value(ns.key()).value(kv.key());
                if (!same(before, kv.value())) emit settingChanged(ns.key(), kv.key(), QDBusVariant(kv.value()));
            }
        m_last = now;
    });
}
}
