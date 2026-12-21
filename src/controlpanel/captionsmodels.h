#pragma once
// Control Panel › Accessibility › Hearing: live captions' speech models
// (src/captions/models.json) and the captions settings the shell follows
// (~/.config/zirah/captions.json: which sound, which model). A model is
// downloaded by zirah-captions-fetch@ID.service, which the person at the
// computer may start without a password (60-zirah-captions.rules); its
// progress is the unit's status ("STATUS=37"). Removing one starts
// zirah-captions-remove@ID.service, which asks an administrator.
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class CaptionsModels : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // [{id, name, language ("en" or ""), bytes, mb, what, present, fetching, progress (0–100),
    //   waiting (the network is metered: the download waits), fits (memory: needGB <= RAM/2 + 1), error}]
    Q_PROPERTY(QVariantList models READ models NOTIFY changed)
    Q_PROPERTY(QString source READ source NOTIFY changed)     // output | mic
    Q_PROPERTY(QString chosen READ chosen NOTIFY changed)     // the model picked, or "" (the best one here)
    Q_PROPERTY(QString license READ license CONSTANT)

public:
    explicit CaptionsModels(QObject *parent = nullptr);

    QVariantList models() const;
    QString source() const { return m_source; }
    QString chosen() const { return m_chosen; }
    QString license() const { return m_license; }

    Q_INVOKABLE void fetch(const QString &id);
    Q_INVOKABLE void cancel(const QString &id);
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void setSource(const QString &source);
    Q_INVOKABLE void choose(const QString &id);
    Q_INVOKABLE void refresh();

signals:
    void changed();
    void message(const QString &text);

private:
    void readSettings();
    void writeSetting(const QString &key, const QString &value);
    void poll();

    QVariantList m_list;                 // from models.json
    QString m_source = QStringLiteral("output"), m_chosen, m_license;
    QSet<QString> m_fetching;
    QHash<QString, int> m_progress;
    QSet<QString> m_waiting;
    QHash<QString, QString> m_errors;
    QTimer m_poll;
};
