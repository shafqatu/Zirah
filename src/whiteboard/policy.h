#pragma once
#include <utility>
// What an organization sets for Whiteboard, which people can't change: its IT
// department's rules for sharing boards (share.h).
//
// Where they are read (when Whiteboard starts, and each time it comes to the front):
//   Mac      a configuration profile with settings for the domain
//            org.zirah.Whiteboard, from an MDM (Jamf, Intune, Kandji, Mosyle…)
//            or installed by hand. Only what a profile forces counts; a
//            person's own `defaults write` doesn't.
//   Zirah   /etc/zirah/whiteboard.conf: Key=Value lines, # for notes (only an
//            administrator can change it). whiteboard.conf.example has them all.
//   Windows  (when Whiteboard comes there) HKLM\Software\Policies\Zirah\Whiteboard
//
// The settings (not set: each person decides):
//   AllowSharing       true/false   false: boards can't be shared from this computer
//   AllowJoining       true/false   false: others' boards can't be joined from it
//   GuestsCanEdit      true/false   guests may (or may not) change a board shared from
//                                   here; the Share sheet's switch is fixed
//   GuestsCanKeepCopy  true/false   … export, print, copy and keep it; fixed
//   MaxGuests          1–64         at most this many people on a board shared from here
//   SharingTimeLimit   minutes      sharing stops by itself after this long (0: no limit)
//   AllowedNetworks    list         only these networks, e.g. "10.0.0.0/8, 100.64.0.0/10":
//                                   sharing offers and lets in only these addresses, and
//                                   joining reaches only them
//   UseAccountName     true/false   true: one's name on a shared board is the computer
//                                   account's full name, not typed
//   AllowAI            true/false   false: AI apps (Claude, Codex, Kiro…) can't reach the board
//                                   and Connect to AI… is off (aibridge.h)
//   GuestWatermark     true/false   true: guests always see their name and the time across a
//                                   shared board (the host can't turn it off)
//   RequireVerifiedGuests true/false  true: only guests with a certificate from the
//                                   organization (TrustedCertificateAuthority) are let in
//   TrustedCertificateAuthority  list  the organization's CA certificates: PEM files' paths
//                                   (or the PEM text) that guests' certificates must chain to
//
// A value that can't be read counts as the strictest it could be (false, 1
// person, 5 minutes, no network), so a typo never opens what was meant to be
// shut. `Whiteboard --policies` (Mac) and `zirah-whiteboard --policies` say
// what is in force and where it came from.
#include <QHostAddress>
#include <QSslCertificate>
#include <QObject>
#include <QStringList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace Wb
{
class Policy : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Whiteboard has one: WhiteboardApp.policy")
    Q_PROPERTY(bool any READ any NOTIFY changed)                          // something is set
    Q_PROPERTY(bool allowSharing READ allowSharing NOTIFY changed)
    Q_PROPERTY(bool allowJoining READ allowJoining NOTIFY changed)
    Q_PROPERTY(bool guestsEditFixed READ guestsEditFixed NOTIFY changed)
    Q_PROPERTY(bool guestsCanEdit READ guestsCanEdit NOTIFY changed)
    Q_PROPERTY(bool guestsKeepFixed READ guestsKeepFixed NOTIFY changed)
    Q_PROPERTY(bool guestsCanKeepCopy READ guestsCanKeepCopy NOTIFY changed)
    Q_PROPERTY(int maxGuests READ maxGuests NOTIFY changed)                // 0: no limit
    Q_PROPERTY(int sharingTimeLimit READ sharingTimeLimit NOTIFY changed)  // minutes; 0: no limit
    Q_PROPERTY(bool networksLimited READ networksLimited NOTIFY changed)
    Q_PROPERTY(bool useAccountName READ useAccountName NOTIFY changed)
    Q_PROPERTY(bool allowAI READ allowAI NOTIFY changed)
    Q_PROPERTY(bool guestWatermark READ guestWatermark NOTIFY changed)
    Q_PROPERTY(bool requireVerifiedGuests READ requireVerifiedGuests NOTIFY changed)

  public:
    static Policy *instance();
    static constexpr const char *kDomain = "org.zirah.Whiteboard";
    static constexpr const char *kFile = "/etc/zirah/whiteboard.conf";
    static const QStringList &keys();

    bool any() const { return !m_values.isEmpty(); }
    bool allowSharing() const { return m_allowSharing; }
    bool allowJoining() const { return m_allowJoining; }
    bool guestsEditFixed() const { return m_editFixed; }
    bool guestsCanEdit() const { return m_canEdit; }
    bool guestsKeepFixed() const { return m_keepFixed; }
    bool guestsCanKeepCopy() const { return m_canKeep; }
    int maxGuests() const { return m_maxGuests; }
    int sharingTimeLimit() const { return m_timeLimit; }
    qint64 minuteMs() const { return m_minuteMs; }    // 60 000 (shorter in tests)
    bool networksLimited() const { return m_networksLimited; }
    bool useAccountName() const { return m_accountName; }
    bool allowAI() const { return m_allowAI; }
    bool guestWatermark() const { return m_watermark; }
    bool requireVerifiedGuests() const { return m_requireVerified; }
    QList<QSslCertificate> trustedAuthorities() const { return m_trustedCAs; }

    // Whether people at this address may be reached or let in
    bool allows(const QHostAddress &address) const;
    QStringList allowedOf(const QStringList &addresses) const;
    // What is in force, for --policies
    QString describe() const;
    QStringList problems() const { return m_problems; }

    Q_INVOKABLE void reload();
    // Tests: these settings in place of this computer's ("_minuteMs" makes a
    // minute shorter); an empty map goes back to this computer's
    void setForTest(const QVariantMap &values);
    // Zirah's file: Key=Value lines
    static QVariantMap readConf(const QByteArray &text);
    // The settings under Zirah's name, with each one under Ferrix's old name
    // that they don't give (oldnames.h); and where they came from
    static std::pair<QVariantMap, QString> withOld(QVariantMap now, const QString &nowFrom, const QVariantMap &old, const QString &oldFrom);

  signals:
    void changed();

  private:
    explicit Policy(QObject *parent = nullptr);
    void apply(const QVariantMap &values, const QString &source);

    QVariantMap m_values;          // as set, by the keys' own names
    QString m_source;              // where they came from
    QStringList m_problems;        // what couldn't be read
    bool m_testing = false;
    bool m_allowSharing = true, m_allowJoining = true;
    bool m_editFixed = false, m_canEdit = true, m_keepFixed = false, m_canKeep = false;
    int m_maxGuests = 0, m_timeLimit = 0;
    qint64 m_minuteMs = 60000;
    bool m_networksLimited = false;
    QList<std::pair<QHostAddress, int>> m_networks;
    bool m_accountName = false;
    bool m_allowAI = true, m_watermark = false, m_requireVerified = false;
    QList<QSslCertificate> m_trustedCAs;
};
}
