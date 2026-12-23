#pragma once
// Zirah Workflows in the shell (0.9.7, src/workflows): the top bar's light
// and its panel (WorkflowLight.qml, WorkflowsPanel.qml), the workflows'
// keyboard shortcuts, their rows in Search, and the clipboard box.
//
// The agent (/usr/libexec/zirah-workflows-agent, org.zirah.WorkflowsAgent)
// keeps the list of allowed workflows and what runs; the shell believes it
// only once the name's owner runs that program (zirah_trust::runs and
// distrust, src/capture/trust.hpp). The agent in turn starts a run only for
// the kernel-protected shell (Run's "shortcut", "search" and "bar").
//
// Shortcuts: each allowed workflow's keys are registered on a Wayfire IPC
// connection of the bridge's own (without a command: Wayfire tells this
// connection when they're pressed), after checking them: Super, or Ctrl and
// Alt together, with a letter, digit, F-key or one of a few named keys; never
// the lock's (Super+L), the power key, Ctrl+Alt with F-keys, or any key the
// desktop already uses (shortcuts.h as the person has them, every binding in
// wayfire.ini). Keys turned down get one notification. Nothing runs while the
// screen is locked.
//
// The clipboard box (/org/zirah/Shell/WorkflowClipboard, Text and SetText):
// only for the runner (/usr/libexec/zirah-workflow-run, the very file, not
// traced or steered, under its own AppArmor profile and not its command
// child, run by this person), only while it runs an allowed workflow (the
// file's sha256 as allowed.json has it, so a shared one that arrived view
// only never qualifies) that has that box, never a try (--try), and never a
// secret copy (a password).
#include <QHash>
#include <QObject>
#include <QSet>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QDBusMessage;
class QJSEngine;
class QQmlEngine;
class WayfireIpc;

class WorkflowBridge : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(WorkflowRuns)
    QML_SINGLETON
    // What runs now and what ended in the last few seconds: {pid, flow, name,
    // hue, box, step, steps, item, items, state (running|done|failed), why, run}
    Q_PROPERTY(QVariantList runs READ runs NOTIFY runsChanged)
    Q_PROPERTY(int running READ running NOTIFY runsChanged)
    // Allowed workflows that can start from the bar or Search: {id, name, hue, search}
    Q_PROPERTY(QVariantList startable READ startable NOTIFY listChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)   // the last start that didn't happen, for a moment
public:
    static WorkflowBridge *instance();
    static WorkflowBridge *create(QQmlEngine *, QJSEngine *);
    ~WorkflowBridge() override;

    QVariantList runs() const { return m_runs; }
    int running() const;
    QVariantList startable() const { return m_startable; }
    QString problem() const { return m_problem; }

    Q_INVOKABLE void stop(const QString &flowId);
    Q_INVOKABLE void start(const QString &flowId, const QString &by);   // "bar" or "search"
    Q_INVOKABLE void openApp(const QString &flowId = QString());
    // Search: workflows with a Search starter whose name has these words
    Q_INVOKABLE QVariantList find(const QString &query, int most) const;

    // Keys as the app writes them ("Super+Alt+L") as Wayfire does
    // ("<super> <alt> KEY_L"), or "" when no workflow may have them (the
    // rules above, before the desktop's own are checked). For tests too.
    // Empty when refused; *reserved then says it was one of Zirah's own keys
    // (the lock, the text consoles), not keys that belong to apps
    static QString wayfireKeys(const QString &keys, bool *reserved = nullptr);
    // The same binding however its parts are ordered ("<alt> <super> KEY_L")
    static QString normalised(const QString &binding);

    // The clipboard box: "" when this call may use it, or why not (for the log)
    QString clipboardRefusal(const QDBusMessage &call, const QString &action) const;

signals:
    void runsChanged();
    void listChanged();
    void problemChanged();

private slots:
    void readList();
    void readRunning();

private:
    explicit WorkflowBridge(QObject *parent = nullptr);
    void registerKeys();
    void unregisterKeys();
    void pressed(qint64 bindingId);
    QSet<QString> desktopKeys() const;
    void tellRefused(const QString &flowId, const QString &name, const QString &keys, const QString &why);
    void setProblem(const QString &why);

    WayfireIpc *m_ipc = nullptr;
    QVariantList m_runs;
    QVariantList m_startable;
    QVariantList m_all;                    // List() as the agent gave it
    QHash<qint64, QString> m_bindings;     // binding id → workflow id
    quint64 m_round = 0;
    QSet<QString> m_told;                  // "id keys" already told about
    QString m_problem;
};
