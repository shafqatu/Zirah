#pragma once
// Control Panel › Web Apps (the canvas board "Web Apps"): Netflix, Teams,
// WhatsApp and the other listed sites, and sites made with Make App in
// Firefox, each with a switch. The work is zirah-site's (src/sites): this
// runs it, reads its JSON and shows its progress (Google's video module is
// downloaded the first time a protected app is turned on).
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>
#include <QVariantMap>

class QProcess;

class WebAppsStatus : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(WebApps)
    QML_SINGLETON
    // [{id, appId, name, category (watch|work|talk|own), caption, host, protectedVideo, own, on, letter, icon, needs[]}]
    Q_PROPERTY(QVariantList apps READ apps NOTIFY changed)
    // {available, known, installed}: Google's video module on this computer
    Q_PROPERTY(QVariantMap video READ video NOTIFY changed)
    // The app being turned on or off, and how far it is (-1: not measurable)
    Q_PROPERTY(QString busyId READ busyId NOTIFY changed)
    Q_PROPERTY(qreal progress READ progress NOTIFY changed)
    Q_PROPERTY(QString progressText READ progressText NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString errorId READ errorId NOTIFY changed)

public:
    explicit WebAppsStatus(QObject *parent = nullptr);
    QVariantList apps() const { return m_apps; }
    QVariantMap video() const { return m_video; }
    QString busyId() const { return m_busyId; }
    qreal progress() const { return m_progress; }
    QString progressText() const { return m_progressText; }
    QString error() const { return m_error; }
    QString errorId() const { return m_errorId; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void turnOn(const QString &id);
    Q_INVOKABLE void turnOff(const QString &id, bool signOut);
    Q_INVOKABLE void open(const QString &id);
    /** Ask Mozilla's update service whether this computer gets the video module (when not known yet). */
    Q_INVOKABLE void checkVideo();

signals:
    void changed();

private:
    void runSite(const QString &id, const QStringList &args);
    void line(const QByteArray &json);

    QVariantList m_apps;
    QVariantMap m_video;
    QString m_busyId, m_progressText, m_error, m_errorId;
    qreal m_progress = -1;
    QProcess *m_proc = nullptr;
    QByteArray m_out;
};
