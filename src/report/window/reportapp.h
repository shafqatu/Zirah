// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// zirah-report's window (../CONTRACT.md): which page it shows, of which week,
// and what its buttons do. The weeks themselves are Weekly's (../client).
#include "weeklyclient.h"

#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantMap>

#include <functional>

class ReportApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Report)
    QML_SINGLETON
    Q_CLASSINFO("D-Bus Interface", "org.zirah.WeeklyReport1")
    Q_PROPERTY(QString page READ page NOTIFY changed)              // report, look, quiet, weeks, how
    Q_PROPERTY(QString week READ week NOTIFY changed)
    Q_PROPERTY(QVariantMap report READ report NOTIFY changed)
    Q_PROPERTY(QVariantMap lookAt READ lookAt NOTIFY changed)
    Q_PROPERTY(bool answers READ answers NOTIFY changed)           // the professor's AI is on: he can be asked about it
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString said READ said NOTIFY changed)              // under a page: why something didn't work
    Q_PROPERTY(QString toast READ toast NOTIFY toastChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY toastChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY changed)       // Back has a page to go to (it never closes the window)
    Q_PROPERTY(QString wayBack READ wayBack NOTIFY changed)        // the diary's way back for the app looked at
    Q_PROPERTY(QString wayBackDay READ wayBackDay NOTIFY changed)
public:
    explicit ReportApp(QObject *parent);      // (no default: QML would make one of its own)
    static ReportApp *create(QQmlEngine *, QJSEngine *);
    /** [WEEK] [--look ID] | --weeks | --how, as on the command line. */
    void start(const QStringList &args);

    QString page() const { return m_page; }
    QString week() const { return m_week; }
    QVariantMap report() const { return m_report; }
    QVariantMap lookAt() const { return m_look; }
    bool answers() const { return m_answers; }
    bool busy() const { return m_busy; }
    QString said() const { return m_said; }
    QString toast() const { return m_toast; }
    bool canUndo() const { return bool(m_undo); }
    bool canGoBack() const
    {
        return m_page == QLatin1String("look") || m_page == QLatin1String("how")
            || (m_page == QLatin1String("report") && m_whole && m_report.value(QStringLiteral("quiet")).toBool())
            || (m_page == QLatin1String("weeks") && !m_report.isEmpty());
    }
    QString wayBack() const { return m_way; }
    QString wayBackDay() const { return m_wayDay; }

    Q_INVOKABLE void go(const QString &page);
    Q_INVOKABLE void open(const QString &key);
    Q_INVOKABLE void look(const QString &id);
    Q_INVOKABLE void back();
    Q_INVOKABLE void close();
    Q_INVOKABLE void fine(const QString &id, const QString &name, bool fine);
    Q_INVOKABLE void block(const QString &key, const QString &host, bool on);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void ask();
    Q_INVOKABLE void askDelete(const QString &key, const QString &title) { emit askedDelete(key, title); }
    Q_INVOKABLE void say(const QString &text) { tell(text, {}); }

public slots:
    // org.zirah.WeeklyReport1 on the session bus: a second start hands over what it wants
    Q_SCRIPTABLE void Show(const QStringList &args, const QString &token);

signals:
    void changed();
    void toastChanged();
    void askedDelete(const QString &key, const QString &title);
    void show();

private:
    void read();
    void askWhetherHeAnswers();
    void tell(const QString &text, std::function<void()> undo);

    QString m_page, m_week, m_id, m_said, m_toast, m_way, m_wayDay;
    QVariantMap m_report, m_look;
    bool m_busy = false, m_whole = false, m_answers = false;
    std::function<void()> m_undo;
    QTimer m_toastGoes;
};
