#pragma once
// Control Panel › Voice typing & reading (canvas "Voice typing & read
// aloud", board "Control Panel"): read aloud's voices for the person's
// languages (src/readaloud/voices.json), downloaded by
// zirah-read-fetch@ID.service, which the person at the computer may start
// without a password (60-zirah-read.rules), and removed by
// zirah-read-remove@ID.service, which asks an administrator; which voice
// each language reads with (~/.config/zirah/read-voices.json, as the
// shell's card picks); and the try-it strip's links to the shell (voice
// typing, a sample, "Read it back"). The listening models are live
// captions' (CaptionsModels).
#include <QHash>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class VoiceSettings : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(int cores READ cores CONSTANT)
    Q_PROPERTY(double memoryGB READ memoryGB CONSTANT)

  public:
    explicit VoiceSettings(QObject *parent = nullptr);
    int revision() const { return m_revision; }
    int cores() const;
    double memoryGB() const;

    /** One row per language (Zirah's codes, "en", "pt_BR"): {language, name, sample,
     *  voices: [{id, name, gender, region, mb, licence, present, fetching, progress,
     *  waiting, error}], chosen (a natural voice here, or "espeak:…"), robotic (its
     *  eSpeak NG voice, "" none), soon (a natural voice is on its way)} */
    Q_INVOKABLE QVariantList rows(const QStringList &languages) const;
    Q_INVOKABLE void fetch(const QString &id);
    Q_INVOKABLE void cancel(const QString &id);
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void choose(const QString &language, const QString &id);
    /** A sentence in that voice, played by the shell */
    Q_INVOKABLE void sample(const QString &id, const QString &language);
    /** The try-it strip: the shell's voice typing into it, and its words read back */
    Q_INVOKABLE void startVoiceTyping();
    Q_INVOKABLE void readBack(const QString &text);
    Q_INVOKABLE void refresh();

  signals:
    void changed();
    void message(const QString &text);

  private:
    void poll();
    void bump() { ++m_revision; emit changed(); }
    QVariantList m_voices;               // voices.json's "voices"
    QVariantMap m_espeak, m_samples;
    QStringList m_soon;
    QSet<QString> m_fetching, m_waiting;
    QHash<QString, int> m_progress;
    QHash<QString, QString> m_errors;
    QTimer m_poll;
    int m_revision = 0;
};
