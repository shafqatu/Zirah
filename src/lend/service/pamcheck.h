#pragma once
// The owner's password, checked by PAM (/etc/pam.d/zirah-lend-check: the
// password only, no finger), with 5 tries, then a minute's wait that doubles.
#include <QByteArray>
#include <QHash>
#include <QString>

namespace lend
{
class PasswordCheck
{
public:
    enum class Result { Right, Wrong, Wait };
    // @password is wiped by the caller; @waitSeconds says how long, for Wait
    Result check(const QString &user, const QByteArray &password, qint64 now, qint64 *waitSeconds = nullptr);
    // (tests: the throttle alone)
    Result count(const QString &user, bool right, qint64 now, qint64 *waitSeconds = nullptr);
    bool waiting(const QString &user, qint64 now, qint64 *waitSeconds = nullptr) const;

private:
    struct Tries { int wrong = 0; qint64 until = 0; };
    QHash<QString, Tries> m_tries;
};
}
