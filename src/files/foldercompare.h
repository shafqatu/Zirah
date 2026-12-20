#pragma once
// Two folders beside each other (SideBySide.qml): what each file is next to the
// one by its name on the other side - only here, newer, older, the same.
//
// Files are told apart by their size and the time they were changed, which
// Files keeps when it copies; nothing in them is read, as the other side may be
// a server. Two folders by everything in them, looked through in the background
// (and not for ever: a folder that takes too long just isn't marked).
#include <QAbstractItemModel>
#include <QFutureWatcher>
#include <QHash>
#include <QPointer>
#include <QQmlEngine>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <functional>
#include "folder.h"

namespace compare
{
enum class Mark { None, Only, Newer, Older, Same, Different };

struct Entry {
    bool dir = false;
    qint64 size = 0, modified = 0;   // bytes; ms
};

/** Two files by one name, as the one here sees it */
Mark files(const Entry &here, const Entry &there);
/** Two folders by everything in them: Newer when only this one has anything new or newer, Different
 *  when both do. None if it wasn't finished: @stop said so, or it has more than @most things in it
 *  or took longer than @ms. */
Mark trees(const QString &here, const QString &there, const std::function<bool()> &stop, int ms = 4000, int most = 5000);
/** The same, as the other side sees it */
Mark turned(Mark mark);
/** "only", "newer", "older", "same", "different", or "" */
QString word(Mark mark);
}

/** Marks for two FolderModels, kept up to date as they change. */
class FolderCompare : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(FolderModel *left READ left WRITE setLeft NOTIFY foldersChanged)
    Q_PROPERTY(FolderModel *right READ right WRITE setRight NOTIFY foldersChanged)
    // name -> "only" | "newer" | "older" | "same" | "different"
    Q_PROPERTY(QVariantMap leftMarks READ leftMarks NOTIFY marksChanged)
    Q_PROPERTY(QVariantMap rightMarks READ rightMarks NOTIFY marksChanged)
    // While a copy runs, folders aren't looked through (the server has enough to do)
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY pausedChanged)
    Q_PROPERTY(bool looking READ looking NOTIFY lookingChanged)   // through folders, in the background

  public:
    explicit FolderCompare(QObject *parent = nullptr);
    ~FolderCompare() override;
    FolderModel *left() const { return m_side[0].model; }
    FolderModel *right() const { return m_side[1].model; }
    void setLeft(FolderModel *model) { setSide(0, model); }
    void setRight(FolderModel *model) { setSide(1, model); }
    QVariantMap leftMarks() const { return m_marks[0]; }
    QVariantMap rightMarks() const { return m_marks[1]; }
    bool paused() const { return m_paused; }
    void setPaused(bool paused);
    bool looking() const { return m_walk.isRunning(); }

  signals:
    void foldersChanged();
    void marksChanged();
    void pausedChanged();
    void lookingChanged();

  private:
    struct Side {
        QPointer<FolderModel> model;
        // What's in the folder, all of it: the model itself may show only what's searched for
        QString path;
        bool hidden = false;
        QHash<QString, compare::Entry> entries;
    };
    using Found = QPair<QString, compare::Mark>;
    void setSide(int which, FolderModel *model);
    void refresh();
    void show();
    void look();
    Side m_side[2];
    QVariantMap m_marks[2];
    QVariantMap m_before[2];                   // the last ones for these two folders
    QHash<QString, compare::Mark> m_folders;   // two folders by one name, as the left one sees it
    QString m_between;                         // the two folders these are from
    QFutureWatcher<Found> m_walk;
    QTimer m_soon;
    bool m_paused = false, m_again = false;
};
