#pragma once
// The key that unlocks the encrypted disk, for Security Center's disk
// encryption tile and level, and Updates & Recovery: how the disk is locked
// (read from /run/zirah/disk.json, which zirah-disk-helper keeps at
// start-up; no secrets in it), and what changes it, each through pkexec
// zirah-disk-helper (an administrator's password):
//   - a new recovery key, which replaces the old one (make-recovery-key; the
//     start-up PIN or password too when the chip can't unlock by itself). The
//     new key is kept here only until the dialog showing it closes; systemd
//     can't show an old one again;
//   - a new PIN or start-up password (set-pin, set-password); on a disk
//     made before the management key, with the one now or the recovery key;
//   - the security chip set up again after it was reset or replaced (set-pin
//     with the recovery key);
//   - the level (set-level): Strict adds the PIN, Standard takes it away;
//   - "Reset this computer" (reset): the data partition is erased and made
//     new at the next start, then Welcome; the computer restarts.
// PINs and passwords go to the helper on its standard input, never as
// arguments, and aren't kept here.
#include <QObject>
#include <QQmlEngine>
#include <QVariantMap>

#include <functional>

class DiskKey : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(DiskKey)
    QML_SINGLETON
    // zirah-disk-helper status: {encrypted, tpm, chip, hasPin, hasPassword, emptyKey, hasRecoveryKey,
    // chipFailed, managed, resealed, sealWait ("" | "sb-off" | "pin" | "auto"), secureBoot, device};
    // known is false until it's read
    Q_PROPERTY(QVariantMap status READ status NOTIFY changed)
    // "chip" | "chip+pin" | "password" | "none" (opens without one) | "" (not encrypted)
    Q_PROPERTY(QString unlocksWith READ unlocksWith NOTIFY changed)
    // What making a key needs typed first: "" | "pin" | "password"
    Q_PROPERTY(QString needs READ needs NOTIFY changed)
    // The chip didn't unlock the disk at this start (reset or replaced): set it up again
    Q_PROPERTY(bool chipFailed READ chipFailed NOTIFY changed)
    // The disk has Zirah's management key: changes need only an administrator's password
    // (the chip doesn't answer once Zirah runs, so the PIN now can't be checked)
    Q_PROPERTY(bool managed READ managed NOTIFY changed)
    // The level switch changes the disk's PIN too: the chip unlocks this disk and is here
    Q_PROPERTY(bool levelHasPin READ levelHasPin NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString newKey READ newKey NOTIFY changed)     // shown once, then forgotten
    // What was done last: "pin" | "password" | "chip" | "level" | "reset" | "" (cleared by forget())
    Q_PROPERTY(QString done READ done NOTIFY changed)
    // Tests only (pictures of the dialogs): ZIRAH_TEST_DIALOG=disk:strict | key | report | reset
    Q_PROPERTY(QString testDialog READ testDialog CONSTANT)

  public:
    explicit DiskKey(QObject *parent = nullptr);
    QVariantMap status() const { return m_status; }
    QString unlocksWith() const;
    QString needs() const;
    bool chipFailed() const { return m_status.value(QStringLiteral("chipFailed")).toBool(); }
    bool managed() const { return m_status.value(QStringLiteral("managed")).toBool(); }
    bool levelHasPin() const;
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }
    QString newKey() const { return m_key; }
    QString done() const { return m_done; }
    QString testDialog() const;

    Q_INVOKABLE void refresh();
    /** A new recovery key (asks for an administrator's password); secret: the PIN or password, if needed */
    Q_INVOKABLE void makeRecoveryKey(const QString &secret);
    /** A new start-up PIN (or none: the chip alone); current: the PIN now or the recovery key */
    Q_INVOKABLE void setPin(const QString &pin, const QString &current);
    /** A new start-up password (a disk without the chip); current: the one now or the recovery key */
    Q_INVOKABLE void setPassword(const QString &password, const QString &current);
    /** The chip set up again with the recovery key; pin: the start-up PIN at Strict, else "" */
    Q_INVOKABLE void renewChip(const QString &recoveryKey, const QString &pin);
    /** Security Center's level: strict adds `pin`, standard takes it away (current: the PIN or recovery key) */
    Q_INVOKABLE void setLevel(const QString &level, const QString &pin, const QString &current);
    /** Erase the data partition and restart into Welcome (an administrator's password) */
    Q_INVOKABLE void resetComputer();
    /** The dialog closed: the key, any error and what was done go */
    Q_INVOKABLE void forget();

  signals:
    void changed();

  private:
    void runHelper(const QString &what, const QStringList &args, QByteArray input, const QString &failed,
                   const std::function<void(const QString &out)> &ok = {});
    QVariantMap m_status;
    bool m_busy = false;
    QString m_error, m_key, m_done;
};
