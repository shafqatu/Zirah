// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The fingerprint reader, through fprintd (1.94, on the
// system bus as net.reactivated.Fprint). Only this service talks to fprintd:
// Zirah's polkit rule (50-zirah-fprintd.rules) refuses checking, adding and
// removing fingers to everyone but root, so the screens and apps can't claim
// the reader or set fingers up behind the rules' back.
//
// Prints stay where fprintd keeps them: on the reader's own chip for
// match-on-chip readers, else as templates in /var/lib/fprint (root only, on
// the encrypted disk). This service keeps only which fingers someone has, the
// names they gave them and the dates (fingerbroker.h's files).
#include "quickmethod.h"

#include <QDBusObjectPath>
#include <QHash>
#include <QPointer>
#include <QStringList>
#include <QTimer>

#include <functional>

class QDBusPendingCall;

class FingerMethod : public QuickMethod
{
    Q_OBJECT

public:
    explicit FingerMethod(QObject *parent = nullptr);
    /** fprintd's ten finger names, left little finger to right little finger. */
    static const QStringList &fingerNames();

    QString kind() const override { return QStringLiteral("finger"); }
    QString unavailable(const QString &user) const override;
    QString hardware() const override { return m_hardware; }
    void start(const QString &user) override;
    void stop() override;

    // ---- the reader
    struct Reader {
        bool present = false;
        QString name, scanType, ids;   // ids: "06cb:00f0" when found on USB
        int stages = 0;
        bool onChip = false;            // it compares prints itself (see matchesOnChip())
    };
    Reader reader() const { return m_reader; }
    /** Look for the reader again (fprintd starts on demand); then `done`. */
    void refresh(std::function<void()> done = {});
    /** The fingers fprintd has for this person (cached; refresh() reads them again). */
    QStringList enrolled(const QString &user) const { return m_enrolled.value(user); }
    void readEnrolled(const QString &user, std::function<void()> done = {});

    // ---- setting fingers up (Control Panel › Users, through fingerbroker.h)
    using Step = std::function<void(const QString &state, bool done)>;
    /** Touch after touch; `step` hears each one ("enroll-stage-passed", "enroll-completed", …). */
    void enroll(const QString &user, const QString &finger, Step step);
    void enrollStop();
    bool enrolling() const { return m_enrolling; }
    /** Remove one finger (or all, finger ""); `done(ok)`. */
    void remove(const QString &user, const QString &finger, std::function<void(bool)> done);

private:
    enum class Op { None, Verify, Enroll, Remove };
    QDBusPendingCall call(const QString &method, const QVariantList &args = {});
    void after(const QDBusPendingCall &c, std::function<void(bool ok, const QString &err)> then);
    void claim(const QString &user, std::function<void(bool ok, const QString &err)> then);
    void release();
    void verifyStart();
    void connectDevice(const QString &path);
    QString usbIds() const;

private slots:
    void verifyStatus(const QString &result, bool done);
    void enrollStatus(const QString &result, bool done);

private:
    Reader m_reader;
    QString m_device;               // object path of the default device
    QString m_hardware;
    QHash<QString, QStringList> m_enrolled;
    Op m_op = Op::None;
    bool m_claimed = false, m_enrolling = false;
    QString m_user;                 // who the device is claimed for
    quint64 m_generation = 0;       // bumps on every start/stop, so late replies are dropped
    Step m_step;
};
