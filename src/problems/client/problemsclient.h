// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Problem reports for Control Panel and Welcome (../CONTRACT.md): whether
// reports are on in this Zirah, the person's choice, the reports sent from
// this computer and what became of them, and the keeper's details for the
// privacy page. Reads the same files as zirah-problems and its agent, and sees
// at once when one of them changes them.
#include <QFileSystemWatcher>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <qqmlintegration.h>

class QQmlEngine;
class QJSEngine;

class ProblemsClient : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(ProblemReports)
    QML_SINGLETON
    // Off (no receiver in this Zirah): every part of reports stays hidden
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(QString host READ host CONSTANT)                 // "reports.zirah.org"
    Q_PROPERTY(QVariantMap blanks READ blanks CONSTANT)         // keeper, contact, host, country, transfers
    // ask | itself | never; since: when "by themselves" was chosen (as people read it); words: its version
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY changed)
    Q_PROPERTY(QString since READ since NOTIFY changed)
    Q_PROPERTY(int words READ words NOTIFY changed)
    Q_PROPERTY(int wordsNow READ wordsNow CONSTANT)
    // Newest first: [{id, appId, title, line, state, status, pill, sentBy, number, fixedIn}]
    Q_PROPERTY(QVariantList reports READ reports NOTIFY changed)
    Q_PROPERTY(int sentEver READ sentEver NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)

  public:
    static ProblemsClient *create(QQmlEngine *, QJSEngine *);

    bool available() const;
    QString host() const;
    QVariantMap blanks() const;
    QString mode() const;
    void setMode(const QString &mode);
    QString since() const;
    int words() const;
    int wordsNow() const;
    QVariantList reports() const { return m_reports; }
    int sentEver() const;
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }

    /** The report as it went, in zirah-problems */
    Q_INVOKABLE void see(const QString &id);
    /** A sent one: the receiver is asked to delete it; a waiting one is just deleted */
    Q_INVOKABLE void askDelete(const QString &id);
    /** zirah-problems --privacy | --how */
    Q_INVOKABLE void openPage(const QString &page);
    Q_INVOKABLE void refresh();

  signals:
    void changed();

  private:
    explicit ProblemsClient(QObject *parent = nullptr);   // QML makes one through create()
    void watch();
    QFileSystemWatcher m_watcher;
    QVariantList m_reports;
    bool m_busy = false;
    QString m_error;
};
