#pragma once
// Control Panel › Users: the people with an account on this computer. Adding,
// removing and making someone an administrator go through
// zirah-users-helper (root, through pkexec, after an administrator's
// password); your own picture needs no password; your own password changes
// through passwd, so the system checks the old one and the login keyring
// moves to the new one (PAM).
#include <QObject>
#include <QQmlEngine>
#include <QUrl>
#include <QVariantList>

class Accounts : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Accounts)
    QML_SINGLETON
    // [{name, fullName, initial, admin, me, loggedIn, picture}] with you first
    Q_PROPERTY(QVariantList people READ people NOTIFY changed)
    Q_PROPERTY(QVariantMap me READ me NOTIFY changed)
    Q_PROPERTY(QString autoLogin READ autoLogin NOTIFY changed)     // who logs in by itself ("" for nobody)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    explicit Accounts(QObject *parent = nullptr);
    QVariantList people() const { return m_people; }
    QVariantMap me() const;
    QString autoLogin() const { return m_autoLogin; }
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE QString suggestName(const QString &fullName) const;
    // "" if it can be used, else why not
    Q_INVOKABLE QString checkName(const QString &name) const;
    // {score 0-4, words}
    Q_INVOKABLE QVariantMap strength(const QString &password) const;
    Q_INVOKABLE int administrators() const;

    Q_INVOKABLE void add(const QString &fullName, const QString &name, bool admin, const QString &password);
    Q_INVOKABLE void remove(const QString &name, bool keepFiles);
    Q_INVOKABLE void setAdmin(const QString &name, bool on);
    Q_INVOKABLE void setPicture(const QString &path);
    Q_INVOKABLE void setAutoLogin(bool on);
    Q_INVOKABLE void changePassword(const QString &oldPassword, const QString &newPassword);
    Q_INVOKABLE void clearError();

signals:
    void changed();
    // what: add | remove | admin | picture | autologin | password
    void done(const QString &what, bool ok, const QString &message);

private:
    void helper(const QString &what, const QStringList &args, const QByteArray &input = {});

    QVariantList m_people;
    QString m_autoLogin, m_error;
    bool m_busy = false;
};
