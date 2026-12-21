#pragma once
// Workflows › in the right-click menu: Zirah Workflows' workflows
// (src/workflows) that start from "Right-click in Files" and take the
// selected files. The runner says which (zirah-workflow-run --list files
// FILE…); it's asked when the menu opens and never waited for. Choosing one
// hands the files to zirah-workflows, which runs it. Folders are never
// given to a workflow.
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QStringList>
#include <QVariantList>

class QProcess;

class FileWorkflows : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The runner's answer for the files asked about last, each field checked:
    // [{ id, name, hue, takes, fits }], at most 20. takes: "pictures", "pdf",
    // "text" or "files" (any file); fits: how many of the files it takes.
    // Empty while asking, and when the runner doesn't answer within a second.
    Q_PROPERTY(QVariantList list READ list NOTIFY listChanged)
    Q_PROPERTY(bool asking READ asking NOTIFY listChanged)
    // What every one of the files is, when a workflow that takes that kind
    // takes them all ("pictures", "pdf", "text"); otherwise ""
    Q_PROPERTY(QString kind READ kind NOTIFY listChanged)

  public:
    explicit FileWorkflows(QObject *parent = nullptr);

    QVariantList list() const { return m_list; }
    bool asking() const { return m_asking; }
    QString kind() const { return m_kind; }

    /** The files among these paths a workflow could take (regular files, not folders), or none
     *  when Zirah Workflows' runner isn't installed: then the menu has no Workflows ›. */
    Q_INVOKABLE QStringList filesFor(const QStringList &paths) const;
    /** Ask the runner which workflows take these files; listChanged when it answers (≤ 1 s). */
    Q_INVOKABLE void ask(const QStringList &files);
    /** Run a workflow the runner offered on these files; "" or why not. */
    Q_INVOKABLE QString run(const QString &id, const QStringList &files);
    /** Zirah Workflows with a new workflow for these files; "" or why not. */
    Q_INVOKABLE QString create(const QStringList &files);

  signals:
    void listChanged();

  private:
    void answer(quint64 serial, const QByteArray &out, int count);
    void settle(quint64 serial, const QVariantList &list, const QString &kind);
    QPointer<QProcess> m_ask;
    quint64 m_serial = 0;
    bool m_asking = false;
    QVariantList m_list;
    QString m_kind;
};
