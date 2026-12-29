#pragma once
// Welcome's side of the window: the disk's encryption and its recovery key
// (through the root helper), USB sticks to save the key on, the rules for an
// account name, the formats shown as samples, a keyboard change (Welcome
// starts again with the new keyboard), and finishing: the PIN (Strict, on a
// disk the security chip unlocks) or the start-up password (an encrypted disk
// without the chip), then the account made and everything chosen set, then
// the person logged in (greetd, through src/greeter's Greeter).
//
//   pkexec /usr/libexec/zirah/zirah-welcome-helper disk-status | set-pin | set-password | make-recovery-key | finish
//
// The helper (src/admin/welcome-helper.cpp) runs only for the zirah-welcome
// user greetd runs Welcome as, and only while nobody has an account here.
// For pictures there's a demo (--demo): an encrypted disk with a security
// chip, a made-up recovery key, a USB stick, and finishing that only
// pretends; --disk plain shows a disk without encryption (the USB stick, the
// development image), --disk nochip an encrypted one without a security
// chip. ZIRAH_WELCOME_HELPER names a program run in place of pkexec and the
// helper (a wrapper around a test build, say).
//
// On the install stick (/run/zirah/install-stick) the first screen asks what
// to do: install (Install Zirah runs inside this screen, --stick, with what
// was picked here to carry to the computer), try (a guest desktop: the
// helper's "guest", then greetd logs it in with no password) or keep Zirah
// on the stick (the usual steps). On the computer Zirah was installed on
// from the stick, what it carried (/run/zirah/carried, zirah-carried.service)
// is picked already. For pictures: --stick, --carried, --arch arm64.
#include <QObject>
#include <QSize>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QProcess;

class Welcome : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Welcome)
    QML_SINGLETON
    Q_PROPERTY(bool demo READ demo CONSTANT)
    Q_PROPERTY(QString startStep READ startStep CONSTANT)          // --step, for pictures
    Q_PROPERTY(QSize size READ size CONSTANT)                      // --size, for pictures of the whole screen
    // Started by greetd (it hands over GREETD_SOCK): full screen, logs the person in at the end
    Q_PROPERTY(bool session READ session CONSTANT)
    // {known, encrypted, tpm, chip, hasPin, hasPassword, emptyKey, hasRecoveryKey, error} (zirah-disk-helper status)
    Q_PROPERTY(QVariantMap disk READ disk NOTIFY diskChanged)
    Q_PROPERTY(QString recoveryKey READ recoveryKey NOTIFY keyChanged)
    Q_PROPERTY(bool keyBusy READ keyBusy NOTIFY keyChanged)
    Q_PROPERTY(QString keyError READ keyError NOTIFY keyChanged)
    // USB sticks to save the key on: [{id, label, size}]; saving: "", "saving", "saved", "error"
    Q_PROPERTY(QVariantList sticks READ sticks NOTIFY sticksChanged)
    Q_PROPERTY(QString stickState READ stickState NOTIFY sticksChanged)
    Q_PROPERTY(QString stickMessage READ stickMessage NOTIFY sticksChanged)
    // Finishing: "", "pin", "account", "ready" (made; the window logs in next); error says why it stopped
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(QStringList notes READ notes NOTIFY stateChanged)   // what didn't take, but needn't stop anyone
    // What Welcome was doing before it started again with a new keyboard: {step, choices}
    Q_PROPERTY(QVariantMap resumed READ resumed CONSTANT)
    // On the stick, after Zirah Doctor's check asked it to start again (an add-on tried
    // from the stick, board PcCheck): {on, language, formats, keyboard, variant, timezone}
    // of that Try, so Welcome opens the next one by itself and the check goes on
    Q_PROPERTY(QVariantMap checkResume READ checkResume CONSTANT)
    // The keyboard this session types with: {layout, variant}
    Q_PROPERTY(QVariantMap keyboardNow READ keyboardNow CONSTANT)
    // The language Welcome was started in ("de_DE"; "" for none, as in C.UTF-8):
    // the computer's, or the one picked on the stick (zirah-welcome-session)
    Q_PROPERTY(QString languageNow READ languageNow CONSTANT)
    // {computer, version, development, arch, mac (Zirah for Mac: Apple's Virtualization framework)}
    Q_PROPERTY(QVariantMap facts READ facts CONSTANT)
    // Zirah for Mac: what the Mac said (/run/zirah-mac/host.json, src/mac/macd.h):
    // {connected, language, region, keyboard {layout, variant}, timeZone, dark}; {} elsewhere.
    // It may come a moment after Welcome starts (the Mac app connects then)
    Q_PROPERTY(QVariantMap mac READ mac NOTIFY macChanged)
    // Started from the install stick (not yet asked what to do)
    Q_PROPERTY(bool stick READ stick CONSTANT)
    // Started from a DVD ("disc") or Ventoy ("ventoy"): nothing can be kept on it (src/common/onstick.h)
    Q_PROPERTY(QString medium READ medium CONSTANT)
    // What the stick carried to this computer: {language, keyboard, variant, timezone, wifi (its name)}
    Q_PROPERTY(QVariantMap carried READ carried CONSTANT)
    // A Zirah already on a disk here (the stick's "Repair it…"): {found, disk, model, version, beside}
    Q_PROPERTY(QVariantMap zirahFound READ zirahFound NOTIFY zirahFoundChanged)
    // Install Zirah runs inside this screen now
    Q_PROPERTY(bool installerRunning READ installerRunning NOTIFY installerChanged)
    // Problem reports (src/problems): on in this Zirah (a report server is set), its
    // host ("reports.zirah.org") and the keeper's details for the privacy page
    Q_PROPERTY(QVariantMap problemReports READ problemReports CONSTANT)

  public:
    explicit Welcome(QObject *parent = nullptr);

    /** Before the window: --demo, --step, --disk encrypted|plain, --size WxH. */
    static void configure(bool demo, const QString &step, const QString &disk, const QSize &size);

    bool demo() const;
    QString startStep() const;
    QSize size() const;
    bool session() const;
    QVariantMap disk() const { return m_disk; }
    QString recoveryKey() const { return m_key; }
    bool keyBusy() const { return m_keyBusy; }
    QString keyError() const { return m_keyError; }
    QVariantList sticks() const { return m_sticks; }
    QString stickState() const { return m_stickState; }
    QString stickMessage() const { return m_stickMessage; }
    QString state() const { return m_state; }
    QString error() const { return m_error; }
    QStringList notes() const { return m_notes; }
    QVariantMap resumed() const { return m_resumed; }
    QVariantMap checkResume() const;
    QVariantMap keyboardNow() const;
    QString languageNow() const;
    QVariantMap facts() const { return m_facts; }
    bool stick() const;
    QString medium() const;
    QVariantMap problemReports() const;
    QVariantMap carried() const { return m_carried; }
    QVariantMap zirahFound() const { return m_zirahFound; }
    bool installerRunning() const { return m_installer != nullptr; }
    /** Before the window: --stick, --carried, --arch (pictures) */
    static void configureStick(bool stick, bool carried, const QString &arch);

    /** "Alex Lee" → "alex" */
    Q_INVOKABLE QString userNameFor(const QString &fullName) const;
    /** "" when NAME can be an account name, else why not */
    Q_INVOKABLE QString checkUserName(const QString &name) const;
    /** A region's formats, written out, at the time in ZONE: {date, time, number, money, weekStart} */
    Q_INVOKABLE QVariantMap samplesFor(const QString &locale, const QString &zone) const;

    Q_INVOKABLE void refreshDisk();
    /** Makes the recovery key (once; it replaces any earlier one) */
    Q_INVOKABLE void makeRecoveryKey();
    Q_INVOKABLE void refreshSticks();
    Q_INVOKABLE void saveKeyToStick(const QString &id);
    /** Saves where Welcome is (no password or PIN) and starts it again with this
        keyboard, and in LANGUAGE ("de_DE") unless that's "" */
    Q_INVOKABLE void restartWith(const QString &layout, const QString &variant, const QString &language,
                                 const QString &step, const QVariantMap &choices);
    /** Which of its translations Welcome (and Install Zirah) speaks for LOCALE:
        "de", "pt_BR"; "en" when none (programs.txt, src/language) */
    Q_INVOKABLE QString speaksFor(const QString &locale) const;
    /** The PIN (Strict on an encrypted disk), then the account and every choice */
    Q_INVOKABLE void finish(const QVariantMap &choices, const QString &password, const QString &pin);
    Q_INVOKABLE void clearError();
    Q_INVOKABLE void restart();
    Q_INVOKABLE void powerOff();
    /** The stick: is Zirah on a disk here already? (zirahFound) */
    Q_INVOKABLE void findZirah();
    /** The stick: Install Zirah inside this screen, carrying CARRY to the computer
        ({language, languageLabel, keyboard, variant, keyboardLabel, timezone, zoneLabel});
        or its Repair. installerEnded(code) when it's gone: 10 back to the language, 11 to the start */
    Q_INVOKABLE void runInstaller(const QVariantMap &carry, bool repair);
    /** The stick: Try Zirah. The guest is made (state "guest" while it is), then guestReady() */
    Q_INVOKABLE void tryZirah(const QVariantMap &choices);
    /** A guest from before (Try Zirah, logged out): gone */
    Q_INVOKABLE void endGuest();
    /** The time zone a language's country most likely has ("de_DE" → "Europe/Berlin"), or "" */
    Q_INVOKABLE QString zoneForLanguage(const QString &language) const;

  signals:
    void diskChanged();
    void keyChanged();
    void sticksChanged();
    void stateChanged();
    void macChanged();
    void zirahFoundChanged();
    void installerChanged();
    void installerEnded(int code);
    void guestReady();

  public:
    QVariantMap mac() const { return m_mac; }

  private:
    void readMac();
    QVariantMap m_mac;
    class QFileSystemWatcher *m_macWatch = nullptr;
    QProcess *helper(const QStringList &args);
    void setState(const QString &state, const QString &error = {});
    void finishAccount(const QVariantMap &choices, const QString &password);
    QString drawPicture(const QVariantMap &choices) const;
    void readFacts();
    QVariantMap m_disk;
    int m_diskTries = 0;     // refreshDisk's tries in a row that couldn't read the disk (three, then it says so)
    QString m_diskSecret;      // the PIN or start-up password set on the disk (only while Welcome runs)
    QString m_key, m_keyError;
    bool m_keyBusy = false;
    QVariantList m_sticks;
    QString m_stickState, m_stickMessage;
    QString m_state, m_error;
    QStringList m_notes;
    QVariantMap m_resumed, m_facts;
    QVariantMap m_carried, m_zirahFound;
    QProcess *m_installer = nullptr;
};
