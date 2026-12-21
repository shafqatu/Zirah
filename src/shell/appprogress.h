#pragma once
// Progress and counts that apps show on their dock icons, through the
// com.canonical.Unity.LauncherEntry signal many apps already send (Zirah
// Downloads does): Update("application://<id>.desktop", {progress,
// progress-visible, count, count-visible, urgent}). An app's entry goes when
// the app does.
#include <QHash>
#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <QDBusMessage>
class QDBusServiceWatcher;
class QQmlEngine;
class QJSEngine;

class AppProgress : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(AppProgress)
    QML_SINGLETON
    // app id → {progress (0–1), progressVisible, count, countVisible, urgent}
    Q_PROPERTY(QVariantMap entries READ entries NOTIFY changed)

  public:
    explicit AppProgress(QObject *parent = nullptr);
    static AppProgress *instance();
    static AppProgress *create(QQmlEngine *, QJSEngine *);
    QVariantMap entries() const { return m_entries; }

  signals:
    void changed();

  private slots:
    void onUpdate(const QString &uri, const QVariantMap &properties, const QDBusMessage &message);
    void onGone(const QString &service);

  private:
    QVariantMap m_entries;
    QHash<QString, QStringList> m_bySender;   // unique bus name → app ids it set
    QDBusServiceWatcher *m_watcher;
};
