#pragma once
// Zirah Remote's sound, the shell's side (src/remote/CONTRACT.md "Sound and
// the microphone"): for each person working here from another computer (see
// and use), the sound helper zirah-remote-sound (src/remotedesktop/
// soundhelper.cpp), with the sound socket to that person's screen program.
//
//   - From the start: its sink, "Sound on <computer>", is where every program
//     plays while they're in, so this Zirah's own speakers stay quiet; the
//     screen's program sends it on as Opus when the app takes it.
//   - The app's microphone: off until the person asks, each time. Asked (and
//     this Zirah isn't locked), the helper makes "Microphone on <computer>", the
//     default microphone while it's there, and the top bar shows it, with Turn
//     off (ScreenSharedPanel.qml). Off when this Zirah locks; once turned off
//     here, it stays off for that connection; it never outlives it.
//
// The helper's line (a SOCK_SEQPACKET pair: a kind, a space and JSON):
//   to it     mic {"on": true, "name"} | mic {"on": false}   stop {}
//   from it   ready {}   mic {"on", "why"?}   bye {"why"}
#include "remotedesk.h"

#include <QHash>
#include <QObject>
#include <QString>

class QProcess;
class QSocketNotifier;
class QTimer;

class RemoteSound : public QObject
{
    Q_OBJECT
public:
    static RemoteSound *instance();

    // Connection `id` is live in see and use: its helper, with `fd` (the
    // shell's end of the sound socket, taken here); `computer` the app's
    // computer's name, as it's shown; `screen` answers its screen's program
    void start(const QString &id, int fd, const QString &computer, const RemoteDesk::Answer &screen);
    // The screen's program asked for the microphone on or off (the app's bar);
    // `using_`: in see and use
    void ask(const QString &id, bool on, bool using_);
    // The top bar's Turn off
    void micOff(const QString &id);
    bool micOn(const QString &id) const;
    // It's gone
    void ended(const QString &id);

signals:
    void changed();

private:
    explicit RemoteSound(QObject *parent) : QObject(parent) {}
    struct Helper {
        QProcess *process = nullptr;
        int control = -1;
        QSocketNotifier *notifier = nullptr;
        RemoteDesk::Answer screen;
        QString computer;
        bool ready = false;
        bool mic = false;      // the helper's microphone is there now
        bool wanted = false;   // the shell's word: it should be
        bool heldOff = false;  // turned off here: no more for this connection
        QString asking;        // why it was last told to change ("asked", "here", "locked"): said back to the app
    };
    void fromHelper(const QString &id);
    void send(Helper &h, const char *kind, const QJsonObject &body);
    void tell(Helper &h, bool on);
    void gone(const QString &id, const QString &why);
    void watchLock();
    QHash<QString, Helper> m_helpers;
    QTimer *m_lockWatch = nullptr;
};
