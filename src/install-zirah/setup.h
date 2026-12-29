#pragma once
// Install Zirah's side of the window: what this computer is (power, Secure
// Boot, the security chip, the stick it runs from), its disks as the root
// helper sees them, and the install or repair itself.
//
//   pkexec /usr/libexec/zirah/zirah-install-helper list-disks
//   pkexec … install DISK erase|beside BYTES CODE [carry]   (CODE: the one-time code for MokManager;
//                                                            carry: what goes to the computer, on standard input)
//   pkexec … install DISK own 0 CODE [carry]                ("Choose my own": the parts that go, Windows'
//                                                            new size, the room, Your files' kind and size and
//                                                            the places, as lines on standard input)
//   pkexec … repair DISK [CODE]
//   pkexec … copy-files DISK PARTITION   (standard input: the recovery key or start-up password)
//
// The helper prints JSON lines (src/admin/install-helper.cpp); this reads
// them as they come. Nothing on a disk changes until install() or repair().
// For pictures of each step there's a demo computer (--demo), with the
// design board's Samsung SSD beside Windows 11 and the SanDisk stick. For
// development, ZIRAH_INSTALL_HELPER names a program run in place of pkexec
// and the helper (a wrapper around a test build, say).
//
// From the stick's first-start screen (Welcome's "Starting from the USB
// stick") it runs embedded: --stick, full screen in the same frame as
// Welcome, with Welcome's four stick steps down the side, and --carry FILE
// (JSON: language, languageLabel, keyboard, variant, keyboardLabel, timezone,
// zoneLabel) for what goes to the computer. Run from Try Zirah's guest
// desktop, the same choices come from /run/zirah/stick-choices. Either way
// the Wi-Fi the stick is on (iwd) is offered too, and the helper reads its
// password itself. --stick exits with 10 for "Back to the language", 11 for
// "Back to the start".
#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QProcess;

class Setup : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Setup)
    QML_SINGLETON
    // The disks: list-disks' JSON as maps (see the helper)
    Q_PROPERTY(QVariantList disks READ disks NOTIFY disksChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY disksChanged)
    Q_PROPERTY(QString disksError READ disksError NOTIFY disksChanged)
    // {battery: {present, percent, charging, onPower}, uefi, secureBoot, secureBootCapable (the
    //  firmware has Secure Boot, on or off), mokEnrolled (Zirah's key is trusted here already),
    //  tpm, tpmVersion, version (Zirah on the stick), stick (its model), sealed (running from an install stick)}
    Q_PROPERTY(QVariantMap facts READ facts NOTIFY factsChanged)
    Q_PROPERTY(QString code READ code CONSTANT)            // six digits, for the blue screen
    Q_PROPERTY(QString startStep READ startStep CONSTANT)  // --step, for pictures
    Q_PROPERTY(bool demo READ demo CONSTANT)
    // Started from a DVD ("disc") or Ventoy ("ventoy"), else "" (src/common/onstick.h)
    Q_PROPERTY(QString medium READ medium CONSTANT)

    // The install or repair, once started
    Q_PROPERTY(QString runKind READ runKind NOTIFY runChanged)   // "", install, repair, copy
    Q_PROPERTY(bool running READ running NOTIFY runChanged)
    Q_PROPERTY(bool finished READ finished NOTIFY runChanged)    // it worked
    Q_PROPERTY(QString stage READ stage NOTIFY runChanged)       // prepare, copy, check, bootsetup, done
    Q_PROPERTY(int pct READ pct NOTIFY runChanged)
    Q_PROPERTY(int stagePct READ stagePct NOTIFY runChanged)
    Q_PROPERTY(QString message READ message NOTIFY runChanged)
    Q_PROPERTY(QString error READ error NOTIFY runChanged)
    Q_PROPERTY(int elapsed READ elapsed NOTIFY runChanged)       // seconds
    Q_PROPERTY(int secondsLeft READ secondsLeft NOTIFY runChanged)   // -1: not known yet
    Q_PROPERTY(QString version READ version NOTIFY runChanged)   // what was installed
    // Zirah's Secure Boot key after an install or repair: queued (the blue screen asks at the
    // next start), enrolled (trusted already), none (no Secure Boot here), nokey
    Q_PROPERTY(QString mok READ mok NOTIFY runChanged)
    Q_PROPERTY(QString errorKind READ errorKind NOTIFY runChanged)   // wrongkey, busy, space
    // Copying files off: {files, bytes, skipped, skippedNames, folder, people, target}
    Q_PROPERTY(QVariantMap copied READ copied NOTIFY runChanged)
    // Making Your files smaller: how small it may become {size, used, min, max, names}, and
    // what was done {size, freed, name}
    Q_PROPERTY(QVariantMap room READ room NOTIFY runChanged)
    Q_PROPERTY(QVariantMap shrunk READ shrunk NOTIFY runChanged)
    // Embedded in the stick's first-start screen (--stick)
    Q_PROPERTY(bool stickMode READ stickMode CONSTANT)
    // What goes to the computer: {language, languageLabel, keyboard, variant, keyboardLabel,
    // timezone, zoneLabel}; {} when nothing does (Install Zirah from a desktop)
    Q_PROPERTY(QVariantMap carry READ carry CONSTANT)
    // The Wi-Fi network the stick is on now (iwd), and whether it goes too
    Q_PROPERTY(QString wifiName READ wifiName NOTIFY wifiChanged)
    Q_PROPERTY(bool bringWifi READ bringWifi WRITE setBringWifi NOTIFY wifiChanged)
    // After the install: what went, {items: [language, keyboard, timezone, wifi], wifi: NAME}
    Q_PROPERTY(QVariantMap carried READ carried NOTIFY runChanged)
    // Zirah Doctor's check of this computer kept on the stick ("Will Zirah work on this
    // computer?"): {found, made, works, step, notyet, untried, verdicts:[…], steps:[…]}
    // read through the helper (it knows which computer this is); the install takes it along
    Q_PROPERTY(QVariantMap check READ check NOTIFY checkChanged)

  public:
    explicit Setup(QObject *parent = nullptr);

    /** Before the window: --demo (the board's computer) and --step (a step, for pictures). */
    static void configure(bool demo, const QString &step);
    /** --stick and --carry FILE (see above) */
    static void configureStick(bool stick, const QString &carryFile);

    QVariantList disks() const { return m_disks; }
    bool loading() const { return m_loading; }
    QString disksError() const { return m_disksError; }
    QVariantMap facts() const { return m_facts; }
    QString code() const { return m_code; }
    QString startStep() const;
    bool demo() const;
    QString medium() const;
    QString runKind() const { return m_runKind; }
    bool running() const { return m_running; }
    bool finished() const { return m_finished; }
    QString stage() const { return m_stage; }
    int pct() const { return m_pct; }
    int stagePct() const { return m_stagePct; }
    QString message() const { return m_message; }
    QString error() const { return m_error; }
    int elapsed() const;
    int secondsLeft() const;
    QString version() const { return m_version; }
    QString mok() const { return m_mok; }
    QString errorKind() const { return m_errorKind; }
    QVariantMap copied() const { return m_copied; }
    QVariantMap room() const { return m_room; }
    QVariantMap shrunk() const { return m_shrunk; }
    bool stickMode() const;
    QVariantMap carry() const { return m_carry; }
    QString wifiName() const { return m_wifiName; }
    bool bringWifi() const { return m_bringWifi; }
    void setBringWifi(bool on);
    QVariantMap carried() const { return m_carried; }
    QVariantMap check() const { return m_check; }

    Q_INVOKABLE void refresh();
    /** Zirah Doctor's This computer, its check started when there's none yet (Try Zirah's desktop) */
    Q_INVOKABLE void openCheck();
    Q_INVOKABLE void install(const QString &disk, const QString &mode, double bytesForZirah, double swapBytes = -1);
    /** "Choose my own": LINES are remove=N, shrink=N BYTES, room=BYTES, format=…, files=BYTES and
        place=KIND BYTES NAME (the helper checks each again); what goes to the computer follows them */
    Q_INVOKABLE void installOwn(const QString &disk, const QStringList &lines);
    Q_INVOKABLE void repair(const QString &disk);
    /** Repair's "Copy your files": SECRET (the recovery key or start-up password) goes to the
        helper's standard input, never on a command line, and isn't kept here */
    Q_INVOKABLE void copyFiles(const QString &disk, const QString &partition, const QString &secret);
    /** Repair's "Make Your files smaller" (what Disks sends people to): how small it may
        become, then making it so; the freed space becomes a place for files called NAME
        at the next start (zirah|shared). SECRET as for copyFiles. */
    Q_INVOKABLE void filesRoom(const QString &disk, const QString &secret);
    Q_INVOKABLE void shrinkFiles(const QString &disk, double bytes, const QString &kind, const QString &name, const QString &secret);
    /** Back to choosing, after an error */
    Q_INVOKABLE void reset();
    Q_INVOKABLE void restart();
    Q_INVOKABLE void powerOff();
    /** Embedded (--stick): back to Welcome, which goes on from where CODE says (10, 11) */
    Q_INVOKABLE void leave(int code);
    /** "512 GB", "8.6 GB": sizes as disks are sold */
    Q_INVOKABLE QString gb(double bytes) const;

  signals:
    void disksChanged();
    void factsChanged();
    void runChanged();
    void wifiChanged();
    void checkChanged();

  private:
    void readFacts();
    void readCheck();
    void readCarry();
    void findWifi();
    void loadDemo();
    void startHelper(const QString &kind, const QStringList &args, const QByteArray &input = {});
    QByteArray carryInput() const;
    void readHelper();
    void helperDone(int exitCode);
    QVariantList m_disks;
    bool m_loading = false;
    QString m_disksError;
    QVariantMap m_facts;
    QString m_code;
    QString m_runKind, m_stage, m_message, m_error, m_version, m_mok, m_errorKind;
    QVariantMap m_copied, m_room, m_shrunk;
    QVariantMap m_carry, m_carried, m_check;
    QString m_wifiName;
    bool m_bringWifi = true;
    bool m_running = false, m_finished = false;
    int m_pct = 0, m_stagePct = 0, m_demoElapsed = -1;
    QElapsedTimer m_clock;
    qint64 m_doneMs = -1;
    QTimer m_tick;
    QProcess *m_helper = nullptr;
    QByteArray m_buffer;
};
