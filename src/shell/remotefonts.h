#pragma once
// Zirah Remote: the fonts for Chinese, Japanese and Korean, offered once
// (src/remote/CONTRACT.md "Letters with no font yet"). Those fonts are an
// add-on (fonts-cjk, 55 MB; src/common/cjkfonts.h) that comes with the first
// such language or way to type (Control Panel › Language & Region › Typing).
// Someone working here from another computer brings such letters without
// either: text their input method typed (remotedesk.cpp), a copy put on this
// clipboard (remoteclip.cpp), the name of a file they dropped
// (remotefiles.cpp). Until the fonts are here, those letters are boxes.
//
// The first time that happens for a connection let in to see and use, while
// the fonts aren't here or on their way, the shell asks the person once, in
// a notification (the one at the other computer sees it in the picture):
// Get the fonts, or No thanks. The answer goes in their settings (the pref
// "remote.fonts" in shell.json: ask, offered, yes, no), so it's never asked
// again, not after a restart either; closing the card counts as No thanks.
// Only where the update service runs (sealed Zirah), and only after it said
// the add-on is there to get: one question to it a run, whatever comes.
//
// Get the fonts asks zirah-updated for the add-on itself, as the screen
// reader does (reader.cpp): InstallAddon "fonts-cjk", an administrator's
// password through the shell's polkit agent, then the add-on followed every
// 2 s until it's here. It joins the running system (Live=yes), and
// Typing::checkSystem takes the fonts into the shell and starts Fcitx again,
// as for the Typing card's Get the fonts. A note says it's coming, then that
// it's here, or why not with Try again and Language & Region….
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <QTimer>

class NotificationServer;

class RemoteFonts : public QObject
{
    Q_OBJECT
public:
    static RemoteFonts *instance();

    // Connection `id` is live in see and use (remotedesk.cpp), or it's gone:
    // only what such a connection brings counts
    void working(const QString &id, bool on);
    // Text from connection `id`'s app that went in here: typed, put on this
    // clipboard, or a dropped file's name
    void came(const QString &id, QStringView text);

private:
    explicit RemoteFonts(QObject *parent);
    void listen(NotificationServer *n);
    void offer();
    void answered(bool yes);
    void get();
    void follow();
    void failed(const QString &why);
    void tell(const QString &summary, const QString &body, const QStringList &actions = {});
    static QString choice();
    static void choose(const QString &what);

    enum class Step { Idle, Checking, Done };
    QSet<QString> m_working;
    Step m_step = Step::Idle;  // Done: asked the update service this run (and offered, maybe)
    uint m_offer = 0;          // the question, while it's there
    uint m_note = 0;           // the fetch's note: coming, here, or why not
    bool m_asking = false;     // InstallAddon hasn't answered yet (the password, maybe)
    bool m_checking = false;
    bool m_listening = false;
    qint64 m_since = 0;        // queued then
    QTimer m_follow;
};
