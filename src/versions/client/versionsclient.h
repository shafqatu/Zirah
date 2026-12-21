#pragma once
// The apps' side of zirah-versiond (org.zirah.Versions on the system bus):
// Files' "Older versions" and Control Panel › Backup. From QML (module
// Zirah.Versions):
//
//   Versions.status                  {on, days, left, used, cap, files, versions, short, recent}, {} until known
//   Versions.refresh()               ask for it (the card, when it's opened)
//   Versions.home                    the home folder
//   Versions.setChoice({days: 7}, function (why) { … "" when done … })
//   Versions.deleteAll(function (why) { … })
//
// What makes the keeping weaker asks for the person's password, so those
// answers can take minutes (passwordwait.h).
//
// ZIRAH_VERSIONS_SAMPLE=<folder> (tests, pictures of the pages): no service;
// a file's versions are <folder>/<file's name>/<time in ms>, the status is
// <folder>/status.json.
#include <QJSValue>
#include <QJsonObject>
#include <QObject>
#include <QVariantMap>

#include <functional>

class QQmlEngine;

class VersionsClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString home READ home CONSTANT)                // the folders left alone are full paths
    Q_PROPERTY(bool asking READ asking NOTIFY statusChanged)   // a password is being asked for

  public:
    explicit VersionsClient(QObject *parent = nullptr);
    static VersionsClient *instance();

    QVariantMap status() const { return m_status; }
    bool asking() const { return m_asking > 0; }
    static QString home();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setChoice(const QVariantMap &choice, const QJSValue &callback = QJSValue());
    Q_INVOKABLE void deleteAll(const QJSValue &callback = QJSValue());

    /** A file's versions ({versions: [{id, time, size}], on, days, why}), or {} and why not. */
    void list(const QString &path, QObject *context, std::function<void(const QJsonObject &, const QString &)> answer);
    /** Keep the file as it is now; its version's number, 0 if it can't be kept. */
    void keep(const QString &path, QObject *context, std::function<void(qint64)> answer);
    void forgetFile(const QString &path, QObject *context, std::function<void(const QString &)> answer);

    /** A version's bytes: an open descriptor to close, or -1. Waits for the service; any thread. */
    static int open(const QString &path, qint64 id);

  signals:
    void statusChanged();
    /** Something was kept, or went: ask again for what's shown. */
    void changed();

  private slots:
    void onChanged(uint uid);

  private:
    void ask(const QString &method, const QVariantList &args, int timeout, QObject *context, std::function<void(const QVariant &, const QString &)> answer);
    QVariantMap m_status;
    int m_asking = 0;
};

/** The Versions singleton for QML (module Zirah.Versions). */
VersionsClient *registerVersions(QQmlEngine &engine);
