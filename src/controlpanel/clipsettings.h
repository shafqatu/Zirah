#pragma once
// Control Panel › Keyboard & Mouse › Typing (canvas board TypingClipboardEmoji,
// step "Settings"): clipboard history and the emoji picker. The settings are
// shell prefs (clip.history, clip.forget, clip.secretCheck, clip.exclude,
// emoji.tone, through ControlPanel.setPref); how many copies there are, when
// they came today and the recent emoji come from the shell
// (org.zirah.Shell.Clipboard), never what was copied.
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

class ClipSettings : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(ClipSettings)
    QML_SINGLETON
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int pinned READ pinned NOTIFY changed)
    // Today's copies: [{minute, gone}]
    Q_PROPERTY(QVariantList today READ today NOTIFY changed)
    Q_PROPERTY(QVariantList recentEmoji READ recentEmoji NOTIFY changed)

public:
    explicit ClipSettings(QObject *parent = nullptr);
    bool ready() const { return m_ready; }
    int count() const { return m_count; }
    int pinned() const { return m_pinned; }
    QVariantList today() const { return m_today; }
    QVariantList recentEmoji() const { return m_recent; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void clear();
    Q_INVOKABLE void clearPins();
    Q_INVOKABLE void clearRecentEmoji();
    /** Apps to leave out: [{value: app id, label: name}] from the installed ones */
    Q_INVOKABLE QVariantList appChoices() const;
    Q_INVOKABLE QString appName(const QString &id) const;

signals:
    void changed();

private slots:
    void shellChanged() { refresh(); }

private:
    void call(const char *method);
    bool m_ready = false;
    int m_count = 0, m_pinned = 0;
    QVariantList m_today, m_recent;
};
