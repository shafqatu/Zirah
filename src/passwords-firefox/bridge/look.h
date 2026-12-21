#pragma once
// The desktop's look for the add-on's panels: the theme and the few settings
// that change how they're drawn, read from ~/.config/zirah/shell.json (the
// shell writes it; web content can't read files, so the bridge passes it on)
// and watched, so an open page follows a theme change like the rest of the
// desktop. Only known values get through: the add-on puts them into CSS.
#include <QFileSystemWatcher>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>

namespace zirah::passwords
{
struct Look
{
    QString theme = QStringLiteral("Frosted");   // Frosted, Glass, Gel, Unix Classic, Gray Classic, Mono
    QString accent;                              // "#RRGGBB" (only Frosted takes one) or ""
    QString uiFont;                              // the person's own UI font, or "" for the theme's
    QString textSize = QStringLiteral("Default");   // Small, Default, Large, Larger
    bool reduceMotion = false;

    QJsonObject toJson() const;
    bool operator==(const Look &) const = default;
    /** Parse shell.json's text; unknown or odd values fall back to the defaults. */
    static Look fromSettings(const QByteArray &json);
};

class LookWatcher : public QObject
{
    Q_OBJECT

  public:
    explicit LookWatcher(QObject *parent = nullptr);
    Look look() const { return m_look; }
    std::function<void()> onChanged;

  private:
    void load();
    void watch();
    QString m_path;
    Look m_look;
    QFileSystemWatcher m_watcher;
    QTimer m_reload;
};
}
