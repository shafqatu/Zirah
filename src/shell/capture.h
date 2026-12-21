#pragma once
// The red light in the top bar while something records or shares the screen,
// and keeping the shell's password cards out of every capture. Both talk to
// Zirah's capture plugin in the compositor (src/capture) over Wayfire's IPC.
//
// Only Zirah's own capture programs can read the screen (the plugin offers
// its capture protocol to them alone): zirah-screenshot while it records,
// and the screen-sharing portal for an app that asked and was let in.
// `zirah-capture/sessions` names the ones that took a frame of a recording or
// a share in the last two seconds. The plugin says when one starts
// (`zirah-capture/watch`), and it is asked once a second from then until
// there is none. Stop asks the program itself over D-Bus to stop.
//
// `zirah-capture/protect` makes the shell's overlay surface black in every
// screenshot, recording and share while it shows a password or a pairing code.
//
// Without the plugin (an older image, a wayfire.ini of your own) the methods
// don't exist: no light, nothing logged.
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;
class WayfireIpc;

class CaptureMonitor : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Capture)
    QML_SINGLETON
    // What captures the screen now: [{kind: recording|sharing|casting|friend|other, label, exe, pid, since, time}]
    // (casting: Cast's mirror, which has its own light, CastLight.qml)
    // (time: "01:24", how long it has been going)
    Q_PROPERTY(QVariantList sessions READ sessions NOTIFY changed)
    Q_PROPERTY(bool recording READ recording NOTIFY changed)
    // How long Screenshot has been recording: "01:24", or "1:02:03"
    Q_PROPERTY(QString recordingTime READ recordingTime NOTIFY changed)
    Q_PROPERTY(int recordingSeconds READ recordingSeconds NOTIFY changed)
    // The apps that see the screen through the portal, by name
    Q_PROPERTY(QStringList sharingWith READ sharingWith NOTIFY changed)

public:
    explicit CaptureMonitor(QObject *parent = nullptr);
    static CaptureMonitor *instance();
    static CaptureMonitor *create(QQmlEngine *, QJSEngine *);

    QVariantList sessions() const { return m_sessions; }
    bool recording() const { return m_recordingSeconds >= 0; }
    QString recordingTime() const;
    int recordingSeconds() const { return m_recordingSeconds; }
    QStringList sharingWith() const { return m_sharingWith; }

    // Ask Screenshot to stop recording (it keeps the recording and opens it to trim)
    Q_INVOKABLE void stopRecording();
    // Ask the portal to stop every screen share
    Q_INVOKABLE void stopSharing();
    // Overlay.qml shows or hides a password or a pairing code
    Q_INVOKABLE void protectOverlay(bool on);

    static QString duration(qint64 seconds);

signals:
    void changed();

private:
    void poll();
    void read(const QJsonObject &reply);
    void sendProtect();

    WayfireIpc *m_ipc;
    QTimer m_poll;
    bool m_asking = false;           // a sessions request is on its way
    bool m_pluginMissing = false;
    bool m_told = false;             // the plugin says when a recording or a share starts
    QVariantList m_sessions;
    QStringList m_sharingWith;
    int m_recordingSeconds = -1;
    bool m_protect = false;          // what the overlay wants
    QTimer m_unprotect;              // off only once the card is surely gone from the screen
};
