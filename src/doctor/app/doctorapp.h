// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Zirah Doctor's window (../CONTRACT.md): which page it shows, the way to
// other apps and Control Panel's pages, and the actions a finding offers
// ("go:", "app:", "cp:", "do:", core/findings.h). Each part's engine (Space,
// Speed, Safety…) names itself here, so a finding can ask it to act.
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QStringList>
#include <QTimer>

class DoctorApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Doctor)
    QML_SINGLETON
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Doctor1")
    Q_PROPERTY(QString page READ page NOTIFY pageChanged)
    // While a friend looks at this screen (Help between friends): no file names, only what they are
    Q_PROPERTY(bool namesHidden READ namesHidden WRITE setNamesHidden NOTIFY namesHiddenChanged)
    Q_PROPERTY(QString toast READ toast NOTIFY toastChanged)
    Q_PROPERTY(bool virusAddon READ virusAddon CONSTANT)      // Virus check's engine is added (pick P7)
public:
    explicit DoctorApp(QObject *parent);
    static DoctorApp *instance();
    static DoctorApp *create(QQmlEngine *, QJSEngine *) { return instance(); }
    /** --page PAGE | --check-up | --results, as on the command line. */
    void start(const QStringList &args);

    QString page() const { return m_page; }
    bool namesHidden() const { return m_hidden; }
    void setNamesHidden(bool on);
    QString toast() const { return m_toast; }
    bool virusAddon() const;

    /** A part's engine (area.h), by its key: "do:KEY:NAME" goes to its act(NAME). */
    void addArea(const QString &key, QObject *engine) { m_areas.insert(key, engine); }
    QObject *area(const QString &key) const { return m_areas.value(key); }

    Q_INVOKABLE void go(const QString &page);
    /** A finding's action: go:PAGE, app:ID ARGS…, cp:PAGE, do:AREA:NAME. */
    Q_INVOKABLE void run(const QString &action);
    Q_INVOKABLE void openApp(const QString &id, const QStringList &args = {});
    Q_INVOKABLE void openSettings(const QString &page);      // Control Panel › PAGE
    Q_INVOKABLE void openFolder(const QString &path);        // in Files
    Q_INVOKABLE void showInFiles(const QString &path);
    /** Help between friends: the friend sees this window, without file names. */
    Q_INVOKABLE void shareWithFriend();
    Q_INVOKABLE void say(const QString &text);
    Q_INVOKABLE QString size(qint64 bytes) const;
    /** "Today", "Yesterday", "2 Dec" */
    Q_INVOKABLE QString day(qint64 epoch) const;
    /** A path as the person knows it: ~ for home; or, with names hidden, only where it is ("a file in Pictures"). */
    Q_INVOKABLE QString where(const QString &path) const;
    Q_INVOKABLE QString nameOf(const QString &path) const;

public slots:
    // org.zirah.Doctor1 on the session bus: a second start hands over what it wants
    Q_SCRIPTABLE void Show(const QStringList &args, const QString &token);

signals:
    void pageChanged();
    void namesHiddenChanged();
    void toastChanged();
    void show();

private:
    QString m_page = QStringLiteral("checkup"), m_toast;
    bool m_hidden = false;
    QHash<QString, QPointer<QObject>> m_areas;
    QTimer m_toastGoes;
};
