#pragma once
// A folder's contents for Passwords' own Open and Save dialogs (Import… and
// Export…): folders first, then files, with the kinds being looked for
// (suffixes, e.g. "zirahpasswords", "csv") marked so the dialog can play
// down the others. From Notes' dialog (src/notes/dirmodel.*).
#include <QAbstractListModel>
#include <QQmlEngine>
#include <QVariantList>

class DirModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged)
    Q_PROPERTY(QString title READ title NOTIFY pathChanged)
    Q_PROPERTY(bool canGoUp READ canGoUp NOTIFY pathChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY showHiddenChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(QVariantList places READ places CONSTANT)
    Q_PROPERTY(QString error READ error NOTIFY pathChanged)
    Q_PROPERTY(QStringList suffixes READ suffixes WRITE setSuffixes NOTIFY suffixesChanged)

  public:
    enum Roles { NameRole = Qt::UserRole + 1, PathRole, IsDirRole, IsTextRole, SubRole };
    struct Entry
    {
        QString name, path, sub;
        bool isDir = false, isText = false;
    };

    explicit DirModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString path() const { return m_path; }
    void setPath(const QString &path);
    QString title() const;
    bool canGoUp() const;
    bool showHidden() const { return m_showHidden; }
    void setShowHidden(bool show);
    int count() const { return m_entries.size(); }
    QVariantList places() const;
    QString error() const { return m_error; }
    QStringList suffixes() const { return m_suffixes; }
    void setSuffixes(const QStringList &suffixes);

    Q_INVOKABLE void up();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE int indexOfName(const QString &name) const;
    Q_INVOKABLE QString nameAt(int row) const;
    Q_INVOKABLE QString pathAt(int row) const;
    Q_INVOKABLE bool isDirAt(int row) const;
    /** A file of the kinds asked for (or any file, when none were). */
    Q_INVOKABLE bool isTextAt(int row) const;
    /** Problems with a file name typed into Save As, or "" if it's fine. */
    Q_INVOKABLE QString checkName(const QString &name) const;
    Q_INVOKABLE bool exists(const QString &name) const;
    Q_INVOKABLE QString join(const QString &name) const;

  signals:
    void pathChanged();
    void showHiddenChanged();
    void countChanged();
    void suffixesChanged();

  private:
    QString m_path;
    QString m_error;
    bool m_showHidden = false;
    QStringList m_suffixes;
    QList<Entry> m_entries;
};
