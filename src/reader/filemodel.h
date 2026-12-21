#pragma once
// A folder's contents for Zirah Reader's own file chooser: folders first, then
// files, with the ones Zirah Reader opens marked (PDF, Markdown, pictures).
#include <QAbstractListModel>
#include <QQmlEngine>
#include <QVariantList>

class FileModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged)
    Q_PROPERTY(QString title READ title NOTIFY pathChanged)
    Q_PROPERTY(bool canGoUp READ canGoUp NOTIFY pathChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY showHiddenChanged)
    // "documents" (PDF, Markdown, pictures), "pdf", "insert" (PDF and pictures), "images", "save", "all"
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(QVariantList places READ places CONSTANT)
    Q_PROPERTY(QString error READ error NOTIFY pathChanged)

  public:
    enum Roles { NameRole = Qt::UserRole + 1, PathRole, IsDirRole, OpenableRole, SubRole, KindRole };
    struct Entry
    {
        QString name, path, sub, kind;
        bool isDir = false, openable = false;
    };

    explicit FileModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString path() const { return m_path; }
    void setPath(const QString &path);
    QString title() const;
    bool canGoUp() const;
    bool showHidden() const { return m_showHidden; }
    void setShowHidden(bool show);
    QString filter() const { return m_filter; }
    void setFilter(const QString &filter);
    int count() const { return int(m_entries.size()); }
    QVariantList places() const;
    QString error() const { return m_error; }

    Q_INVOKABLE void up();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE int indexOfName(const QString &name) const;
    Q_INVOKABLE QString nameAt(int row) const;
    Q_INVOKABLE QString pathAt(int row) const;
    Q_INVOKABLE bool isDirAt(int row) const;
    Q_INVOKABLE bool openableAt(int row) const;
    Q_INVOKABLE QString checkName(const QString &name) const;
    Q_INVOKABLE bool exists(const QString &name) const;
    Q_INVOKABLE QString join(const QString &name) const;

  signals:
    void pathChanged();
    void showHiddenChanged();
    void filterChanged();
    void countChanged();

  private:
    bool matches(const QString &kind) const;
    QString m_path;
    QString m_error;
    QString m_filter = QStringLiteral("documents");
    bool m_showHidden = false;
    QList<Entry> m_entries;
};
