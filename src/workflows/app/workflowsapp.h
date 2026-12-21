#pragma once
// Zirah Workflows for QML (singleton "Workflows"): the library with each
// workflow's small diagram and its runs this week, the actions' list, the
// open workflow (Editor), new workflows (blank, from a template, from a file,
// or drawn by the built-in AI from a sentence), and the design's steps for
// screenshots (--screenshot).
#include "editor.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QJSEngine>
#include <QQmlEngine>
#include <QtQml/qqmlregistration.h>

class WorkflowsApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Workflows)
    QML_SINGLETON
    Q_PROPERTY(QVariantList library READ library NOTIFY libraryChanged)
    Q_PROPERTY(QVariantMap week READ week NOTIFY libraryChanged)
    Q_PROPERTY(QVariantList catalog READ catalog CONSTANT)
    Q_PROPERTY(QVariantList templates READ templates CONSTANT)
    Q_PROPERTY(Editor *editor READ editor CONSTANT)
    Q_PROPERTY(QString view READ view WRITE setView NOTIFY viewChanged)          // library | editor
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY libraryChanged) // all | today | look | drop | files | folders | times
    Q_PROPERTY(QVariantMap demo READ demo CONSTANT)
    Q_PROPERTY(bool aiReady READ aiReady NOTIFY aiChanged)
    Q_PROPERTY(QString aiWhy READ aiWhy NOTIFY aiChanged)
    Q_PROPERTY(QVariantMap described READ described NOTIFY describedChanged)
    Q_PROPERTY(bool describing READ describing NOTIFY describedChanged)
    Q_PROPERTY(QStringList pendingFiles READ pendingFiles NOTIFY viewChanged)

  public:
    explicit WorkflowsApp(QObject *parent = nullptr);
    static WorkflowsApp *create(QQmlEngine *, QJSEngine *);
    static void setStart(const QVariantMap &start);   // from main(): --open, --new, a file, --screenshot
    void startWith(const QVariantMap &start);          // the same, handed over by a second start
    ~WorkflowsApp() override;
    static WorkflowsApp *windowApp();                  // the one the window shows (nullptr before it's made)
    static bool makeSamples();                         // the design's library (Alex's), for screenshots and tests

    QVariantList library() const;
    QVariantMap week() const { return m_week; }
    QVariantList catalog() const;
    QVariantList templates() const;
    Editor *editor() { return &m_editor; }
    QString view() const { return m_view; }
    void setView(const QString &v);
    QString filter() const { return m_filter; }
    void setFilter(const QString &f);
    QVariantMap demo() const { return m_demo; }
    bool aiReady() const;
    QString aiWhy() const;
    QVariantMap described() const { return m_described; }
    bool describing() const { return !m_askId.isEmpty(); }
    QStringList pendingFiles() const { return m_pendingFiles; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE bool open(const QString &id);
    Q_INVOKABLE QString newWorkflow(const QString &name);
    /** "~/Downloads" by its name in the person's language (flow.h) */
    Q_INVOKABLE QString localFolder(const QString &path) const { return wf::localFolder(path); }
    Q_INVOKABLE QString fromTemplate(const QString &templateId);
    Q_INVOKABLE QString importFile(const QString &path);
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE QVariantMap actionInfo(const QString &actionId) const;   // {title, group, fx, help, advanced}
    Q_INVOKABLE QString kindWords(const QString &kind, int count) const;
    Q_INVOKABLE QString fileKind(const QString &path) const;
    Q_INVOKABLE QString shortPath(const QString &path) const;
    Q_INVOKABLE QString folderPath(const QString &setting) const;
    Q_INVOKABLE QString sizeText(double bytes) const;
    Q_INVOKABLE QString urlToPath(const QUrl &url) const;
    Q_INVOKABLE void openFolderOf(const QString &path) const;            // "Show in Files"
    Q_INVOKABLE void clearPendingFiles();
    // Files or a folder, chosen in Zirah's own picker (the desktop portal's
    // Open, drawn as Files); `chosen` brings the paths back for `purpose`
    Q_INVOKABLE void choose(const QString &purpose, const QString &title, bool folder, bool multiple, const QString &startIn = QString());

    // Describe it: the built-in AI draws a workflow from a sentence
    Q_INVOKABLE void describe(const QString &text);
    Q_INVOKABLE void stopDescribing();
    Q_INVOKABLE QString useDescribed();   // makes it a workflow (allowed: you asked for it, and you'll look it over); its id

  signals:
    void libraryChanged();
    void viewChanged();
    void aiChanged();
    void describedChanged();
    void message(const QString &text);
    void chosen(const QString &purpose, const QStringList &paths);

  private slots:
    void onChosen(uint response, const QVariantMap &results);

  private:
    void loadLibrary();
    void makeDescribed(const QString &answer);

    Editor m_editor;
    QVariantList m_library;
    QVariantMap m_week;
    QString m_view = QStringLiteral("library"), m_filter = QStringLiteral("all");
    QVariantMap m_demo;
    QFileSystemWatcher m_watch;
    QTimer m_reload;
    QString m_askId, m_askText, m_asked;
    QVariantMap m_described;
    QStringList m_pendingFiles;
    QString m_choosing;
};
