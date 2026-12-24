#include "accountsignin.h"

#include "accountsfile.h"
#include "oauth.h"
#include "pimclient.h"
#include "secrets.h"
#include "signin.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>

#include <thread>

AccountSignIn::AccountSignIn(QObject *parent) : QObject(parent)
{
    m_pim = new PimClient(PimClient::Full, false, this);
}

AccountSignIn::~AccountSignIn()
{
    if (m_flow) m_flow->cancel();
}

QVariantMap AccountSignIn::provider(const QString &kind) const
{
    const bool configured = mail::oauthClient(kind).configured();
    return {{"configured", configured}, {"why", configured ? QString() : pim::notRegisteredWords(kind)}};
}

QString AccountSignIn::start(const QString &kind, const QString &email, const QStringList &parts, const QString &account)
{
    if (busy()) return tr("A sign-in is going on already.");
    if (kind != "google" && kind != "microsoft") return tr("Only Google and Microsoft sign in on their own page.");
    static const QRegularExpression address(QStringLiteral("^[^@\\s]+@[^@\\s]+\\.[^@\\s]+$"));
    if (!address.match(email.trimmed()).hasMatch()) return tr("Type your address first.");
    if (parts.isEmpty()) return tr("Tick at least one of Mail, Calendar and Contacts.");
    if (!mail::oauthClient(kind).configured()) return pim::notRegisteredWords(kind);
    m_kind = kind;
    m_email = email.trimmed();
    m_parts = parts;
    m_account = account;
    m_tokens.clear();
    m_signedInAs.clear();
    m_rounds.clear();
    const bool wantsMail = parts.contains("mail");
    QStringList pimParts;
    for (const QString &p : parts)
        if (p == "calendar" || p == "contacts") pimParts << p;
    if (kind == "microsoft" && wantsMail && !pimParts.isEmpty()) {
        // Outlook's mail and Graph: two tokens, two short sign-ins
        m_rounds << QStringList{"mail"} << pimParts;
    } else m_rounds << parts;
    m_round = 0;
    m_step = QStringLiteral("browser");
    emit changed();
    nextRound();
    return {};
}

void AccountSignIn::nextRound()
{
    const mail::OAuthClient client = pim::signInClient(m_kind, m_rounds.value(m_round));
    auto *flow = new mail::OAuthFlow(client, m_email, this);
    m_flow = flow;
    connect(flow, &mail::OAuthFlow::finished, this, [this, flow](const mail::Tokens &t) {
        flow->deleteLater();
        roundDone(t);
    });
    QString error;
    if (!flow->start(&error)) {
        flow->deleteLater();
        finish(false, error.isEmpty() ? tr("Firefox couldn’t be opened for signing in.") : error);
    }
}

void AccountSignIn::roundDone(const mail::Tokens &t)
{
    if (!t.error.isEmpty() || t.refresh.isEmpty()) {
        finish(false, t.error.isEmpty() ? tr("The provider gave no lasting sign-in, so nothing was kept.") : t.error);
        return;
    }
    m_tokens << t.refresh;
    if (m_rounds.value(m_round).contains("mail")) m_signedInAs = t.signedInAs;
    if (++m_round < m_rounds.size()) {
        emit changed();
        nextRound();
        return;
    }
    m_step = QStringLiteral("saving");
    emit changed();
    save();
}

void AccountSignIn::save()
{
    // The account: the one signed in to again, the one with this address, or a new one
    QString id = m_account;
    if (id.isEmpty()) {
        for (const QJsonValue &v : pim::readAccounts()) {
            const QJsonObject a = v.toObject();
            const QString k = a.value("kind").toString();
            if (a.value("email").toString().compare(m_email, Qt::CaseInsensitive) == 0 && (k == m_kind || k == "mail")) id = a.value("id").toString();
        }
    }
    if (id.isEmpty()) id = pim::newAccountId();
    m_account = id;
    const bool wantsMail = m_parts.contains("mail");
    const bool cal = m_parts.contains("calendar"), book = m_parts.contains("contacts");
    const QString mailToken = wantsMail ? m_tokens.value(0) : QString();
    const QString pimToken = (cal || book) ? m_tokens.value(m_tokens.size() - 1) : QString();

    // Mail signs in with the name Microsoft's page signed in, when it isn't the address (mail's net.h)
    const bool otherName = wantsMail && !m_signedInAs.isEmpty() && m_signedInAs.compare(m_email, Qt::CaseInsensitive) != 0;
    const QString signInName = otherName ? m_signedInAs : m_email;
    const QString alsoSay = otherName ? " " + tr("Microsoft's page signed in as %1, so that's the mailbox Mail reads.").arg(m_signedInAs) : QString();

    auto self = QPointer<AccountSignIn>(this);
    auto afterMail = [self, id, cal, book, pimToken, alsoSay](bool kept) {
        if (!self) return;
        if (!kept) {
            self->finish(false, tr("The keyring didn’t keep Mail’s sign-in (is it locked?), so the account wasn’t added."));
            return;
        }
        if (!cal && !book) {
            self->finish(true, tr("%1 is in Mail now.").arg(self->m_email) + alsoSay);
            return;
        }
        QJsonObject req{{"kind", self->m_kind}, {"email", self->m_email}, {"refreshToken", pimToken}, {"calendar", cal}, {"contacts", book}};
        self->m_pim->ask("addAccount", req, [self, alsoSay](const QJsonObject &r) {
            if (!self) return;
            if (r.contains("error")) self->finish(false, r.value("error").toString());
            else {
                if (!r.value("account").toString().isEmpty()) self->m_account = r.value("account").toString();
                self->finish(true, tr("%1 is added. Its calendars and contacts are coming in.").arg(self->m_email) + alsoSay);
            }
        });
    };
    if (!wantsMail) {
        afterMail(true);
        return;
    }
    // Mail's part: its token under Mail's own name, then its settings in the shared list
    const QString kind = m_kind, email = m_email;
    std::thread([self, id, kind, email, signInName, mailToken, cal, book, afterMail] {
        const bool ok = mail::SecretStore::instance().write(id, QStringLiteral("refresh_token"), mailToken.toUtf8());
        QMetaObject::invokeMethod(self, [self, ok, id, kind, email, signInName, cal, book, afterMail] {
            if (!self) return;
            if (!ok) { afterMail(false); return; }
            mail::Account m = mail::preset(kind, email);
            m.id = id;
            m.auth = QStringLiteral("oauth2");
            m.username = signInName;
            const bool saved = pim::changeAccounts([&](QJsonArray &list) {
                int at = -1;
                for (int i = 0; i < list.size(); ++i)
                    if (list[i].toObject().value("id").toString() == id) at = i;
                QJsonObject a = at >= 0 ? list[at].toObject() : QJsonObject{{"id", id}};
                a["kind"] = kind;
                a["email"] = email;
                QJsonObject part = m.toJson();
                const QJsonObject old = a.value("mail").toObject();
                if (!old.value("name").toString().isEmpty()) part["name"] = old.value("name");
                part["on"] = true;
                a["mail"] = part;
                if (at < 0) {
                    a["calendar"] = QJsonObject{{"on", cal}};
                    a["contacts"] = QJsonObject{{"on", book}};
                }
                a["label"] = pim::accountLabel(a);
                if (at >= 0) list[at] = a;
                else list << a;
                return true;
            });
            afterMail(saved);
        }, Qt::QueuedConnection);
    }).detach();
}

void AccountSignIn::cancel()
{
    if (m_flow) m_flow->cancel();   // its finished() comes with "cancelled" words
    else if (busy()) finish(false, {});
}

void AccountSignIn::finish(bool ok, const QString &words)
{
    m_step.clear();
    m_flow = nullptr;
    emit changed();
    emit finished(ok, words, m_account);
}
