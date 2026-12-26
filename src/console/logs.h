#pragma once
// Console's log view: the system journal of this boot (journalctl, newest
// first), by topic and level, with what each message means. Live while open.
#include <QObject>
#include <QProcess>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>

namespace zirah { class RowsModel; }
class QAbstractItemModel;

class JournalView : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Logs)
    QML_SINGLETON
    Q_PROPERTY(QAbstractItemModel *rows READ rows CONSTANT)
    Q_PROPERTY(QString topic READ topic WRITE setTopic NOTIFY changed)      // problems, everything, security, login, hardware, updates
    Q_PROPERTY(QString level READ level WRITE setLevel NOTIFY changed)      // errors, warnings, all
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed)
    Q_PROPERTY(bool live READ live WRITE setLive NOTIFY changed)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(bool systemAccess READ systemAccess CONSTANT)
    Q_PROPERTY(int problemCount READ problemCount NOTIFY countsChanged)
    Q_PROPERTY(int shown READ shown NOTIFY shownChanged)

  public:
    explicit JournalView(QObject *parent = nullptr);
    ~JournalView() override;
    QAbstractItemModel *rows() const;
    QString topic() const { return m_topic; }
    void setTopic(const QString &t);
    QString level() const { return m_level; }
    void setLevel(const QString &l);
    QString search() const { return m_search; }
    void setSearch(const QString &s);
    bool live() const { return m_live; }
    void setLive(bool on);
    bool loading() const { return m_loading; }
    bool systemAccess() const { return m_systemAccess; }
    int problemCount() const { return m_problemCount; }
    int shown() const;

    Q_INVOKABLE void reload();
    /** Save what's shown as a text file in Documents; returns where, or "". */
    Q_INVOKABLE QString exportShown() const;
    /** Report This Line…: an error or a warning (its cursor), with its program's lines around
     *  it, in the report window, which shows it first and sends only on its own Send */
    Q_INVOKABLE void report(const QString &key) const;

    static QVariantMap parse(const QByteArray &jsonLine);

  signals:
    void changed();
    void loadingChanged();
    void countsChanged();
    void shownChanged();

  private:
    QStringList filterArgs() const;
    bool wanted(const QVariantMap &row) const;
    void refilter();
    void startFollowing();
    void stopFollowing();
    void countProblems();

    zirah::RowsModel *m_rows;
    QVariantList m_all;      // newest first
    QString m_topic = "problems", m_level = "warnings", m_search;
    bool m_live = true, m_loading = false, m_systemAccess = false;
    int m_problemCount = 0;
    QTimer m_countSoon;      // the next count of the boot's errors, while live
    bool m_counting = false;
    int m_generation = 0;
    QProcess *m_follow = nullptr;
    QByteArray m_followBuffer;
};
