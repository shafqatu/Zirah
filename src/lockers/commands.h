#pragma once
// Lockers › Terminal commands (the singleton "BoxCommands"): which Linux box
// answers when a command is typed in Zirah Terminal, the folders boxes have
// been in, and changing both. The rules and the files are boxanswers.h's; the
// lists of what each box has are read by zirah-box-commands (boxcmd.cpp).
#include "boxanswers.h"
#include "rowsmodel.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>

namespace lockers
{
class BoxCommands : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(BoxCommands)
    QML_SINGLETON
    /** The boxes looked through, by name: [{ name, system, letter, hue, count }] */
    Q_PROPERTY(QVariantList boxes READ boxes NOTIFY changed)
    Q_PROPERTY(int total READ total NOTIFY changed)         // commands that work in Terminal
    Q_PROPERTY(int chosen READ chosen NOTIFY changed)       // those a box was chosen for
    Q_PROPERTY(bool reading READ reading NOTIFY changed)
    /** The table: key (the command), what (a few words), note, who [{ box, text, has, on }] (Zirah's first) */
    Q_PROPERTY(zirah::RowsModel *rows READ rows CONSTANT)
    Q_PROPERTY(QString show READ show WRITE setShow NOTIFY showChanged)      // often, two, all
    Q_PROPERTY(QString find READ find WRITE setFind NOTIFY showChanged)
    /** The command in the picture at the top: { command, who } as in rows */
    Q_PROPERTY(QVariantMap example READ example NOTIFY changed)
    /** [{ path, shown, name, box, last, letter, hue, text }], the last used first */
    Q_PROPERTY(QVariantList folders READ folders NOTIFY changed)

  public:
    explicit BoxCommands(QObject *parent);
    static BoxCommands *instance();
    static BoxCommands *create(QQmlEngine *, QJSEngine *) { return instance(); }

    QVariantList boxes() const { return m_boxList; }
    int total() const { return m_total; }
    int chosen() const { return int(m_settings.commands.size()); }
    bool reading() const { return m_reading; }
    zirah::RowsModel *rows() const { return m_rows; }
    QString show() const { return m_show; }
    void setShow(const QString &show);
    QString find() const { return m_find; }
    void setFind(const QString &text);
    QVariantMap example() const { return m_example; }
    QVariantList folders() const { return m_folders; }

    /** Has the boxes looked at again (zirah-box-commands index); all without a name. */
    Q_INVOKABLE void refresh(const QString &box = {});
    /** Who answers one command: { command, zirah (Zirah has its own), only (it stays Zirah's),
     *  asks, ways [{ box, name, version, on, newer, newest }] } */
    Q_INVOKABLE QVariantMap one(const QString &command) const;
    /** `box` answers it from now on; "" is Zirah's own, or to be asked again. */
    Q_INVOKABLE void choose(const QString &command, const QString &box);
    Q_INVOKABLE void setFolderBox(const QString &path, const QString &box);
    Q_INVOKABLE void forgetFolder(const QString &path);
    /** For a box's page: { count, chosen [commands], folders [{ shown, name, now (a command) }],
     *  ai [claude, codex, kiro: the AI apps it has as commands] } */
    Q_INVOKABLE QVariantMap of(const QString &box) const;
    /** Something was just installed in `box`: the new command somebody else answers, or {}:
     *  { command, box, who (a box, "Zirah" or "" for asked), since (words) } */
    Q_INVOKABLE QVariantMap clash(const QString &box) const { return m_clashBox == box ? m_clash : QVariantMap(); }
    Q_INVOKABLE void settleClash(const QString &box);
    /** Called around an install (boxes.cpp). */
    void installing(const QString &box, const QString &package);
    void installed(const QString &box);

  signals:
    void changed();
    void showChanged();

  private:
    void read();
    void watch();
    void fillRows();
    void fillFolders();
    QVariantMap row(const QString &command) const;
    QString about(const QString &command) const;
    const answers::Box *box(const QString &name) const;
    void findClash();

    QList<answers::Box> m_boxes;          // the last used first: the order they answer in
    QList<int> m_byName;                  // the same, as the pages list them
    answers::Box m_zirah;
    answers::Settings m_settings;
    zirah::RowsModel *m_rows;
    QVariantList m_boxList, m_folders;
    QVariantMap m_example, m_clash;
    QString m_show = QStringLiteral("often"), m_find, m_clashBox, m_clashPackage;
    QStringList m_clashBefore;
    QFileSystemWatcher m_watcher;
    QTimer m_soon;
    int m_total = 0;
    bool m_reading = false, m_again = false, m_clashWaits = false;
};
}
