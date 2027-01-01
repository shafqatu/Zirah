#pragma once
// Cast on the session bus: org.zirah.Cast at /org/zirah/Cast. The shell's
// Cast panel and top-bar light, Zirah Video's and Zirah Pictures' TV
// buttons all go through here. Answers are JSON strings, like securityd's.
//
//   Look(b on)                         look for screens while on (per caller; ends when the caller goes)
//   AddScreen(s address) → s id        a Google Cast device by its address ("192.168.1.20" or ":8009"),
//                                      for networks that block discovery; checked like any other, and
//                                      kept for next time in ~/.config/zirah/cast.json ("addresses")
//   ForgetScreen(s id)                 one added by its address: no longer kept or listed
//   On() → b, SetOn(b on)              Control Panel › Casting's switch, kept in cast.json ("on"; none
//                                      there is on, as before the switch was). Off: nothing is looked
//                                      for and no screen is listed or checked, every cast is refused
//                                      (.Off) and the ones going stop, so their firewall doors close.
//                                      SetOn only from Control Panel and the shell (.Refused otherwise)
//   Screens() → s                      [{id, kind, name, model, status, genuine: "yes"|"no"|"unknown",
//                                        video, group, casting}]
//   Status() → s                       {on, looking, sessions: [GoogleCastSession::status()...], wifiDirect}
//   CastFile(s screen, s path, a{sv}) → s session
//                                      options: position (d), subtitle (s id; "" = a file beside it or the
//                                      default track, "none" = off), audio (i stream), autoplay (b),
//                                      trust (b: cast to a screen that isn't proven genuine)
//   CastPhotos(s screen, as paths, i index, a{sv}) → s session      options: slideshow (i seconds), trust
//   ShowPhoto(s session, i index)
//   CastStream(s screen, h fd, s what, s title, a{sv}) → s session
//                                      a live picture as fragmented MP4 on fd; what = "screen" | "window".
//                                      Only the shell (it runs the mirror after the person chose).
//   CastMiracast(s screen, s what, s title, a{sv}) → s session        (shell only; options: pin (s))
//                                      a Miracast display: links up, agrees size and sound, then its
//                                      status says wants: {format: "ts", width, height, fps, level, audio}
//   GivePicture(s session, h fd)       (shell only) the picture it wants, as MPEG-TS
//   SetPin(s session, s pin)           the number the display shows (status phase "pin")
//   Play / Pause / Stop (s session), Seek (s, d), SetVolume (s, d 0–1), SetMuted (s, b), SetSubtitle (s, s id)
//   StopAll()
//   signal Changed()                   anything above changed
//
// Errors: org.zirah.Cast.Error.NotProven (ask the person, then again with
// trust), .Off (casting is turned off), .NoScreen, .Refused, .Failed.
#include "discovery.h"

#include <QDBusContext>
#include <QDBusUnixFileDescriptor>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QVariantMap>

class GoogleCastSession;
class MiracastSession;
class P2P;

class CastService : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Cast")

  public:
    explicit CastService(QObject *parent = nullptr);
    bool registerOnBus();
    Discovery *discovery() { return m_discovery; }
    /** For the command line: start a session directly. */
    GoogleCastSession *startGoogleCast(const Screen &s, bool trust, QString *error);

  public slots:
    Q_SCRIPTABLE void Look(bool on);
    Q_SCRIPTABLE QString Screens();
    Q_SCRIPTABLE QString AddScreen(const QString &address);
    Q_SCRIPTABLE void ForgetScreen(const QString &id);
    Q_SCRIPTABLE bool On() const { return m_on; }
    Q_SCRIPTABLE void SetOn(bool on);
    Q_SCRIPTABLE QString Status();
    Q_SCRIPTABLE QString CastFile(const QString &screen, const QString &path, const QVariantMap &options);
    Q_SCRIPTABLE QString CastPhotos(const QString &screen, const QStringList &paths, int index, const QVariantMap &options);
    Q_SCRIPTABLE void ShowPhoto(const QString &session, int index);
    Q_SCRIPTABLE QString CastStream(const QString &screen, const QDBusUnixFileDescriptor &fd, const QString &what, const QString &title,
                                    const QVariantMap &options);
    Q_SCRIPTABLE QString CastMiracast(const QString &screen, const QString &what, const QString &title, const QVariantMap &options);
    Q_SCRIPTABLE void GivePicture(const QString &session, const QDBusUnixFileDescriptor &fd);
    Q_SCRIPTABLE void SetPin(const QString &session, const QString &pin);
    Q_SCRIPTABLE void Play(const QString &session);
    Q_SCRIPTABLE void Pause(const QString &session);
    Q_SCRIPTABLE void Seek(const QString &session, double seconds);
    Q_SCRIPTABLE void SetVolume(const QString &session, double level);
    Q_SCRIPTABLE void SetMuted(const QString &session, bool muted);
    Q_SCRIPTABLE void SetSubtitle(const QString &session, const QString &subtitle);
    Q_SCRIPTABLE void Stop(const QString &session);
    Q_SCRIPTABLE void StopAll();

  signals:
    Q_SCRIPTABLE void Changed();

  private:
    void changedSoon();
    void prove(const Screen &s);
    void updateLooking();
    void idleCheck();
    GoogleCastSession *session(const QString &id);
    GoogleCastSession *open(const QString &screenId, const QVariantMap &options);
    bool callerIsShell() const;
    /** SetOn's caller is Control Panel or the shell; anyone else is refused (and told) */
    bool callerMaySwitch();
    /** Casting is off: says so to the caller (true) */
    bool refusedOff();
    /** ~/.config/zirah/cast.json, read whole; written back whole, so each key keeps what others put */
    static QJsonObject config();
    static void saveConfig(const QJsonObject &o);
    static QStringList savedAddresses();
    void sendError(const QString &name, const QString &text);

    Discovery *m_discovery;
    P2P *m_p2p = nullptr;
    QHash<QString, QPointer<GoogleCastSession>> m_sessions;
    QHash<QString, QPointer<MiracastSession>> m_mira;
    P2P *p2p();
    bool miracastScreen(const QString &id, Screen *out);
    QHash<QString, QString> m_genuine;   // screen id → "yes" / "no"
    QSet<QString> m_proving;
    QSet<QString> m_lookers;             // bus names that asked to look
    QTimer m_changed, m_idle;
    int m_next = 1;
    bool m_on = true;
};
