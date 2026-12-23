#include "pamcheck.h"

#include <security/pam_appl.h>

#include <cstdlib>
#include <cstring>

namespace lend
{
namespace
{
struct Answer { const char *password; };

int converse(int n, const pam_message **msg, pam_response **resp, void *data)
{
    if (n <= 0 || n > PAM_MAX_NUM_MSG) return PAM_CONV_ERR;
    auto *out = static_cast<pam_response *>(std::calloc(size_t(n), sizeof(pam_response)));
    if (!out) return PAM_BUF_ERR;
    const auto *a = static_cast<const Answer *>(data);
    for (int i = 0; i < n; ++i) {
        // The password for the one hidden question; nothing else is asked
        if (msg[i]->msg_style == PAM_PROMPT_ECHO_OFF) {
            out[i].resp = strdup(a->password);
            if (!out[i].resp) {
                for (int j = 0; j < i; ++j)
                    if (out[j].resp) { explicit_bzero(out[j].resp, std::strlen(out[j].resp)); std::free(out[j].resp); }
                std::free(out);
                return PAM_BUF_ERR;
            }
        } else if (msg[i]->msg_style == PAM_PROMPT_ECHO_ON) {
            std::free(out);
            return PAM_CONV_ERR;
        }
    }
    *resp = out;
    return PAM_SUCCESS;
}
}

PasswordCheck::Result PasswordCheck::check(const QString &user, const QByteArray &password, qint64 now, qint64 *waitSeconds)
{
    if (waiting(user, now, waitSeconds)) return Result::Wait;
    bool right = false;
    if (!password.isEmpty() && !password.contains('\0') && password.size() <= 1024) {
        const QByteArray pw = password;   // (a copy with its own terminating zero)
        Answer a{pw.constData()};
        pam_conv conv{converse, &a};
        pam_handle_t *h = nullptr;
        const QByteArray name = user.toLocal8Bit();
        if (pam_start("zirah-lend-check", name.constData(), &conv, &h) == PAM_SUCCESS) {
            int r = pam_authenticate(h, PAM_SILENT | PAM_DISALLOW_NULL_AUTHTOK);
            if (r == PAM_SUCCESS) r = pam_acct_mgmt(h, PAM_SILENT);
            right = r == PAM_SUCCESS;
            pam_end(h, r);
        }
        explicit_bzero(const_cast<char *>(pw.constData()), size_t(pw.size()));
    }
    return count(user, right, now, waitSeconds);
}

PasswordCheck::Result PasswordCheck::count(const QString &user, bool right, qint64 now, qint64 *waitSeconds)
{
    Tries &t = m_tries[user];
    if (right) {
        t = Tries{};
        return Result::Right;
    }
    ++t.wrong;
    // Every fifth wrong one: a minute, then two, four… (at most a day)
    if (t.wrong % 5 == 0) {
        const int rounds = t.wrong / 5 - 1;
        const qint64 wait = rounds >= 10 ? 86400 : qMin<qint64>(86400, 60LL << rounds);
        t.until = now + wait;
        if (waitSeconds) *waitSeconds = wait;
    }
    return Result::Wrong;
}

bool PasswordCheck::waiting(const QString &user, qint64 now, qint64 *waitSeconds) const
{
    const auto it = m_tries.constFind(user);
    if (it == m_tries.constEnd() || it->until <= now) return false;
    if (waitSeconds) *waitSeconds = it->until - now;
    return true;
}
}
