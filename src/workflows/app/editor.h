#pragma once
// One workflow open in Zirah Workflows: its boxes, wires, notes and
// starters as QML sees them, every change saved as it's made (and allowed,
// since the person made it), undo, trying it with a file, and its runs.
// A workflow that isn't allowed (from someone else) is view only: no changes
// until it's allowed, or allowed without its Run a command boxes.
#include "flow.h"
#include "run.h"

#include <QObject>
#include <QProcess>
#include <QVariantList>
#include <QVariantMap>
#include <functional>
#include <QtQml/qqmlregistration.h>

class Editor : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Zirah Workflows opens workflows")
    Q_PROPERTY(bool valid READ valid NOTIFY changed)
    Q_PROPERTY(QString id READ id NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString hue READ hue NOTIFY changed)
    Q_PROPERTY(bool viewOnly READ viewOnly NOTIFY changed)
    Q_PROPERTY(QVariantMap origin READ origin NOTIFY changed)
    Q_PROPERTY(QVariantList nodes READ nodes NOTIFY changed)
    Q_PROPERTY(QVariantList wires READ wires NOTIFY changed)
    Q_PROPERTY(QVariantList notes READ notes NOTIFY changed)
    Q_PROPERTY(QVariantList starters READ starters NOTIFY changed)
    Q_PROPERTY(QString startLine READ startLine NOTIFY changed)
    Q_PROPERTY(QVariantList reach READ reach NOTIFY changed)
    Q_PROPERTY(bool hasCommands READ hasCommands NOTIFY changed)
    Q_PROPERTY(QStringList problems READ problems NOTIFY changed)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(QString selected READ selected WRITE setSelected NOTIFY selectionChanged)
    Q_PROPERTY(QVariantMap selection READ selection NOTIFY selectionChanged)
    Q_PROPERTY(QVariantList runs READ runs NOTIFY runsChanged)
    Q_PROPERTY(QVariantMap tryResult READ tryResult NOTIFY tryChanged)
    Q_PROPERTY(bool trying READ trying NOTIFY tryChanged)
    Q_PROPERTY(bool running READ running NOTIFY runsChanged)
    Q_PROPERTY(QString mode READ mode NOTIFY changed)                   // one | queue | restart: when it starts while it runs
    Q_PROPERTY(QVariantList questions READ questions NOTIFY changed)    // a shared one's questions, before it's allowed

  public:
    explicit Editor(QObject *parent = nullptr);
    bool open(const QString &id);
    void close();
    // Work that touches Zirah Jobs, one at a time off the window's thread
    static void inBackground(QObject *context, std::function<QString()> work, std::function<void(const QString &)> done);

    bool valid() const { return !m_flow.id.isEmpty(); }
    QString id() const { return m_flow.id; }
    QString name() const { return m_flow.name; }
    QString hue() const { return m_flow.hue; }
    bool viewOnly() const { return m_viewOnly; }
    QVariantMap origin() const;
    QVariantList nodes() const { return m_nodes; }
    QVariantList wires() const { return m_wires; }
    QVariantList notes() const;
    QVariantList starters() const;
    QString startLine() const;
    QVariantList reach() const;
    bool hasCommands() const;
    QStringList problems() const { return m_problems; }
    bool canUndo() const { return !m_undo.isEmpty(); }
    QString selected() const { return m_selected; }
    void setSelected(const QString &id);
    QVariantMap selection() const;
    QVariantList runs() const { return m_runs; }
    QVariantMap tryResult() const { return m_try; }
    bool trying() const { return m_tryProc != nullptr; }
    bool running() const { return m_runProc != nullptr; }
    QString mode() const { return m_flow.mode(); }
    QVariantList questions() const;

    // Boxes and wires
    Q_INVOKABLE QString addNode(const QString &action, double x, double y);
    Q_INVOKABLE void moveNode(const QString &id, double x, double y);
    Q_INVOKABLE void removeNode(const QString &id);
    // {ok, why, suggest, suggestTitle}
    Q_INVOKABLE QVariantMap connectWire(const QString &from, int out, const QString &to);
    Q_INVOKABLE QVariantMap checkWire(const QString &from, int out, const QString &to) const;
    Q_INVOKABLE void disconnectWire(const QString &from, int out, const QString &to);
    // A wire into a box that doesn't fit: put the suggested action in between
    Q_INVOKABLE QString insertBetween(const QString &from, int out, const QString &to, const QString &action);
    Q_INVOKABLE QString addAfter(const QString &from, int out, const QString &action, double x, double y);
    Q_INVOKABLE QVariantList actionsTaking(const QString &kind) const;
    Q_INVOKABLE QString kindOut(const QString &nodeId) const;
    Q_INVOKABLE void setSetting(const QString &nodeId, const QString &key, const QVariant &value);
    Q_INVOKABLE void tidy();
    Q_INVOKABLE void undo();

    // The workflow
    Q_INVOKABLE void setName(const QString &name);
    Q_INVOKABLE void setHue(const QString &hue);
    // Turn a starter on (with its settings) or off; "" or what's wrong
    Q_INVOKABLE QString setStarter(const QString &kind, bool on, const QVariantMap &set);
    Q_INVOKABLE QVariantMap checkWhen(const QString &words) const;   // {ok, understood, why}
    // Its web hook (0.9.7): {url, secret, example} once it has one, or {}
    Q_INVOKABLE QVariantMap hook() const;
    Q_INVOKABLE QString newHookSecret();   // a new secret: the old one stops working

    // Notes on the board
    Q_INVOKABLE QString addNote(double x, double y);
    Q_INVOKABLE void setNote(const QString &id, const QString &text);
    Q_INVOKABLE void moveNote(const QString &id, double x, double y);
    Q_INVOKABLE void removeNote(const QString &id);

    // Trying and running
    Q_INVOKABLE void tryWith(const QString &path);
    Q_INVOKABLE void clearTry();
    Q_INVOKABLE void runNow(const QStringList &files);
    Q_INVOKABLE void runAgain(const QString &runId);
    Q_INVOKABLE void refreshRuns();
    Q_INVOKABLE bool needsFilesToRun() const;   // no "Files to use": Run asks for files

    // A workflow from someone else
    Q_INVOKABLE QString allow();
    Q_INVOKABLE QString removeCommandsAndAllow();
    // With the answers to its questions (by index), and without its commands if asked
    Q_INVOKABLE QString allowWith(const QVariantMap &answers, bool withoutCommands);

    // Run settings: when it starts while it runs; a box's tries
    Q_INVOKABLE void setMode(const QString &mode);

    // Sharing (0.9.7): what goes, and sending it as a file, by Nearby Share or as text
    Q_INVOKABLE QVariantMap sharePreview() const;   // {questions: [text], hook, size}
    Q_INVOKABLE QString shareTo(const QString &how, const QString &folder = QString());   // file | nearby | text; "" or why not

  signals:
    void changed();
    void selectionChanged();
    void runsChanged();
    void tryChanged();
    void hookChanged();
    void message(const QString &text);

  private:
    bool edit(const std::function<bool(wf::Flow &)> &change, bool startersToo = false, bool timesChanged = false);
    void rebuild();
    void save(bool startersToo, bool timesChanged = false);
    void applyStartersLater(bool timesChanged);
    QVariantMap nodeMap(const wf::Node &n) const;
    static QString fileNameFor(const QString &name);

    wf::Flow m_flow;
    bool m_viewOnly = false;
    QVariantList m_nodes, m_wires, m_runs;
    QStringList m_problems;
    QList<wf::Flow> m_undo;
    QString m_selected;
    QVariantMap m_try;
    QProcess *m_tryProc = nullptr;
    QProcess *m_runProc = nullptr;
    QString m_tryDir;
};
