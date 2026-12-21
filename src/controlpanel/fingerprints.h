#pragma once
// Control Panel › Users' Fingerprints card and Hardware's reader (canvas
// boards "Fingerprints" and "Fingerprint rules"): the finger broker in the
// security service (src/securityd/fingerbroker.h, org.zirah.Security.Fingers1)
// does everything; this only shows it and passes the person's choices on.
// Adding and removing fingers and turning a place on ask the person's own
// password on the shell's card, never a finger; an administrator can remove
// someone's fingers but never add one for them.
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>
#include <QVariantMap>

class FingerprintsStatus : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Fingers)
    QML_SINGLETON
    // The broker's Status(): {on, admin, level, reader{present,name,ids,onChip,stages}, fingers[{finger,name,added}],
    // max, places{lock,login,admin,passwords}, now{place: why not, "" = works}, used, week[{day,finger,password,missed}], …}
    Q_PROPERTY(QVariantMap status READ status NOTIFY changed)
    Q_PROPERTY(bool service READ service NOTIFY changed)
    // Administrators: everyone [{user, fullName, admin, you, fingers, used}] and the last 30 days
    Q_PROPERTY(QVariantList people READ people NOTIFY changed)
    Q_PROPERTY(QVariantList log READ log NOTIFY changed)
    // Adding a finger: idle, asking (the password), touch, retry, done, failed
    Q_PROPERTY(QString enrollState READ enrollState NOTIFY enrollChanged)
    Q_PROPERTY(int enrollStage READ enrollStage NOTIFY enrollChanged)
    Q_PROPERTY(int enrollStages READ enrollStages NOTIFY enrollChanged)
    // Every touch so far: [{ok: bool, result}] (a too-quick touch shows and doesn't count)
    Q_PROPERTY(QVariantList touches READ touches NOTIFY enrollChanged)
    Q_PROPERTY(QString enrollFinger READ enrollFinger NOTIFY enrollChanged)
    // Hardware's "Test a finger": "", waiting, retry, matched, missed, and how long it took
    Q_PROPERTY(QString testState READ testState NOTIFY testChanged)
    Q_PROPERTY(double testSeconds READ testSeconds NOTIFY testChanged)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    // Pictures for the docs: ZIRAH_FINGERS_SAMPLE=file.json (made-up people) and
    // ZIRAH_FINGERS_SHEET=add|remove|removeall opens that part of the card
    Q_PROPERTY(QString sampleSheet READ sampleSheet CONSTANT)

  public:
    explicit FingerprintsStatus(QObject *parent = nullptr);
    QVariantMap status() const { return m_status; }
    bool service() const { return !m_status.isEmpty(); }
    QVariantList people() const { return m_people; }
    QVariantList log() const { return m_log; }
    QString enrollState() const { return m_enrollState; }
    int enrollStage() const { return m_stage; }
    int enrollStages() const { return m_stages; }
    QVariantList touches() const { return m_touches; }
    QString enrollFinger() const { return m_enrollFinger; }
    QString testState() const { return m_testState; }
    double testSeconds() const { return m_testSeconds; }
    QString error() const { return m_error; }
    bool busy() const { return m_busy; }
    QString sampleSheet() const { return qEnvironmentVariable("ZIRAH_FINGERS_SHEET"); }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void enroll(const QString &finger, const QString &name);
    Q_INVOKABLE void stopEnroll();
    Q_INVOKABLE void resetEnroll();
    Q_INVOKABLE void rename(const QString &finger, const QString &name);
    Q_INVOKABLE void remove(const QString &finger);     // "" = all
    Q_INVOKABLE void removeOf(const QString &user);
    Q_INVOKABLE void setPlace(const QString &place, bool on);
    Q_INVOKABLE void setComputer(bool on);
    /** "Type password…": the password on the shell's card (a different reader, after a restart). */
    Q_INVOKABLE void usePassword();
    Q_INVOKABLE void test();
    Q_INVOKABLE void stopTest();
    /** "Right index" for "right-index-finger". */
    Q_INVOKABLE static QString fingerLabel(const QString &finger);

  signals:
    void changed();
    void enrollChanged();
    void testChanged();
    void done(const QString &what, bool ok);

  private slots:
    void onChanged();
    void onEnroll(const QString &token, const QString &state, const QString &json);
    void onState(const QString &token, const QString &state, const QString &json);

  private:
    void call(const QString &method, const QVariantList &args, const QString &what, bool longWait = false);
    void setError(const QString &e);

    QVariantMap m_status;
    QVariantList m_people, m_log, m_touches;
    QString m_enrollToken, m_enrollState = QStringLiteral("idle"), m_enrollFinger;
    int m_stage = 0, m_stages = 0;
    QString m_testToken, m_testState;
    double m_testSeconds = 0;
    QString m_error;
    bool m_busy = false;
    bool m_sample = false;
};
