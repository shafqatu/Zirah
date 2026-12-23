#include "courier.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSocketNotifier>

#include <cerrno>
#include <cstring>
#include <unistd.h>

namespace zirah::widgetnet
{
namespace
{
constexpr int kRunning = 6;          // requests at once
constexpr int kQueued = 64;          // waiting, at most
constexpr qint64 kWaitMs = 60000;    // for the keys, or a free place
constexpr qint64 kRunMs = 60000;     // a request with its redirects, from its start to its whole reply

// No cookies kept or sent: a widget's requests don't carry a session
class NoCookies : public QNetworkCookieJar
{
public:
    using QNetworkCookieJar::QNetworkCookieJar;
    QList<QNetworkCookie> cookiesForUrl(const QUrl &) const override { return {}; }
    bool setCookiesFromUrl(const QList<QNetworkCookie> &, const QUrl &) override { return false; }
};

void wipe(QByteArray &b)
{
    if (!b.isEmpty() && !b.isDetached()) b.detach();
    if (!b.isEmpty()) {
        volatile char *p = b.data();
        for (qsizetype i = 0; i < b.size(); ++i) p[i] = 0;
    }
    b.clear();
}
}

Courier::Courier(const QStringList &online, const QStringList &keyHosts, int fd, int perMinuteWithKey, int perMinute, QObject *parent)
    : QObject(parent), m_online(online), m_keyHosts(keyHosts), m_perMinuteWithKey(perMinuteWithKey), m_perMinute(perMinute)
{
    m_clock.start();
    m_nam.setProxy(QNetworkProxy::NoProxy);
    m_nam.setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);
    m_nam.setCookieJar(new NoCookies(&m_nam));
    m_nam.setAutoDeleteReplies(false);
    m_nam.setStrictTransportSecurityEnabled(false);
    m_link = new Link(fd, MaxBody, this);
    connect(m_link, &Link::message, this, &Courier::request);
    // The widget is gone: so is its courier
    connect(m_link, &Link::closed, qApp, &QCoreApplication::quit, Qt::QueuedConnection);
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, [this] {
        const qint64 now = m_clock.elapsed();
        const QList<quint64> waiting = m_waiting;
        for (quint64 id : waiting)
            if (now - m_jobs.value(id).queuedAt > kWaitMs) {
                m_waiting.removeAll(id);
                fail(id, QStringLiteral("timeout"));
            }
        // A reply that drips in slowly ends too
        QList<quint64> late;
        for (auto it = m_jobs.cbegin(); it != m_jobs.cend(); ++it)
            if (it->startedAt >= 0 && now - it->startedAt > kRunMs) late << it.key();
        for (quint64 id : std::as_const(late)) fail(id, QStringLiteral("timeout"));
    });
}

void Courier::start()
{
    m_stdin = new QSocketNotifier(STDIN_FILENO, QSocketNotifier::Read, this);
    connect(m_stdin, &QSocketNotifier::activated, this, &Courier::fromHost);
    m_tick.start();
}

// ---- the host -----------------------------------------------------------------------------

void Courier::fromHost()
{
    char buf[16384];
    const ssize_t n = ::read(STDIN_FILENO, buf, sizeof buf);
    if (n < 0 && errno == EINTR) return;
    if (n <= 0) {
        m_stdin->setEnabled(false);
        QCoreApplication::quit();   // the host is gone
        return;
    }
    m_stdinBuffer.append(buf, n);
    std::memset(buf, 0, sizeof buf);
    qsizetype nl;
    while ((nl = m_stdinBuffer.indexOf('\n')) >= 0) {
        QByteArray line = m_stdinBuffer.left(nl);
        m_stdinBuffer.remove(0, nl + 1);
        hostLine(line);
        wipe(line);
    }
    if (m_stdinBuffer.size() > 65536) wipe(m_stdinBuffer);
}

void Courier::hostLine(const QByteArray &line)
{
    const QJsonObject o = QJsonDocument::fromJson(line).object();
    if (o.value(QLatin1StringView("t")).toString() != u"keys") return;
    QHash<QString, Key> before;
    before.swap(m_keys);
    for (const QJsonValue &v : o.value(QLatin1StringView("keys")).toArray()) {
        const QJsonObject e = v.toObject();
        Key k;
        k.spec.host = e.value(QLatin1StringView("host")).toString();
        if (!isKeyHost(k.spec.host) || !m_online.contains(k.spec.host) || m_keys.contains(k.spec.host) || m_keys.size() >= MaxKeys) continue;
        if (!howFromWord(e.value(QLatin1StringView("how")).toString(), &k.spec.how)) continue;
        k.spec.name = e.value(QLatin1StringView("name")).toString();
        // (what the host checked when the widget was added, checked again)
        const QString how = k.spec.how == KeySpec::Bearer ? QStringLiteral("Bearer") : k.spec.how == KeySpec::Query ? u'?' + k.spec.name : k.spec.name;
        KeySpec again;
        if (!parseKey(k.spec.host + u' ' + how, m_online, &again)) continue;
        k.key = e.value(QLatin1StringView("key")).toString().toLatin1();
        if (!k.key.isEmpty() && !isKey(k.key)) wipe(k.key);
        if (!k.key.isEmpty()) k.forms = keyForms(k.key);
        m_keys.insert(k.spec.host, k);
    }
    // A key changed or removed: its forms are masked still, for as long as
    // this courier runs (a site may send back a key it was given before).
    // The same key sent again (each placement and each put sends the line)
    // isn't an old one
    for (Key &k : before) {
        QList<QByteArray> now;
        for (const Key &n : std::as_const(m_keys)) now += n.forms;
        for (const QByteArray &f : std::as_const(k.forms)) {
            const QPair<QString, QByteArray> r{k.spec.host, f};
            if (!now.contains(f) && !m_retired.contains(r)) m_retired << r;
        }
        wipe(k.key);
        for (QByteArray &f : k.forms) wipe(f);
    }
    before.clear();
    // (at most kRetiredMax bytes of them: past that, the oldest go)
    constexpr qsizetype kRetiredMax = 256 * 1024;
    qsizetype kept = 0;
    for (qsizetype i = m_retired.size() - 1; i >= 0; --i) {
        kept += m_retired.at(i).second.size();
        if (kept > kRetiredMax) {
            for (qsizetype j = 0; j <= i; ++j) wipe(m_retired[j].second);
            m_retired.remove(0, i + 1);
            break;
        }
    }
    m_masker.clear();
    m_masker = Masker(allForms());
    for (Masker &m : m_notOf) m.clear();
    m_notOf.clear();
    m_keysKnown = true;
    pump();
}

void Courier::tellHost(const QJsonObject &line)
{
    const QByteArray out = QJsonDocument(line).toJson(QJsonDocument::Compact) + '\n';
    qsizetype done = 0;
    while (done < out.size()) {
        const ssize_t n = ::write(STDOUT_FILENO, out.constData() + done, size_t(out.size() - done));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return;
        done += n;
    }
}

const Courier::Key *Courier::keyFor(const QString &host) const
{
    const auto it = m_keys.constFind(host);
    return it == m_keys.constEnd() ? nullptr : &it.value();
}

QList<QByteArray> Courier::allForms() const
{
    QList<QByteArray> out;
    for (const auto &r : m_retired) out << r.second;
    for (const Key &k : m_keys) out += k.forms;
    std::sort(out.begin(), out.end(), [](const QByteArray &a, const QByteArray &b) { return a.size() > b.size(); });
    return out;
}

const Masker &Courier::notOf(const QString &host)
{
    auto it = m_notOf.find(host);
    if (it != m_notOf.end()) return it.value();
    QList<QByteArray> forms;
    for (const auto &r : std::as_const(m_retired))
        if (r.first != host) forms << r.second;
    for (const Key &k : std::as_const(m_keys))
        if (k.spec.host != host) forms += k.forms;
    // (a form both of this site and another's, e.g. the same key for two: not this site's to carry)
    QList<QByteArray> own;
    for (const auto &r : std::as_const(m_retired))
        if (r.first == host) own << r.second;
    if (const Key *k = keyFor(host)) own += k->forms;
    forms.removeIf([&own](const QByteArray &f) { return own.contains(f); });
    return m_notOf.insert(host, Masker(forms)).value();
}

bool Courier::allowNow(bool withKey)
{
    const qint64 now = m_clock.elapsed();
    for (QList<qint64> *list : {&m_sent, &m_sentWithKey})
        while (!list->isEmpty() && now - list->first() > 60000) list->removeFirst();
    if (m_sent.size() >= m_perMinute) return false;
    if (withKey && m_sentWithKey.size() >= m_perMinuteWithKey) return false;
    m_sent << now;
    if (withKey) m_sentWithKey << now;
    return true;
}

// ---- the widget's requests -----------------------------------------------------------------

void Courier::request(const QJsonObject &head, const QByteArray &body)
{
    const double rawId = head.value(QLatin1StringView("id")).toDouble(0);
    if (rawId < 1 || rawId > 9007199254740991.0 || rawId != double(quint64(rawId))) return;
    const quint64 id = quint64(rawId);
    if (head.value(QLatin1StringView("t")).toString() == u"cancel") {
        auto it = m_jobs.find(id);
        if (it == m_jobs.end()) return;
        if (it->reply) {
            it->reply->disconnect(this);
            it->reply->abort();
            it->reply->deleteLater();
            --m_running;
        }
        m_waiting.removeAll(id);
        m_jobs.erase(it);
        pump();
        return;
    }
    if (m_jobs.contains(id)) return;
    Job job;
    job.id = id;
    job.method = head.value(QLatin1StringView("method")).toString().toLatin1().toUpper();
    job.url = QUrl(head.value(QLatin1StringView("url")).toString(), QUrl::StrictMode);
    job.body = body;
    job.queuedAt = m_clock.elapsed();
    m_jobs.insert(id, job);
    if (!methodAllowed(job.method) || !urlAllowed(job.url, m_online) || (!body.isEmpty() && job.method != "POST"))
        return fail(id, QStringLiteral("refused"));
    if (m_jobs.size() > kQueued + kRunning) return fail(id, QStringLiteral("toomany"));
    // The widget's own headers, without Zirah's and without the key's own
    QByteArray keyHeaderName;
    if (const Key *k = keyFor(job.url.host())) {
        if (k->spec.how == KeySpec::Header) keyHeaderName = k->spec.name.toLatin1().toLower();
    }
    QList<Header> asked;
    const QJsonObject hs = head.value(QLatin1StringView("headers")).toObject();
    for (auto it = hs.begin(); it != hs.end(); ++it)
        if (it.value().isString()) asked << Header{it.key().toLatin1(), it.value().toString().toUtf8()};
    m_jobs[id].headers = cleanHeaders(asked, keyHeaderName);
    m_waiting << id;
    pump();
}

void Courier::pump()
{
    for (qsizetype i = 0; i < m_waiting.size() && m_running < kRunning;) {
        const quint64 id = m_waiting.at(i);
        auto it = m_jobs.find(id);
        if (it == m_jobs.end()) {
            m_waiting.removeAt(i);
            continue;
        }
        // A request to a key's site waits for the host to say what the keys are
        if (!m_keysKnown && m_keyHosts.contains(it->url.host())) {
            ++i;
            continue;
        }
        m_waiting.removeAt(i);
        go(*it);
    }
}

void Courier::go(Job &job)
{
    const quint64 id = job.id;
    const Key *k = keyFor(job.url.host());
    if (job.hops == 0) {
        if (k && k->key.isEmpty()) {
            tellHost({{QStringLiteral("t"), QStringLiteral("needs")}, {QStringLiteral("host"), k->spec.host}, {QStringLiteral("why"), QStringLiteral("missing")}});
            return fail(id, QStringLiteral("needskey"));
        }
        job.startedAt = m_clock.elapsed();
    } else if (k && k->key.isEmpty()) {
        return fail(id, QStringLiteral("needskey"));
    }
    // Each hop counts, a redirect to a key's site as a request with the key
    if (!allowNow(k != nullptr)) return fail(id, QStringLiteral("toomany"));
    QUrl target = job.url;
    QNetworkRequest r;
    job.withKey = k != nullptr;
    job.keyHost = k ? k->spec.host : QString();
    if (k) job.keyedHost = k->spec.host;
    if (k && k->spec.how == KeySpec::Query) target = withKeyInQuery(job.url, k->spec.name, k->key);
    r.setUrl(target);
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    r.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    r.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    r.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    r.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    r.setTransferTimeout(30000);
    for (const Header &h : std::as_const(job.headers)) r.setRawHeader(h.first, h.second);
    r.setRawHeader("User-Agent", "Zirah-Widgets/1");
    if (job.method == "POST" && !r.hasRawHeader("Content-Type")) r.setRawHeader("Content-Type", "text/plain;charset=UTF-8");
    if (k && k->spec.how != KeySpec::Query) {
        const Header kh = keyHeader(k->spec, k->key);
        r.setRawHeader(kh.first, kh.second);
    }
    QNetworkReply *reply = job.method == "GET" ? m_nam.get(r) : job.method == "HEAD" ? m_nam.head(r) : m_nam.post(r, job.body);
    job.reply = reply;
    job.data.clear();
    ++m_running;
    connect(reply, &QNetworkReply::readyRead, this, [this, id, reply] {
        auto it = m_jobs.find(id);
        if (it == m_jobs.end() || it->reply != reply) return;
        it->data += reply->readAll();
        if (it->data.size() > MaxReply) {
            reply->disconnect(this);
            reply->abort();
            reply->deleteLater();
            --m_running;
            it->reply = nullptr;
            fail(id, QStringLiteral("toolarge"));
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, id] { finished(id); });
}

void Courier::finished(quint64 id)
{
    auto it = m_jobs.find(id);
    if (it == m_jobs.end() || !it->reply) return;
    QNetworkReply *reply = it->reply;
    reply->disconnect(this);
    reply->deleteLater();
    it->reply = nullptr;
    --m_running;
    it->data += reply->readAll();
    if (it->data.size() > MaxReply) return fail(id, QStringLiteral("toolarge"));
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QNetworkReply::NetworkError error = reply->error();

    // A redirect: only to agreed hosts over https; the key only to its own site
    if ((status == 301 || status == 302 || status == 303 || status == 307 || status == 308) && reply->hasRawHeader("Location")) {
        const QUrl next = redirectTarget(it->url, reply->rawHeader("Location"));
        if (!next.isValid() || !urlAllowed(next, m_online) || ++it->hops > MaxRedirects) return fail(id, QStringLiteral("refused"));
        // A request that carried a key stays on its site: whatever the site
        // put in the address it sends us to stays there too
        if (!it->keyedHost.isEmpty() && next.host() != it->keyedHost) return fail(id, QStringLiteral("refused"));
        // and no other site's key goes there in the address
        // (a site's own key, of now or before, may stay in its own address)
        const QByteArray where = next.toEncoded();
        const Masker &others = notOf(next.host());
        if (others.found(where) || others.found(QUrl::fromPercentEncoding(where).toUtf8())) return fail(id, QStringLiteral("refused"));
        if ((status == 303 && it->method != "HEAD") || ((status == 301 || status == 302) && it->method == "POST")) {
            it->method = "GET";
            it->body.clear();
            it->headers.removeIf([](const Header &h) { return h.first.compare("Content-Type", Qt::CaseInsensitive) == 0; });
        }
        it->url = next;
        go(*it);
        return;
    }
    if (status == 0) {
        const QString word = error == QNetworkReply::SslHandshakeFailedError ? QStringLiteral("certificate")
                           : error == QNetworkReply::TimeoutError || error == QNetworkReply::OperationCanceledError ? QStringLiteral("timeout")
                           : QStringLiteral("failed");
        return fail(id, word);
    }
    if (it->withKey) {
        tellHost({{QStringLiteral("t"), QStringLiteral("used")}, {QStringLiteral("host"), it->keyHost}, {QStringLiteral("status"), status}});
        if (status == 401)
            tellHost({{QStringLiteral("t"), QStringLiteral("needs")}, {QStringLiteral("host"), it->keyHost}, {QStringLiteral("why"), QStringLiteral("refused")}});
        // (no Range is sent: a part of a reply is a way to cut a key in pieces)
        if (status == 206) return fail(id, QStringLiteral("refused"));
    }
    // The keys of now and every one before (a key changed or removed while
    // it was on its way is masked still); masked whole, then cut short
    QList<Header> headers;
    for (const auto &h : reply->rawHeaderPairs())
        if (replyHeaderKept(h.first) && headers.size() < 16) headers << Header{h.first, m_masker(h.second).left(1024)};
    const QString reason = QString::fromUtf8(m_masker(reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toByteArray()).left(200));
    const QByteArray body = m_masker(it->data);
    answer(id, status, reason, headers, body);
    wipe(it->data);
    m_jobs.erase(it);
    pump();
}

void Courier::answer(quint64 id, int status, const QString &reason, const QList<Header> &headers, const QByteArray &body, const QString &error)
{
    QJsonObject hs;
    for (const Header &h : headers) hs.insert(QString::fromLatin1(h.first), QString::fromUtf8(h.second));
    QJsonObject head{{QStringLiteral("id"), double(id)}, {QStringLiteral("status"), status}};
    if (!reason.isEmpty()) head.insert(QStringLiteral("reason"), reason);
    if (!hs.isEmpty()) head.insert(QStringLiteral("headers"), hs);
    if (!error.isEmpty()) head.insert(QStringLiteral("error"), error);
    m_link->send(head, body);
}

void Courier::fail(quint64 id, const QString &error)
{
    auto it = m_jobs.find(id);
    if (it == m_jobs.end()) return;
    if (it->reply) {
        it->reply->disconnect(this);
        it->reply->abort();
        it->reply->deleteLater();
        --m_running;
    }
    wipe(it->data);
    m_jobs.erase(it);
    m_waiting.removeAll(id);
    answer(id, 0, {}, {}, {}, error);
    pump();
}
}
