// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// What "Open it just this once"'s windows show and do (CONTRACT.md):
//   ask FILE|URL    the question: just this once, or normally
//   opening ID      "Opening…", until its own window is there; or why it couldn't
//   gone ID         what went with it, and the files it made
#include "store.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

class OnceWindow : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Once)
    QML_SINGLETON
    Q_PROPERTY(QString mode READ mode CONSTANT)
    Q_PROPERTY(bool shown READ shown NOTIFY changed)          // "Opening" waits a moment: most open before it's needed
    Q_PROPERTY(QVariantMap state READ state NOTIFY changed)   // the state file
    Q_PROPERTY(QVariantMap ask READ ask CONSTANT)             // name, icon, app, why, from, lines…
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    Q_PROPERTY(QVariantMap kept READ kept NOTIFY changed)     // name → where it was kept

public:
    explicit OnceWindow(QObject *parent = nullptr);
    static OnceWindow *create(QQmlEngine *, QJSEngine *);
    static void setStart(const QString &mode, const QString &what);

    QString mode() const { return s_mode; }
    bool shown() const { return m_shown; }
    QVariantMap state() const { return m_state; }
    QVariantMap ask() const { return m_ask; }
    QString problem() const { return m_problem; }
    QVariantMap kept() const { return m_kept; }

    /** "212 MB", "84 KB" */
    Q_INVOKABLE QString size(double bytes) const;
    /** "19:36" */
    Q_INVOKABLE QString time(double seconds) const;

    Q_INVOKABLE void openOnce();
    Q_INVOKABLE void openNormally();
    Q_INVOKABLE void keep(const QString &name);
    Q_INVOKABLE void showKept(const QString &name);
    Q_INVOKABLE void install();
    Q_INVOKABLE void stop();               // while it opens
    Q_INVOKABLE void done();               // the card was read
    Q_INVOKABLE void openSettings();

signals:
    void changed();
    void finished();

private:
    void read();
    void readAsk();
    static QString s_mode, s_what;
    void over();
    bool m_shown = false;
    bool m_over = false;                   // ending: the window closing isn't an answer any more
    QVariantMap m_state, m_ask, m_kept;
    QString m_problem;
    QFileSystemWatcher m_watch;
    QTimer m_soon;
    std::unique_ptr<zirah::once::Hold> m_hold;
};
