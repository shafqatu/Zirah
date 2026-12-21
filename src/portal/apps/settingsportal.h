#pragma once
// org.freedesktop.impl.portal.Settings: the desktop's look for other apps,
// live (AppearanceSource.qml follows ~/.config/zirah/shell.json):
//
//   org.freedesktop.appearance       color-scheme (1 dark, 2 light: each Zirah
//                                    theme is one or the other), accent-color
//                                    (the theme's accent), contrast (1 with
//                                    Accessibility's high contrast), reduced-motion
//   org.gnome.desktop.interface      the same for GTK and older apps: color-scheme,
//                                    gtk-theme (Adwaita or Adwaita-dark),
//                                    icon-theme (Papirus), fonts, cursor,
//                                    enable-animations, text-scaling-factor
//   org.gnome.desktop.wm.preferences button-layout: close, minimize, maximize
//                                    on the left, as Zirah's own windows have them
//   org.gnome.desktop.a11y.interface high-contrast
#include "appsportal.h"

#include <QObject>

namespace portal
{
class SettingsPortal : public QObject
{
    Q_OBJECT

  public:
    explicit SettingsPortal(AppsContext *ctx, QObject *parent = nullptr);
    /** Everything in these namespaces ("org.gnome.*" takes those starting so; none: all). */
    SettingsMap readAll(const QStringList &namespaces) const;
    /** One value; false when there is no such setting. */
    bool read(const QString &ns, const QString &key, QVariant *value) const;
    bool accept(const QDBusMessage &call) const { return acceptNow(m_ctx->portal, call); }
    /** All settings now, as the look says. */
    SettingsMap values() const;

  signals:
    void settingChanged(const QString &ns, const QString &key, const QDBusVariant &value);

  private slots:
    void lookChanged();

  private:
    AppsContext *m_ctx;
    SettingsMap m_last;
};
}
