#include "mailapp.h"

#include "accountsfile.h"
#include "pimclient.h"
#include "certstore.h"
#include "oauth.h"
#include "askopener.h"
#include "once.h"
#include "opener.h"
#include "partimages.h"
#include "printservice.h"
#include "rowsmodel.h"
#include "textfold.h"
#include "secrets.h"
#include "sysfacts.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImageReader>
#include <QPainter>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMimeDatabase>
#include <QMutex>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>
#include <QtConcurrent>

#include <sys/stat.h>

using namespace mail;

namespace
{
const int kNewest = 200;                   // headers kept per folder
const qint64 kMaxAttachments = 25'000'000; // what most servers take
const QLocale kUk(QLocale::English, QLocale::UnitedKingdom);

bool privateDir(const QString &path)
{
    if (!QDir().mkpath(path)) return false;
    return ::chmod(QFile::encodeName(path).constData(), 0700) == 0;
}

bool writePrivate(const QString &path, const QByteArray &data)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(data);
    return f.commit();
}

QByteArray readFile(const QString &path, qint64 limit = 256 * 1024 * 1024)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.read(limit) : QByteArray();
}

QString folderHash(const QStringList &path)
{
    return QString::fromLatin1(QCryptographicHash::hash(path.join(QChar(0x1F)).toUtf8(), QCryptographicHash::Sha1).toHex().left(16));
}

QString whenShort(qint64 ms)
{
    if (ms <= 0) return {};
    const QDateTime t = QDateTime::fromMSecsSinceEpoch(ms).toLocalTime();
    const QDate today = QDate::currentDate();
    if (t.date() == today) return kUk.toString(t.time(), "HH:mm");
    if (t.date() == today.addDays(-1)) return MailApp::tr("Yesterday");
    if (t.date() > today.addDays(-7)) return kUk.toString(t.date(), "ddd");
    if (t.date().year() == today.year()) return kUk.toString(t.date(), "d MMM");
    return kUk.toString(t.date(), "d MMM yyyy");
}

QString whenLong(const QDateTime &when)
{
    if (!when.isValid()) return {};
    const QDateTime t = when.toLocalTime();
    const QDate today = QDate::currentDate();
    const QString time = kUk.toString(t.time(), "HH:mm");
    if (t.date() == today) return MailApp::tr("Today %1").arg(time);
    if (t.date() == today.addDays(-1)) return MailApp::tr("Yesterday %1").arg(time);
    return kUk.toString(t.date(), t.date().year() == today.year() ? "ddd d MMM" : "ddd d MMM yyyy") + ", " + time;
}

QString firstName(const QString &name)
{
    const QString n = name.trimmed();
    if (n.contains('@')) return n;
    return n.section(' ', 0, 0);
}

QString safeFileName(QString name)
{
    name.replace(QRegularExpression(QStringLiteral("[/\\\\\\x00-\\x1F]")), "_");
    while (name.startsWith('.')) name.remove(0, 1);
    name = name.trimmed();
    if (name.isEmpty()) name = MailApp::tr("Attachment");
    return name.left(180);
}

QString uniquePath(const QString &dir, const QString &name)
{
    const QFileInfo fi(name);
    const QString base = fi.completeBaseName(), suffix = fi.suffix().isEmpty() ? QString() : "." + fi.suffix();
    QString path = dir + "/" + name;
    for (int n = 2; QFileInfo::exists(path) && n < 1000; ++n) path = dir + "/" + base + QString(" (%1)").arg(n) + suffix;
    return path;
}

QStringList emailsOf(const QList<mime::Address> &list)
{
    QStringList out;
    for (const mime::Address &a : list) out << a.email.toLower();
    return out;
}
}

// ---- workers -------------------------------------------------------------------

struct MailApp::TokenCache
{
    QMutex mutex;
    QString access;
    qint64 expires = 0;
};

// What a job on an account's thread gets: copies, nothing of the window's.
struct MailApp::Worker
{
    mail::Account account;
    std::shared_ptr<net::Session> session;
    std::shared_ptr<TokenCache> tokens;
    std::shared_ptr<std::atomic_bool> cancel;

    QByteArray secret()
    {
        if (account.auth == "oauth2") {
            QMutexLocker lock(&tokens->mutex);
            if (!tokens->access.isEmpty() && tokens->expires > QDateTime::currentSecsSinceEpoch()) return tokens->access.toUtf8();
            const QString refresh = QString::fromUtf8(SecretStore::instance().read(account.id, "refresh_token"));
            const Tokens t = refreshTokens(oauthClient(account.provider), refresh);
            if (!t.error.isEmpty()) throw net::Error(t.error, t.signInAgain);
            if (!t.refresh.isEmpty() && t.refresh != refresh) SecretStore::instance().write(account.id, "refresh_token", t.refresh.toUtf8());
            tokens->access = t.access;
            tokens->expires = t.expiresAt;
            return t.access.toUtf8();
        }
        const QByteArray password = SecretStore::instance().read(account.id, "password");
        if (password.isEmpty())
            throw net::Error(MailApp::tr("Mail doesn't have the password for %1. Enter it in the account's settings.").arg(account.email), true);
        return password;
    }
    void ready() { session->setSecret(secret()); }
};

// ---- set-up --------------------------------------------------------------------

MailApp::MailApp(QObject *parent)
    : QObject(parent),
      m_rows(new zirah::RowsModel({"key", "account", "accountLabel", "folder", "uid", "from", "fromEmail", "to", "subject",
                                    "snippet", "when", "time", "unread", "flagged", "signed", "encrypted", "attachment",
                                    "msProtected", "draft"}, this))
{
    m_poll.setInterval(5 * 60 * 1000);
    connect(&m_poll, &QTimer::timeout, this, [this] {
        for (Account *a : m_accounts) sync(a, false);
    });
}

MailApp *MailApp::instance()
{
    static MailApp *app = new MailApp(qApp);
    return app;
}

MailApp *MailApp::create(QQmlEngine *, QJSEngine *)
{
    MailApp *app = instance();
    QJSEngine::setObjectOwnership(app, QJSEngine::CppOwnership);
    return app;
}

MailApp::~MailApp()
{
    const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (!runtime.isEmpty() && !demo()) QDir(runtime + "/zirah-mail").removeRecursively();
    for (Account *a : m_accounts) a->cancel->store(true);
    for (Account *a : m_accounts) {
        a->pool->clear();
        // A job stuck in a connection stops at its next timeout check
        if (a->pool->waitForDone(4000)) delete a->pool;
        delete a;
    }
    qDeleteAll(m_folders);
}

void MailApp::setOptions(const QStringList &args)
{
    for (int i = 0; i < args.size(); ++i) {
        const QString &a = args[i];
        const QString next = args.value(i + 1);
        if (a == "--demo" && !next.isEmpty()) { m_demoDir = QFileInfo(next).absoluteFilePath(); ++i; }
        else if (a == "--open" && !next.isEmpty()) { m_startup["open"] = next; ++i; }
        // The search box's "Search Mail for …" (mail is never in search's index)
        else if (a == "--search" && !next.isEmpty()) { m_startup["search"] = next; ++i; }
        else if (a == "--compose" && !next.isEmpty()) { m_startup["compose"] = next; ++i; }
        else if (a == "--add-account") {
            m_startup["addAccount"] = next.startsWith("-") ? QString() : next;
            if (!next.startsWith("-") && !next.isEmpty()) ++i;
        } else if (a == "--settings") m_startup["settings"] = true;
        else if (a == "--send" && !m_demoDir.isEmpty()) m_startup["send"] = true;   // demo only: send what --compose wrote
        else if (a.startsWith("mailto:", Qt::CaseInsensitive)) {
            m_startup["mailto"] = a;
            // Started for another app's message: only its New message shows (Main.qml)
            if (QUrlQuery(QUrl(a)).hasQueryItem("x-zirah-compose")) m_startup["fromApp"] = true;
        }
    }
}

void MailApp::start()
{
    if (m_started) return;
    m_started = true;
    net::init();
    // Attachments opened last time (decrypted copies among them) don't stay
    const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (!runtime.isEmpty()) QDir(runtime + "/zirah-mail").removeRecursively();
    if (demo()) {
        loadDemo();
    } else {
        for (const mail::Account &a : loadAccounts()) {
            addAccountState(a);
            loadCache(m_accounts.last());
        }
    }
    loadDrafts();
    rebuildBoxes();
    rebuildList();
    if (!demo()) {
        for (Account *a : m_accounts) sync(a, true);
        m_poll.start();
        // Accounts added, turned off or removed in Control Panel › Accounts come and go here too
        m_accountsWatch.addPath(QFileInfo(pim::accountsPath()).absolutePath());
        if (QFile::exists(pim::accountsPath())) m_accountsWatch.addPath(pim::accountsPath());
        auto *soon = new QTimer(this);
        soon->setSingleShot(true);
        soon->setInterval(400);
        connect(soon, &QTimer::timeout, this, &MailApp::reloadAccounts);
        connect(&m_accountsWatch, &QFileSystemWatcher::fileChanged, soon, qOverload<>(&QTimer::start));
        connect(&m_accountsWatch, &QFileSystemWatcher::directoryChanged, soon, qOverload<>(&QTimer::start));
    }
    applyStartup();
}

void MailApp::addAccountState(const mail::Account &acc)
{
    auto *a = new Account;
    a->account = acc;
    a->pool = new QThreadPool;
    a->pool->setMaxThreadCount(1);   // vmime connections are used one job at a time
    a->cancel = std::make_shared<std::atomic_bool>(false);
    a->tokens = std::make_shared<TokenCache>();
    a->session = std::make_shared<net::Session>(acc, a->cancel.get());
    m_accounts << a;
    emit accountsChanged();
}

MailApp::Account *MailApp::accountById(const QString &id) const
{
    for (Account *a : m_accounts)
        if (a->account.id == id) return a;
    return nullptr;
}

MailApp::Folder *MailApp::folderByKey(const QString &key) const { return m_folders.value(key); }

MailApp::Folder *MailApp::folderFor(const QString &messageKey, QString *uid) const
{
    const int hash = int(messageKey.lastIndexOf('#'));
    if (hash < 0) return nullptr;
    if (uid) *uid = messageKey.mid(hash + 1);
    return folderByKey(messageKey.left(hash));
}

MailApp::Folder *MailApp::folderOfUse(const QString &accountId, const QString &use) const
{
    if (Account *a = accountById(accountId))
        for (const QString &k : a->folders)
            if (Folder *f = folderByKey(k); f && f->use == use) return f;
    return nullptr;
}

void MailApp::runOn(Account *a, std::function<void(Worker &)> work)
{
    Worker w{a->account, a->session, a->tokens, a->cancel};
    a->pool->start([w, work]() mutable { work(w); });
}

void MailApp::gui(std::function<void()> fn) { QMetaObject::invokeMethod(this, std::move(fn), Qt::QueuedConnection); }

void MailApp::busyStep(int delta, const QString &status)
{
    const bool was = busy();
    m_busy = qMax(0, m_busy + delta);
    QString s = status;
    if (s.isEmpty() && !busy()) {
        for (Account *a : m_accounts)
            if (!a->problem.isEmpty()) { s = a->problem; break; }
        if (s.isEmpty() && !m_accounts.isEmpty() && !demo())
            s = tr("Checked at %1").arg(kUk.toString(QTime::currentTime(), "HH:mm"));
    }
    if (!s.isEmpty() || was != busy()) {
        if (!s.isEmpty()) m_status = s;
        emit statusChanged();
    }
}

void MailApp::setStatusFor(Account *a, const QString &problem, bool signIn)
{
    a->problem = problem;
    a->needsSignIn = signIn;
    rebuildBoxes();
    if (!problem.isEmpty()) emit toast(problem);
}

QString MailApp::secretsWhere() const { return SecretStore::instance().description(); }

void MailApp::setQuoteColour(const QString &c)
{
    if (c == m_quoteColour) return;
    m_quoteColour = c;
    emit quoteColourChanged();
    if (!m_currentRaw.isEmpty()) showCurrent();
}

QVariantList MailApp::accounts() const
{
    QVariantList out;
    for (Account *a : m_accounts)
        out << QVariantMap{{"id", a->account.id}, {"email", a->account.email}, {"name", a->account.name},
                           {"label", a->account.label()}, {"provider", a->account.provider}};
    return out;
}

// ---- cache ---------------------------------------------------------------------

QString MailApp::cacheDir(const QString &accountId) const
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/zirah/mail";
    privateDir(base);
    return base + "/" + accountId;
}

QString MailApp::bodyPath(const Folder *f, const QString &uid) const
{
    return cacheDir(f->account) + "/" + folderHash(f->path) + "/" + QString::number(f->uidValidity) + "-" + uid + ".eml";
}

void MailApp::storeBody(const Folder *f, const QString &uid, const QByteArray &raw)
{
    const QString path = bodyPath(f, uid);
    privateDir(QFileInfo(path).path());
    writePrivate(path, raw);   // encrypted mail stays encrypted here
}

QByteArray MailApp::cachedBody(const Folder *f, const QString &uid) const
{
    if (!f->demoBodies.isEmpty()) return f->demoBodies.value(uid);
    return readFile(bodyPath(f, uid));
}

void MailApp::saveCache(const Folder *f) const
{
    if (demo()) return;
    QJsonArray rows;
    for (const QVariantMap &r : f->rows) rows << QJsonObject::fromVariantMap(r);
    const QJsonObject o{{"path", QJsonArray::fromStringList(f->path)}, {"uidValidity", qint64(f->uidValidity)}, {"rows", rows}};
    const QString dir = cacheDir(f->account);
    privateDir(dir);
    writePrivate(dir + "/" + folderHash(f->path) + ".json", QJsonDocument(o).toJson(QJsonDocument::Compact));
}

void MailApp::loadCache(Account *a)
{
    const QString dir = cacheDir(a->account.id);
    const QJsonArray folders = QJsonDocument::fromJson(readFile(dir + "/folders.json")).array();
    for (const QJsonValue &v : folders) {
        const QJsonObject o = v.toObject();
        auto *f = new Folder;
        f->account = a->account.id;
        for (const QJsonValue &p : o.value("path").toArray()) f->path << p.toString();
        f->name = o.value("name").toString();
        f->use = o.value("use").toString();
        f->selectable = o.value("selectable").toBool(true);
        f->key = a->account.id + "|" + f->path.join('/');
        const QJsonObject h = QJsonDocument::fromJson(readFile(dir + "/" + folderHash(f->path) + ".json")).object();
        f->uidValidity = quint32(h.value("uidValidity").toInteger());
        for (const QJsonValue &r : h.value("rows").toArray()) {
            const QVariantMap row = r.toObject().toVariantMap();
            f->rows.insert(row.value("uid").toString(), row);
        }
        m_folders.insert(f->key, f);
        a->folders << f->key;
        if (f->use == "sent") learnFromSent(a->account.id, f->rows.values());
    }
    writtenBy(a->account.id);
}

// ---- is the sender new? --------------------------------------------------------

QString MailApp::writtenPath(const QString &accountId) const { return cacheDir(accountId) + "/written.json"; }

QSet<QString> &MailApp::writtenBy(const QString &accountId)
{
    const bool first = !m_written.contains(accountId);
    QSet<QString> &known = m_written[accountId];
    if (first && !demo())
        for (const QJsonValue &v : QJsonDocument::fromJson(readFile(writtenPath(accountId))).array()) known.insert(v.toString());
    return known;
}

void MailApp::noteWritten(const QString &accountId, const QStringList &emails)
{
    QSet<QString> &known = writtenBy(accountId);
    const qsizetype before = known.size();
    for (const QString &e : emails)
        if (e.contains('@')) known.insert(e.trimmed().toLower());
    if (known.size() == before || demo()) return;
    QStringList all(known.cbegin(), known.cend());
    all.sort();
    privateDir(cacheDir(accountId));
    writePrivate(writtenPath(accountId), QJsonDocument(QJsonArray::fromStringList(all)).toJson(QJsonDocument::Compact));
}

void MailApp::learnFromSent(const QString &accountId, const QList<QVariantMap> &rows)
{
    QStringList emails;
    for (const QVariantMap &r : rows) emails << emailsOf(mime::parseAddresses(r.value("to").toString()));
    noteWritten(accountId, emails);
}

bool MailApp::senderIsNew(const QString &email) const
{
    if (email.isEmpty()) return true;   // it doesn't say who it's from
    for (const Account *a : m_accounts)
        if (email == a->account.email.toLower() || email == a->account.username.toLower()) return false;
    for (const QSet<QString> &known : m_written)
        if (known.contains(email)) return false;
    return !m_inContacts.contains(email);
}

void MailApp::askAboutSender()
{
    m_sender = std::make_shared<SenderQuestion>();
    m_sender->email = m_currentEnvelope.from.email.trimmed().toLower();
    if (m_sender->email.isEmpty() || !senderIsNew(m_sender->email)) return;
    // Not written to as far as Mail knows: Contacts may know them (it answers
    // before anyone could click; "no" isn't kept, they may be added meanwhile)
    m_sender->answered = false;
    QPointer<MailApp> self(this);
    pim()->ask("complete", {{"text", m_sender->email.left(200)}, {"limit", 8}}, [self, q = m_sender](const QJsonObject &answer) {
        if (!self) return;
        for (const QJsonValue &v : answer.value("people").toArray())
            if (v.toObject().value("email").toString().trimmed().toLower() == q->email) self->m_inContacts.insert(q->email);
        settle(q);
    });
}

void MailApp::settle(const std::shared_ptr<SenderQuestion> &q)
{
    q->answered = true;
    const auto waiting = std::exchange(q->waiting, {});
    for (const auto &then : waiting) then();
}

void MailApp::withSender(std::function<void(bool)> then)
{
    const auto q = m_sender;
    if (!q) return then(true);
    const auto answer = [this, email = q->email, then = std::move(then)] { then(senderIsNew(email)); };
    if (q->answered) return answer();
    q->waiting << answer;
    // Calendar and Contacts' service isn't there, or is busy: judged by what was sent alone
    QTimer::singleShot(2000, this, [q] { settle(q); });
}

// ---- demo ----------------------------------------------------------------------

void MailApp::loadDemo()
{
    const QDir dir(m_demoDir);
    const QJsonObject cfg = QJsonDocument::fromJson(readFile(dir.filePath("demo.json"))).object();
    mail::Account acc;
    acc.id = "demo";
    acc.provider = "demo";
    acc.name = cfg.value("name").toString("Alex Example");
    acc.email = cfg.value("email").toString("alex@example.com");
    acc.username = acc.email;
    addAccountState(acc);
    Account *a = m_accounts.last();
    QStringList unread;
    for (const QJsonValue &v : cfg.value("unread").toArray()) unread << v.toString();
    auto add = [&](const QStringList &path, const QString &name, const QString &use, const QString &folderDir) {
        auto *f = new Folder;
        f->account = acc.id;
        f->path = path;
        f->name = name;
        f->use = use;
        f->synced = true;
        f->key = acc.id + "|" + path.join('/');
        if (!folderDir.isEmpty()) {
            for (const QFileInfo &fi : QDir(folderDir).entryInfoList({"*.eml"}, QDir::Files, QDir::Name)) {
                const QByteArray raw = readFile(fi.filePath(), 64 * 1024 * 1024);
                QVariantMap row = net::rowFromMessage(raw);
                const QString uid = fi.completeBaseName();
                row["uid"] = uid;
                row["unread"] = cfg.contains("unread") ? unread.contains(uid) : true;
                f->rows.insert(uid, row);
                f->demoBodies.insert(uid, raw);
            }
        }
        m_folders.insert(f->key, f);
        a->folders << f->key;
        if (use == "sent") learnFromSent(acc.id, f->rows.values());
    };
    add({"INBOX"}, tr("Inbox"), "inbox", m_demoDir);
    add({"Sent"}, tr("Sent"), "sent", dir.filePath("Sent"));
    add({"Trash"}, tr("Trash"), "trash", dir.filePath("Trash"));
}

// ---- sidebar and list ----------------------------------------------------------

void MailApp::rebuildBoxes()
{
    QVariantList boxes;
    int allUnread = 0;
    for (Account *a : m_accounts)
        if (Folder *inbox = folderOfUse(a->account.id, "inbox"))
            for (const QVariantMap &r : inbox->rows) allUnread += r.value("unread").toBool() ? 1 : 0;
    if (!m_accounts.isEmpty())
        boxes << QVariantMap{{"kind", "item"}, {"key", "all"}, {"label", tr("All inboxes")}, {"count", allUnread}, {"use", "inbox"}};
    if (!m_drafts.isEmpty())
        boxes << QVariantMap{{"kind", "item"}, {"key", "drafts"}, {"label", tr("Drafts on this computer")}, {"count", m_drafts.size()}, {"use", "drafts"}};
    for (Account *a : m_accounts) {
        boxes << QVariantMap{{"kind", "head"}, {"account", a->account.id},
                             {"label", a->account.label().toUpper() + " · " + a->account.email},
                             {"problem", a->problem}, {"signIn", a->needsSignIn}};
        for (const QString &key : a->folders) {
            const Folder *f = folderByKey(key);
            if (!f || !f->selectable) continue;
            int count = 0;
            if (f->use == "drafts") count = int(f->rows.size());
            else if (f->use != "sent" && f->use != "trash" && f->use != "all" && f->use != "junk")
                for (const QVariantMap &r : f->rows) count += r.value("unread").toBool() ? 1 : 0;
            boxes << QVariantMap{{"kind", "item"}, {"key", key}, {"label", f->name}, {"count", count}, {"use", f->use}};
        }
    }
    m_boxes = boxes;
    emit boxesChanged();
}

void MailApp::setBox(const QString &key)
{
    if (key == m_box) return;
    m_box = key;
    emit boxChanged();
    rebuildList();
    // A folder not checked yet this session: check it now
    if (Folder *f = folderByKey(key); f && !f->synced) {
        if (Account *a = accountById(f->account)) sync(a, false);
    }
}

QString MailApp::boxTitle() const
{
    if (m_box == "all") return m_accounts.size() > 1 ? tr("Inbox · All accounts") : tr("Inbox");
    if (m_box == "drafts") return tr("Drafts on this computer");
    if (const Folder *f = folderByKey(m_box)) {
        const Account *a = accountById(f->account);
        return a && m_accounts.size() > 1 ? f->name + " · " + a->account.label() : f->name;
    }
    return tr("Mail");
}

QAbstractItemModel *MailApp::messages() const { return m_rows; }
int MailApp::shown() const { return m_rows->count(); }

void MailApp::setSearch(const QString &s)
{
    if (s == m_search) return;
    m_search = s;
    emit searchChanged();
    rebuildList();
}

QVariantMap MailApp::displayRow(const QVariantMap &row, const Folder *f) const
{
    QVariantMap r = row;
    const Account *a = accountById(f->account);
    r["key"] = f->key + "#" + row.value("uid").toString();
    r["account"] = f->account;
    r["accountLabel"] = a ? a->account.label() : QString();
    r["folder"] = f->key;
    r["when"] = whenShort(row.value("time").toLongLong());
    r["draft"] = false;
    r["msProtected"] = row.value("protected");   // "protected" is a reserved word in QML
    if (r.value("from").toString().isEmpty()) r["from"] = tr("(no sender)");
    if (r.value("subject").toString().isEmpty()) r["subject"] = tr("(no subject)");
    return r;
}

void MailApp::rebuildList()
{
    // As search compares text (textfold.h): no capitals or accents, Arabic and
    // Urdu letter forms alike (ك ک, ي ی, ه ہ), vowel marks left out
    const QStringList words = zirah::fold(m_search.simplified()).split(' ', Qt::SkipEmptyParts);
    auto matches = [&](const QVariantMap &r) {
        if (words.isEmpty()) return true;
        const QString hay = zirah::fold(r.value("from").toString() + " " + r.value("fromEmail").toString() + " " + r.value("to").toString()
                                         + " " + r.value("subject").toString() + " " + r.value("snippet").toString());
        for (const QString &w : words)
            if (!hay.contains(w)) return false;
        return true;
    };
    QVariantList rows;
    if (m_box == "drafts") {
        for (const QVariantMap &d : m_drafts) {
            QVariantMap r;
            r["key"] = "draft#" + d.value("id").toString();
            r["draft"] = true;
            const QStringList to = d.value("to").toStringList();
            r["from"] = to.isEmpty() ? tr("(nobody yet)") : tr("To %1").arg(mime::parseAddresses(to.join(", ")).value(0).display());
            r["subject"] = d.value("subject").toString().isEmpty() ? tr("(no subject)") : d.value("subject");
            r["snippet"] = d.value("text").toString().simplified().left(160);
            r["time"] = d.value("saved").toLongLong();
            r["when"] = whenShort(d.value("saved").toLongLong());
            r["unread"] = false;
            if (matches(r)) rows << r;
        }
    } else {
        QList<const Folder *> folders;
        if (m_box == "all") {
            for (Account *a : m_accounts)
                if (const Folder *f = folderOfUse(a->account.id, "inbox")) folders << f;
        } else if (const Folder *f = folderByKey(m_box)) {
            folders << f;
        }
        for (const Folder *f : folders)
            for (const QVariantMap &r : f->rows)
                if (matches(r)) rows << displayRow(r, f);
    }
    std::sort(rows.begin(), rows.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("time").toLongLong() > b.toMap().value("time").toLongLong();
    });
    m_rows->setRows(rows);
    emit shownChanged();
}

// ---- checking for mail ---------------------------------------------------------

void MailApp::refresh()
{
    if (demo()) {
        emit toast(tr("The demo has no server to check."));
        return;
    }
    for (Account *a : m_accounts) sync(a, false);
}

void MailApp::sync(Account *a, bool everything)
{
    if (a->account.provider == "demo" || a->syncing) return;
    a->syncing = true;
    busyStep(1, tr("Checking for mail…"));
    struct Known { quint32 validity; QSet<QString> uids; bool synced; };
    QHash<QString, Known> known;
    for (const QString &key : a->folders)
        if (const Folder *f = folderByKey(key)) {
            QSet<QString> uids;
            for (auto it = f->rows.cbegin(); it != f->rows.cend(); ++it) uids.insert(it.key());
            known.insert(f->path.join(QChar(0x1F)), {f->uidValidity, uids, f->synced});
        }
    QStringList openPath;
    if (const Folder *f = folderByKey(m_box); f && f->account == a->account.id) openPath = f->path;
    const QString id = a->account.id;
    runOn(a, [this, id, known, everything, openPath](Worker &w) {
        try {
            w.ready();
            const QList<net::Folder> folders = w.session->folders();
            gui([this, id, folders] { applyFolders(id, folders); });
            for (const net::Folder &f : folders) {
                if (!f.selectable || w.cancel->load()) continue;
                const Known k = known.value(f.path.join(QChar(0x1F)), Known{0, {}, false});
                // The inbox every time; the folder being looked at; the rest
                // once at start (not All Mail, which repeats everything).
                const bool want = f.use == "inbox" || f.path == openPath
                                  || (everything && !k.synced && f.use != "all" && f.use != "important");
                if (!want) continue;
                const net::SyncResult r = w.session->sync(f.path, k.validity, k.uids, kNewest);
                gui([this, id, path = f.path, r] { applySync(id, path, r); });
            }
            gui([this, id] {
                Account *a = accountById(id);
                if (!a) return;
                a->syncing = false;
                a->checked = QDateTime::currentDateTime();
                if (!a->problem.isEmpty()) setStatusFor(a, {}, false);
                busyStep(-1);
                if (Folder *inbox = folderOfUse(id, "inbox")) prefetch(a, inbox);
            });
        } catch (const net::Error &e) {
            gui([this, id, message = e.message(), signIn = e.needsSignIn()] {
                Account *a = accountById(id);
                if (!a) return;
                a->syncing = false;
                setStatusFor(a, message, signIn);
                busyStep(-1);
            });
        }
    });
}

void MailApp::applyFolders(const QString &accountId, const QList<net::Folder> &folders)
{
    Account *a = accountById(accountId);
    if (!a) return;
    QStringList keys;
    QJsonArray cache;
    for (const net::Folder &nf : folders) {
        const QString key = accountId + "|" + nf.path.join('/');
        Folder *f = folderByKey(key);
        if (!f) {
            f = new Folder;
            f->key = key;
            f->account = accountId;
            f->path = nf.path;
            m_folders.insert(key, f);
        }
        f->name = nf.name;
        f->use = nf.use;
        f->selectable = nf.selectable;
        keys << key;
        cache << QJsonObject{{"path", QJsonArray::fromStringList(nf.path)}, {"name", nf.name}, {"use", nf.use}, {"selectable", nf.selectable}};
    }
    for (const QString &old : a->folders)
        if (!keys.contains(old) && old != m_box) delete m_folders.take(old);
    a->folders = keys;
    const QString dir = cacheDir(accountId);
    privateDir(dir);
    writePrivate(dir + "/folders.json", QJsonDocument(cache).toJson(QJsonDocument::Compact));
    rebuildBoxes();
}

void MailApp::applySync(const QString &accountId, const QStringList &path, const net::SyncResult &r)
{
    Folder *f = folderByKey(accountId + "|" + path.join('/'));
    if (!f) return;
    if (f->uidValidity != r.uidValidity) f->rows.clear();
    f->uidValidity = r.uidValidity;
    for (const QVariant &v : r.fresh) {
        QVariantMap row = v.toMap();
        const QString uid = row.value("uid").toString();
        // A body read before: its snippet (never for encrypted mail)
        if (!row.value("encrypted").toBool()) {
            const QByteArray body = readFile(bodyPath(f, uid), 8 * 1024 * 1024);
            if (!body.isEmpty()) row["snippet"] = net::rowFromMessage(body).value("snippet");
        }
        f->rows.insert(uid, row);
    }
    for (auto it = f->rows.begin(); it != f->rows.end();) {
        if (!r.flags.contains(it.key())) { it = f->rows.erase(it); continue; }
        const int fl = r.flags.value(it.key());
        it.value()["unread"] = !(fl & 1);
        it.value()["flagged"] = bool(fl & 2);
        ++it;
    }
    if (f->use == "sent") {
        QList<QVariantMap> rows;
        for (const QVariant &v : r.fresh) rows << v.toMap();
        learnFromSent(accountId, rows);
    }
    f->synced = true;
    saveCache(f);
    rebuildBoxes();
    if (m_box == f->key || (m_box == "all" && f->use == "inbox")) rebuildList();
}

void MailApp::prefetch(Account *a, Folder *f)
{
    // The newest small messages, so their first lines show and they open at once.
    // Fetched with PEEK: they stay unread.
    QList<QPair<qint64, QString>> wanted;
    for (const QVariantMap &r : f->rows)
        if (r.value("size").toLongLong() < 300000 && r.value("snippet").toString().isEmpty() && !r.value("encrypted").toBool()
            && !QFileInfo::exists(bodyPath(f, r.value("uid").toString())))
            wanted << qMakePair(r.value("time").toLongLong(), r.value("uid").toString());
    std::sort(wanted.begin(), wanted.end(), [](const auto &x, const auto &y) { return x.first > y.first; });
    QStringList uids;
    for (int i = 0; i < wanted.size() && i < 25; ++i) uids << wanted[i].second;
    if (uids.isEmpty()) return;
    const QString id = a->account.id, key = f->key;
    const QStringList path = f->path;
    runOn(a, [this, id, key, path, uids](Worker &w) {
        try {
            w.ready();
            for (const QString &uid : uids) {
                if (w.cancel->load()) return;
                const QByteArray raw = w.session->fetch(path, uid, true);
                const QVariantMap info = net::rowFromMessage(raw);
                gui([this, key, uid, raw, info] {
                    Folder *f = folderByKey(key);
                    if (!f || !f->rows.contains(uid)) return;
                    storeBody(f, uid, raw);
                    QVariantMap &row = f->rows[uid];
                    row["snippet"] = info.value("snippet");
                    row["attachment"] = info.value("attachment");
                    row["protected"] = info.value("protected");
                    saveCache(f);
                    if (m_box == key || (m_box == "all" && f->use == "inbox")) rebuildList();
                });
            }
        } catch (const net::Error &) {
            // First lines are a nicety; the next check tries again.
        }
    });
}

// ---- reading -------------------------------------------------------------------

void MailApp::open(const QString &key)
{
    if (key.startsWith("draft#")) {
        emit composeRequested(draftFor("draft", key.mid(6)));
        return;
    }
    QString uid;
    Folder *f = folderFor(key, &uid);
    if (!f || !f->rows.contains(uid)) return;
    const QVariantMap row = f->rows.value(uid);
    ++m_openSerial;
    m_remoteAllowed = false;
    m_plainPreferred = true;
    m_currentRaw.clear();
    m_currentAttachments.clear();
    m_current = QVariantMap{{"key", key}, {"loading", true}, {"subject", row.value("subject")}, {"fromName", row.value("from")}};
    emit currentChanged();
    if (row.value("unread").toBool()) setRead(key, true);
    const QByteArray raw = cachedBody(f, uid);
    if (!raw.isEmpty()) {
        present(key, raw);
        return;
    }
    Account *a = accountById(f->account);
    if (!a) return;
    const QStringList path = f->path;
    busyStep(1, tr("Getting the message…"));
    runOn(a, [this, key, path, uid](Worker &w) {
        try {
            w.ready();
            const QByteArray raw = w.session->fetch(path, uid);
            gui([this, key, uid, raw] {
                busyStep(-1);
                QString u;
                if (Folder *f = folderFor(key, &u)) storeBody(f, uid, raw);
                if (currentKey() == key) present(key, raw);
            });
        } catch (const net::Error &e) {
            gui([this, key, message = e.message()] {
                busyStep(-1);
                if (currentKey() != key) return;
                m_current["loading"] = false;
                m_current["error"] = message;
                emit currentChanged();
            });
        }
    });
}

void MailApp::closeMessage()
{
    ++m_openSerial;
    m_current.clear();
    m_currentRaw.clear();
    m_currentAttachments.clear();
    emit currentChanged();
}

namespace
{
struct Processed
{
    smime::Layers layers;
    mime::Envelope envelope;
    mime::Body body;
    mime::Protection protection;
};
}

void MailApp::present(const QString &key, const QByteArray &raw)
{
    const int serial = m_openSerial;
    QString uid;
    const Folder *f = folderFor(key, &uid);
    const QString from = f ? f->rows.value(uid).value("fromEmail").toString() : QString();
    auto *watcher = new QFutureWatcher<Processed>(this);
    connect(watcher, &QFutureWatcher<Processed>::finished, this, [this, watcher, serial, key, raw] {
        watcher->deleteLater();
        if (serial != m_openSerial) return;   // another message was opened meanwhile
        const Processed p = watcher->result();
        m_currentRaw = raw;
        m_currentLayers = p.layers;
        m_currentEnvelope = p.envelope;
        m_currentBody = p.body;
        m_currentProtection = p.protection;
        m_currentAttachments = p.body.attachments;
        askAboutSender();
        showCurrent();
        // What opening found out goes back to the list (not for encrypted mail:
        // its first lines must not be written to the cache in the clear)
        QString uid;
        if (Folder *f = folderFor(key, &uid); f && f->rows.contains(uid)) {
            QVariantMap &row = f->rows[uid];
            row["signed"] = p.layers.signedMsg;
            row["encrypted"] = p.layers.encrypted;
            row["protected"] = !p.protection.kind.isEmpty();
            if (!p.layers.encrypted) {
                const bool shielded = !p.protection.kind.isEmpty();
                row["attachment"] = !shielded && !p.body.attachments.isEmpty();
                row["snippet"] = shielded ? QString() : mime::snippetOf(p.body);
            }
            saveCache(f);
            if (Folder *shown = folderByKey(m_box); shown == f || m_box == "all") {
                const QVariantMap d = displayRow(row, f);
                const int i = m_rows->indexOf(d.value("key").toString());
                if (i >= 0) rebuildList();
            }
        }
    });
    watcher->setFuture(QtConcurrent::run([raw, from] {
        Processed p;
        p.envelope = mime::envelopeOf(raw);
        const QString sender = from.isEmpty() ? p.envelope.from.email : from;
        p.layers = smime::unwrap(raw, sender, CertStore(), true);
        if (!p.layers.content.isEmpty()) p.body = mime::parseBody(p.layers.content);
        p.protection = mime::protectionOf(p.body);
        return p;
    }));
}

namespace
{
QVariantMap banner(const smime::Layers &l, const mime::Envelope &env)
{
    QVariantMap b;
    const smime::Signature &s = l.sig;
    const QString who = s.signerName.isEmpty() ? env.from.display() : s.signerName;
    const QString until = s.validUntil.isValid() ? kUk.toString(s.validUntil.toLocalTime().date(), "d MMMM yyyy") : QString();
    const QString issuer = s.issuer.isEmpty() ? MailApp::tr("an unnamed authority") : s.issuer;
    if (l.encrypted && !l.decrypted) {
        b["kind"] = "warn";
        b["icon"] = "lock";
        b["title"] = MailApp::tr("Mail can't open this encrypted message");
        b["body"] = l.decryptProblem == "locked"
                        ? MailApp::tr("Your key has a passphrase, which Mail can't ask for yet.")
                        : MailApp::tr("It was encrypted for a certificate that isn't on this computer. If it's yours, add it in Control Panel › Certificates, then open the message again.");
        return b;
    }
    if (!s.present) {
        if (!l.decrypted) return {};
        b["kind"] = "ok";
        b["icon"] = "lock";
        b["title"] = MailApp::tr("Encrypted to you");
        b["body"] = MailApp::tr("Only you could read it on the way. It isn't signed, so Mail can't confirm who sent it.");
        return b;
    }
    const QString enc = l.decrypted ? " " + MailApp::tr("It was encrypted to you.") : QString();
    b["icon"] = s.state == "good" ? "seal" : "alert";
    b["kind"] = s.state == "good" ? "ok" : (s.state == "bad" ? "bad" : "warn");
    if (s.code == "ok") {
        b["title"] = l.decrypted ? MailApp::tr("Signed by %1 and encrypted to you").arg(who) : MailApp::tr("Signed by %1").arg(who);
        b["body"] = MailApp::tr("The certificate was issued by %1, which this computer trusts, and is valid until %2. Nobody changed the message on the way").arg(issuer, until)
                    + (l.decrypted ? MailApp::tr(", and only you could read it.") : ".");
    } else if (s.code == "expiredsince") {
        b["title"] = MailApp::tr("Signed by %1, but the certificate has expired").arg(who);
        b["body"] = MailApp::tr("The signature says it was made on %1, while the certificate was valid. It expired on %2, so Mail can't be fully sure who holds it now. Nobody changed the message on the way.")
                        .arg(kUk.toString(s.signedAt.toLocalTime().date(), "d MMMM yyyy"), until) + enc;
    } else if (s.code == "expired") {
        b["title"] = MailApp::tr("Signed with a certificate that has expired");
        b["body"] = MailApp::tr("The certificate of %1 expired on %2. Nobody changed the message on the way, but Mail can't confirm who sent it.").arg(who, until) + enc;
    } else if (s.code == "notyet") {
        b["title"] = MailApp::tr("Signed with a certificate that isn't valid yet");
        b["body"] = MailApp::tr("Check this computer's date and time. Nobody changed the message on the way, but Mail can't confirm who sent it.") + enc;
    } else if (s.code == "selfsigned") {
        b["title"] = MailApp::tr("Signed, but nobody vouches for %1").arg(who);
        b["body"] = MailApp::tr("%1 made this certificate themselves, so Mail can't confirm who sent it. Nobody changed the message on the way. Before trusting it, compare the certificate's fingerprint with %1 in person or by phone.").arg(firstName(who)) + enc;
    } else if (s.code == "purpose") {
        b["title"] = MailApp::tr("Signed with a certificate that isn't meant for email");
        b["body"] = MailApp::tr("Nobody changed the message on the way, but the certificate wasn't issued for signing mail, so Mail can't confirm who sent it.") + enc;
    } else if (s.code == "nocert") {
        b["title"] = MailApp::tr("Signed, but the certificate didn't come with it");
        b["body"] = MailApp::tr("Mail can't check this signature without the sender's certificate. Ask them to send a signed message with it included.") + enc;
    } else if (s.code == "untrusted") {
        b["title"] = MailApp::tr("Signed, but Mail can't confirm who %1 is").arg(who);
        b["body"] = MailApp::tr("The certificate was issued by %1, which this computer doesn't know. Nobody changed the message on the way. If you trust %1, add it in Control Panel › Certificates.").arg(issuer) + enc;
    } else if (s.code == "tampered") {
        b["title"] = MailApp::tr("The signature doesn't match the message");
        b["body"] = MailApp::tr("Someone may have changed this message on the way, or the signature is broken. Don't trust what it says without checking with the sender another way.");
    } else if (s.code == "distrusted") {
        b["title"] = MailApp::tr("Signed through an authority you turned off");
        b["body"] = MailApp::tr("The certificate comes from %1, which you turned off in Control Panel › Certificates, so Mail doesn't trust this signature.").arg(issuer) + enc;
    } else if (s.code == "mismatch") {
        b["title"] = MailApp::tr("The signature belongs to someone else");
        b["body"] = MailApp::tr("The message says it's from %1, but it was signed with the certificate of %2. Be careful: this is how pretending to be someone looks.")
                        .arg(env.from.email, s.certEmails.isEmpty() ? who : s.certEmails.join(", ")) + enc;
    }
    // The person's own choice to keep the certificate (for encrypting to them)
    const bool keepable = !s.certPem.isEmpty() && s.code != "tampered" && s.code != "mismatch" && s.code != "distrusted";
    b["canSave"] = keepable && !s.saved;
    b["saved"] = s.saved;
    b["signerFirst"] = firstName(who);
    QStringList details;
    details << MailApp::tr("Name: %1").arg(s.signerName);
    if (!s.certEmails.isEmpty()) details << MailApp::tr("Email: %1").arg(s.certEmails.join(", "));
    details << MailApp::tr("Issued by: %1").arg(issuer);
    if (s.validFrom.isValid()) details << MailApp::tr("Valid from: %1").arg(kUk.toString(s.validFrom.toLocalTime().date(), "d MMMM yyyy"));
    if (s.validUntil.isValid()) details << MailApp::tr("Valid until: %1").arg(until);
    if (s.signedAt.isValid()) details << MailApp::tr("Signed: %1").arg(kUk.toString(s.signedAt.toLocalTime(), "d MMMM yyyy, HH:mm"));
    if (!s.fingerprint.isEmpty()) {
        QStringList pairs;
        for (int i = 0; i < s.fingerprint.size(); i += 2) pairs << s.fingerprint.mid(i, 2).toUpper();
        details << MailApp::tr("SHA-256 fingerprint:") << pairs.mid(0, 16).join(':') << pairs.mid(16).join(':');
    }
    if (!s.detail.isEmpty()) details << MailApp::tr("Check: %1").arg(s.detail);
    if (l.decrypted && !l.decryptedWith.isEmpty()) details << MailApp::tr("Opened with your certificate “%1”.").arg(l.decryptedWith);
    b["details"] = details.join('\n');
    return b;
}
}

void MailApp::showCurrent()
{
    const QString key = currentKey();
    QString uid;
    const Folder *f = folderFor(key, &uid);
    const Account *a = f ? accountById(f->account) : nullptr;
    const mime::Envelope &env = m_currentEnvelope;
    QVariantMap c;
    c["key"] = key;
    c["loading"] = false;
    c["subject"] = env.subject.isEmpty() ? tr("(no subject)") : env.subject;
    c["fromName"] = env.from.display();
    c["fromEmail"] = env.from.email;

    // "Dana Lee <dana@example.com> · to you · Today 09:12 · Outlook"
    const QString me = a ? a->account.email.toLower() : QString();
    QStringList others;
    bool toMe = false;
    for (const mime::Address &t : env.to + env.cc) {
        if (t.email.toLower() == me) toMe = true;
        else others << t.display();
    }
    QString toLine;
    if (toMe && others.isEmpty()) toLine = tr("to you");
    else if (toMe) toLine = others.size() == 1 ? tr("to you and %1").arg(others.first()) : tr("to you and %1 others").arg(others.size());
    else if (!others.isEmpty()) toLine = others.size() == 1 ? tr("to %1").arg(others.first()) : tr("to %1 and %2 others").arg(others.first()).arg(others.size() - 1);
    QStringList meta{env.from.full()};
    if (!toLine.isEmpty()) meta << toLine;
    if (env.date.isValid()) meta << whenLong(env.date);
    if (a && m_accounts.size() > 1) meta << a->account.label();
    c["meta"] = meta.join(" · ");

    // The text: plain when there is plain, otherwise the HTML made safe
    const mime::Body &body = m_currentBody;
    const bool protectedMsg = !m_currentProtection.kind.isEmpty();
    const bool hasPlain = !body.plain.trimmed().isEmpty();
    const bool hasHtml = !body.html.trimmed().isEmpty();
    const bool usePlain = hasPlain && (m_plainPreferred || !hasHtml);
    QString html;
    int blocked = 0;
    QList<QByteArray> images;
    if (protectedMsg) {
        html.clear();
    } else if (usePlain) {
        html = mime::plainToHtml(body.plain, m_quoteColour);
    } else if (hasHtml) {
        auto inlineUrl = [&](const QString &src) -> QString {
            if (src.startsWith("cid:", Qt::CaseInsensitive)) {
                const QString id = QUrl::fromPercentEncoding(src.mid(4).toUtf8()).trimmed();
                for (const mime::Part &p : body.related + body.attachments)
                    if (!p.contentId.isEmpty() && p.contentId.compare(id, Qt::CaseInsensitive) == 0) {
                        images << p.data;
                        return QString("image://mailpart/SERIAL/%1").arg(images.size() - 1);
                    }
                return {};
            }
            // data:image/png;base64,....
            const int comma = int(src.indexOf(','));
            if (comma > 0 && src.left(comma).contains(";base64", Qt::CaseInsensitive)) {
                images << QByteArray::fromBase64(src.mid(comma + 1).toLatin1());
                return QString("image://mailpart/SERIAL/%1").arg(images.size() - 1);
            }
            return {};
        };
        const mime::Html h = mime::sanitizeHtml(body.html, m_remoteAllowed, inlineUrl);
        html = h.html;
        blocked = h.blocked;
    }
    const int serial = PartImages::instance()->set(images);
    html.replace("image://mailpart/SERIAL/", QString("image://mailpart/%1/").arg(serial));
    c["html"] = html;
    c["plain"] = usePlain;
    c["canSwitch"] = hasPlain && hasHtml && !protectedMsg;
    c["blocked"] = blocked;
    c["imagesLoaded"] = m_remoteAllowed;
    c["empty"] = !protectedMsg && html.isEmpty() && !(m_currentLayers.encrypted && !m_currentLayers.decrypted);

    QVariantList atts;
    if (!protectedMsg) {
        for (int i = 0; i < m_currentAttachments.size(); ++i) {
            const mime::Part &p = m_currentAttachments[i];
            const QString app = zirah::defaultAppForType(p.type);
            atts << QVariantMap{{"index", i}, {"name", p.name}, {"size", zirah::humanSize(p.data.size())},
                                {"opensWith", app.isEmpty() ? QString() : tr("opens in %1").arg(zirah::appName(app))}};
        }
    }
    c["attachments"] = atts;
    c["security"] = banner(m_currentLayers, env);

    // An invitation, update, cancellation or answer: the message's calendar part (iMIP)
    m_currentIcs.clear();
    if (!protectedMsg)
        for (const mime::Part &p : m_currentAttachments)
            if ((p.type == "text/calendar" || p.name.endsWith(".ics", Qt::CaseInsensitive)) && p.data.size() < 2 * 1024 * 1024
                && p.data.contains("METHOD:")) {
                m_currentIcs = p.data;
                break;
            }
    if (!m_currentIcs.isEmpty()) {
        if (m_inviteKey == key && !m_invite.isEmpty()) c["invitation"] = m_invite;
        else {
            c["invitation"] = QVariantMap{{"loading", true}};
            QTimer::singleShot(0, this, [this, key] { askInvitation(key); });
        }
    }

    if (protectedMsg) {
        const mime::Protection &p = m_currentProtection;
        QVariantMap pm;
        pm["kind"] = p.kind;
        pm["canOpen"] = p.linkIsMicrosoft && !p.link.isEmpty();
        const bool rights = p.kind == "rpmsg" && !p.link.contains("Encryption", Qt::CaseInsensitive);
        pm["body"] = rights ? tr("The sender's company locked this message with Microsoft Purview. Only Microsoft's own apps can open it, such as Outlook on the web. Your password stays with Microsoft; Mail never sees it.")
                     : p.linkIsMicrosoft || p.link.isEmpty()
                         ? tr("The sender's company locked this message with Microsoft Purview. Only Microsoft's own apps can open it, so Mail shows the link it came with instead. Your password stays with Microsoft; Mail never sees it.")
                         : tr("The sender's company locked this message with Microsoft Purview, but the link in it doesn't go to Microsoft, so Mail doesn't offer it. Ask the sender how to read it.");
        pm["button"] = rights ? tr("Open Outlook on the web in Firefox") : tr("Read it in Firefox");
        c["protection"] = pm;
    }

    // Replying: signed and encrypted when this was, and it can be
    bool canReplyAll = false;
    {
        QSet<QString> people;
        for (const mime::Address &t : env.to + env.cc)
            if (t.email.toLower() != me) people.insert(t.email.toLower());
        people.remove(env.from.email.toLower());
        canReplyAll = !people.isEmpty();
    }
    c["canReplyAll"] = canReplyAll;
    const QVariantMap id = a ? identityFor(a->account.id) : QVariantMap();
    c["replySecure"] = m_currentLayers.encrypted && m_currentLayers.decrypted && id.value("canSign").toBool()
                       && id.value("canEncrypt").toBool() && CertStore().hasPersonCert(env.from.email);
    m_current = c;
    emit currentChanged();
}

void MailApp::setRead(const QString &key, bool read)
{
    QString uid;
    Folder *f = folderFor(key, &uid);
    if (!f || !f->rows.contains(uid)) return;
    if (f->rows[uid].value("unread").toBool() == !read) return;
    f->rows[uid]["unread"] = !read;
    saveCache(f);
    rebuildBoxes();
    const int i = m_rows->indexOf(key);
    if (i >= 0) rebuildList();
    Account *a = accountById(f->account);
    if (!a || a->account.provider == "demo") return;
    const QStringList path = f->path;
    runOn(a, [this, path, uid, read](Worker &w) {
        try {
            w.ready();
            w.session->setFlags(path, {uid}, true, read);
        } catch (const net::Error &e) {
            gui([this, m = e.message()] { emit toast(m); });
        }
    });
}

bool MailApp::isRead(const QString &key) const
{
    QString uid;
    const Folder *f = folderFor(key, &uid);
    return f && !f->rows.value(uid).value("unread").toBool();
}

bool MailApp::inTrash(const QString &key) const
{
    QString uid;
    const Folder *f = folderFor(key, &uid);
    if (!f) return false;
    return f->use == "trash" || !folderOfUse(f->account, "trash");
}

void MailApp::remove(const QString &key)
{
    if (key.startsWith("draft#")) {
        discardDraft(key.mid(6));
        return;
    }
    QString uid;
    Folder *f = folderFor(key, &uid);
    if (!f || !f->rows.contains(uid)) return;
    Folder *trash = folderOfUse(f->account, "trash");
    const bool forGood = !trash || trash == f;
    const QVariantMap row = f->rows.take(uid);
    const QByteArray demoBody = f->demoBodies.take(uid);
    saveCache(f);
    if (currentKey() == key) closeMessage();
    rebuildBoxes();
    rebuildList();
    Account *a = accountById(f->account);
    if (!a) return;
    if (a->account.provider == "demo") {
        if (!forGood) {
            trash->rows.insert(uid, row);
            trash->demoBodies.insert(uid, demoBody);
        }
        emit toast(forGood ? tr("Deleted.") : tr("Moved to the Trash."));
        return;
    }
    const QStringList path = f->path, trashPath = trash ? trash->path : QStringList();
    runOn(a, [this, path, trashPath, uid, forGood](Worker &w) {
        try {
            w.ready();
            if (forGood) w.session->remove(path, {uid});
            else w.session->move(path, {uid}, trashPath);
            gui([this, forGood] { emit toast(forGood ? tr("Deleted.") : tr("Moved to the Trash.")); });
        } catch (const net::Error &e) {
            gui([this, m = e.message()] { emit toast(m); refresh(); });
        }
    });
}

void MailApp::loadImages()
{
    m_remoteAllowed = true;
    showCurrent();
}

void MailApp::showPlain(bool plain)
{
    m_plainPreferred = plain;
    showCurrent();
}

void MailApp::openAttachment(int index)
{
    if (index < 0 || index >= m_currentAttachments.size()) return;
    withSender([this, p = m_currentAttachments[index], from = m_currentEnvelope.from.full()](bool isNew) { openPart(p, from, isNew); });
}

void MailApp::openPart(const mime::Part &p, const QString &from, bool newSender)
{
    // A private folder in memory when there is one (decrypted files shouldn't linger on disk)
    QString base = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (base.isEmpty()) base = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/zirah";
    const QString dir = base + "/zirah-mail/" + QString::number(QRandomGenerator::system()->generate64(), 36);
    if (!privateDir(base + "/zirah-mail") || !privateDir(dir)) {
        emit toast(tr("Couldn't make a place to open “%1”.").arg(p.name));
        return;
    }
    const QString path = dir + "/" + safeFileName(p.name);
    if (!writePrivate(path, p.data)) {
        emit toast(tr("Couldn't open “%1”.").arg(p.name));
        return;
    }
    // Who sent it goes with the file: zirah-open may ask first
    zirah::once::markMail(path, from, newSender);
    // In its default app, started by zirah-open, which refuses programs (Mail's
    // profile lets it run that and nothing else)
    const QString problem = zirah::askOpener({QStringLiteral("file"), path});
    if (!problem.isEmpty()) emit toast(problem);
}

void MailApp::saveAttachment(int index)
{
    if (index < 0 || index >= m_currentAttachments.size()) return;
    withSender([this, p = m_currentAttachments[index], from = m_currentEnvelope.from.full()](bool isNew) { savePart(p, from, isNew); });
}

void MailApp::savePart(const mime::Part &p, const QString &from, bool newSender)
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (dir.isEmpty()) dir = QDir::homePath() + "/Downloads";
    QDir().mkpath(dir);
    const QString path = uniquePath(dir, safeFileName(p.name));
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(p.data) != p.data.size() || !f.commit()) {
        emit toast(tr("Couldn't save “%1” in Downloads.").arg(p.name));
        return;
    }
    zirah::once::markMail(path, from, newSender);   // (Files says so, and what opens it may ask)
    emit toast(tr("Saved in Downloads as “%1”.").arg(QFileInfo(path).fileName()));
}

void MailApp::openLink(const QString &url, bool inMessage)
{
    const QUrl u(url);
    if (u.scheme() == "mailto") {
        emit composeRequested(draftFor("mailto", url));
        return;
    }
    if (u.scheme() != "https" && u.scheme() != "http") return;
    const auto go = [this, url](bool newSender) {
        if (!openInBrowser(url, newSender)) emit toast(tr("No web browser could be started."));
    };
    if (inMessage) withSender(go);
    else go(false);
}

void MailApp::saveSignerCertificate()
{
    X509Ptr cert = CertStore::readPem(m_currentLayers.sig.certPem);
    if (!cert) return;
    QString error;
    if (CertStore().savePerson(cert.get(), &error).isEmpty()) {
        emit toast(error);
        return;
    }
    m_currentLayers.sig.saved = true;
    emit toast(tr("Saved %1's certificate. Replies to them can be encrypted now.").arg(firstName(m_currentLayers.sig.signerName)));
    showCurrent();
}

void MailApp::openProtected()
{
    if (!m_currentProtection.linkIsMicrosoft || m_currentProtection.link.isEmpty()) return;
    if (!openInBrowser(m_currentProtection.link)) emit toast(tr("No web browser could be started."));
}

// ---- writing -------------------------------------------------------------------

QVariantMap MailApp::identityFor(const QString &accountId) const
{
    const Account *a = accountById(accountId);
    if (!a) return {};
    const QString email = a->account.email;
    const CertStore store;
    const auto sign = store.yoursFor(email, "email-sign");
    const auto enc = store.yoursFor(email, "email-encrypt");
    QVariantMap out{{"canSign", bool(sign)}, {"canEncrypt", bool(enc)}, {"name", sign ? sign->name : (enc ? enc->name : QString())}};
    if (!sign || !enc) {
        QString problem = tr("There's no certificate for %1. To sign and encrypt, add one in Control Panel › Certificates.").arg(email);
        for (const CertStore::Identity &i : store.yours()) {
            if (!i.emails.contains(email.toLower())) continue;
            if (i.keyLocked) problem = tr("The key of your certificate “%1” has a passphrase, which Mail can't use yet.").arg(i.name);
            else if (!i.validNow()) problem = tr("Your certificate “%1” expired on %2.").arg(i.name, kUk.toString(i.notAfter.toLocalTime().date(), "d MMMM yyyy"));
            else if (!i.hasKey) problem = tr("Your certificate “%1” has no key on this computer.").arg(i.name);
            else continue;
            break;
        }
        if (sign && !enc) problem = tr("Your certificate “%1” is for signing only, so Mail can't encrypt.").arg(sign->name);
        out["problem"] = problem;
    }
    return out;
}

QVariantMap MailApp::recipientInfo(const QString &address) const
{
    const mime::Address a = mime::parseAddresses(address).value(0);
    QVariantMap out{{"email", a.email}, {"name", a.name}, {"display", a.display()}, {"full", a.full()}};
    const bool valid = mime::plausibleEmail(a.email);
    out["valid"] = valid;
    if (!valid) out["problem"] = tr("“%1” doesn't look like an email address.").arg(address.trimmed());
    else if (a.email.left(a.email.indexOf('@')).contains(QRegularExpression("[^\\x00-\\x7F]")))
        out["problem"] = tr("Mail can't send to addresses with letters like “é” before the @ yet.");
    bool self = false;
    for (const Account *acc : m_accounts) self = self || acc->account.email.compare(a.email, Qt::CaseInsensitive) == 0;
    out["self"] = self;
    const CertStore store;
    out["hasCert"] = self ? bool(store.yoursFor(a.email, "email-encrypt")) : store.hasPersonCert(a.email);
    return out;
}

QVariantMap MailApp::draftFor(const QString &mode, const QString &key) const
{
    if (mode == "draft") {
        QVariantMap d = m_drafts.value(key);
        d["mode"] = "draft";
        return d;
    }
    QVariantMap d;
    d["id"] = QString();
    d["mode"] = mode;
    QString accountId = m_accounts.isEmpty() ? QString() : m_accounts.first()->account.id;
    if (const Folder *f = folderByKey(m_box)) accountId = f->account;
    QStringList to, cc;
    QString subject, text;
    QVariantList attachments;
    if (mode == "mailto" && QUrlQuery(QUrl(key)).hasQueryItem("x-zirah-compose")) {
        // A message another app started: what it asked for, read from Mail's own folder
        QVariantMap fromApp = fromAppDraft(QUrlQuery(QUrl(key)).queryItemValue("x-zirah-compose"));
        if (!fromApp.isEmpty()) {
            fromApp["id"] = QString();
            fromApp["mode"] = mode;
            fromApp["account"] = accountId;
            const QVariantMap id = identityFor(accountId);
            fromApp["sign"] = id.value("canSign").toBool();
            fromApp["encrypt"] = false;   // the app's files go as the app made them unless the person asks
            return fromApp;
        }
    }
    if (mode == "mailto") {
        const QUrl u(key);
        for (const mime::Address &a : mime::parseAddresses(QUrl::fromPercentEncoding(u.path(QUrl::FullyEncoded).toUtf8()))) to << a.full();
        const QUrlQuery q(u);
        for (const auto &item : q.queryItems(QUrl::FullyDecoded)) {
            const QString k = item.first.toLower();
            if (k == "subject") subject = item.second;
            else if (k == "body") text = item.second;
            else if (k == "cc") for (const mime::Address &a : mime::parseAddresses(item.second)) cc << a.full();
            else if (k == "to") for (const mime::Address &a : mime::parseAddresses(item.second)) to << a.full();
        }
    } else if ((mode == "reply" || mode == "replyAll" || mode == "forward") && key == currentKey() && !m_currentRaw.isEmpty()) {
        QString uid;
        if (const Folder *f = folderFor(key, &uid)) accountId = f->account;
        const Account *a = accountById(accountId);
        const QString me = a ? a->account.email.toLower() : QString();
        const mime::Envelope &env = m_currentEnvelope;
        const QString original = m_currentBody.plain.isEmpty() ? mime::htmlToPlain(m_currentBody.html) : m_currentBody.plain;
        if (mode == "forward") {
            subject = mime::forwardSubject(env.subject);
            text = mime::forwardedHeader(env) + original;
            // The attachments go along: written to a private folder for the draft
            QString base = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
            if (base.isEmpty()) base = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/zirah";
            const QString dir = base + "/zirah-mail/fwd-" + QString::number(QRandomGenerator::system()->generate64(), 36);
            if (privateDir(base + "/zirah-mail") && privateDir(dir))
                for (const mime::Part &p : m_currentAttachments) {
                    const QString path = uniquePath(dir, safeFileName(p.name));
                    if (writePrivate(path, p.data)) attachments << fileInfo(path);
                }
        } else {
            subject = mime::replySubject(env.subject);
            text = mime::quoted(original, env);
            QList<mime::Address> first = env.replyTo.isEmpty() ? QList<mime::Address>{env.from} : env.replyTo;
            QStringList seen{me};
            auto addTo = [&](QStringList &list, const mime::Address &x) {
                if (x.email.isEmpty() || seen.contains(x.email.toLower())) return;
                seen << x.email.toLower();
                list << x.full();
            };
            for (const mime::Address &x : first) addTo(to, x);
            if (to.isEmpty() && env.from.email.toLower() == me) for (const mime::Address &x : env.to) addTo(to, x);   // replying to one's own message
            if (mode == "replyAll") {
                for (const mime::Address &x : env.to) addTo(to, x);
                for (const mime::Address &x : env.cc) addTo(cc, x);
            }
            d["inReplyTo"] = env.messageId;
            d["references"] = (env.references + " " + env.messageId).simplified();
        }
    }
    d["account"] = accountId;
    d["to"] = to;
    d["cc"] = cc;
    d["subject"] = subject;
    d["text"] = text;
    d["attachments"] = attachments;
    const QVariantMap id = identityFor(accountId);
    d["sign"] = id.value("canSign").toBool();
    d["encrypt"] = id.value("canEncrypt").toBool();
    return d;
}

QVariantMap MailApp::fileInfo(const QString &path) const
{
    const QFileInfo fi(path);
    return {{"path", fi.absoluteFilePath()}, {"name", fi.fileName()}, {"size", fi.size()}, {"sizeText", zirah::humanSize(fi.size())},
            {"exists", fi.isFile()}};
}

QVariantList MailApp::listFolder(const QString &path) const
{
    QVariantList out;
    const QDir dir(path);
    const QFileInfoList entries = dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &fi : entries) {
        if (out.size() >= 3000) break;
        out << QVariantMap{{"name", fi.fileName()}, {"path", fi.absoluteFilePath()}, {"isDir", fi.isDir()},
                           {"size", fi.isDir() ? QString() : zirah::humanSize(fi.size())}};
    }
    return out;
}

QVariantList MailApp::places() const
{
    QVariantList out;
    auto add = [&](const QString &label, QStandardPaths::StandardLocation loc) {
        const QString p = QStandardPaths::writableLocation(loc);
        if (!p.isEmpty() && QFileInfo(p).isDir()) out << QVariantMap{{"label", label}, {"path", p}};
    };
    out << QVariantMap{{"label", tr("Home")}, {"path", QDir::homePath()}};
    add(tr("Documents"), QStandardPaths::DocumentsLocation);
    add(tr("Downloads"), QStandardPaths::DownloadLocation);
    add(tr("Desktop"), QStandardPaths::DesktopLocation);
    add(tr("Pictures"), QStandardPaths::PicturesLocation);
    return out;
}

void MailApp::send(const QVariantMap &draft)
{
    Account *a = accountById(draft.value("account").toString());
    if (!a) {
        emit sendFinished(false, tr("Add an account first."));
        return;
    }
    auto addresses = [&](const char *field) {
        QList<mime::Address> out;
        for (const QString &s : draft.value(field).toStringList()) out << mime::parseAddresses(s);
        return out;
    };
    mime::Outgoing o;
    o.from = {a->account.name, a->account.email};
    o.to = addresses("to");
    o.cc = addresses("cc");
    o.bcc = addresses("bcc");
    o.subject = draft.value("subject").toString().trimmed();
    o.text = draft.value("text").toString();
    o.inReplyTo = draft.value("inReplyTo").toString();
    o.references = draft.value("references").toString();
    // An answer to an invitation (iMIP, RFC 6047): its calendar part goes beside the text
    o.calendar = draft.value("calendar").toString().toUtf8();
    o.calendarMethod = draft.value("calendarMethod").toString();
    const QList<mime::Address> everyone = o.to + o.cc + o.bcc;
    if (everyone.isEmpty()) {
        emit sendFinished(false, tr("Add someone to send it to."));
        return;
    }
    for (const mime::Address &r : everyone) {
        const QString problem = recipientInfo(r.full()).value("problem").toString();
        if (!problem.isEmpty()) {
            emit sendFinished(false, problem);
            return;
        }
    }
    QStringList files;
    for (const QVariant &v : draft.value("attachments").toList()) files << v.toMap().value("path").toString();
    const bool sign = draft.value("sign").toBool(), encrypt = draft.value("encrypt").toBool();
    QStringList plainFor;
    for (const QString &e : draft.value("plainFor").toStringList()) plainFor << e.toLower();
    const Folder *sent = a->account.saveSent ? folderOfUse(a->account.id, "sent") : nullptr;
    const QStringList sentPath = sent ? sent->path : QStringList();
    const QString draftId = draft.value("id").toString();
    const bool isDemo = a->account.provider == "demo";
    const QString demoOut = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/zirah/mail/demo-sent";
    busyStep(1, tr("Sending…"));
    runOn(a, [this, o, files, sign, encrypt, plainFor, sentPath, draftId, isDemo, demoOut](Worker &w) mutable {
        try {
            // Attachments
            qint64 total = 0;
            QMimeDatabase types;
            for (const QString &path : files) {
                QFile f(path);
                if (!f.open(QIODevice::ReadOnly)) throw net::Error(tr("“%1” can't be read any more.").arg(QFileInfo(path).fileName()));
                total += f.size();
                if (total > kMaxAttachments)
                    throw net::Error(tr("The attachments are bigger than most mail servers take (25 MB). Share big files another way."));
                o.attachments << mime::Part{QFileInfo(path).fileName(), types.mimeTypeForFile(path).name(), {}, f.readAll()};
            }
            const QByteArray content = mime::buildContent(o);
            const QByteArray headers = mime::buildHeaders(o, mime::newMessageId(o.from.email), QDateTime::currentDateTime());
            const CertStore store;
            QByteArray entity = content;
            QString error;
            if (sign) {
                const auto id = store.yoursFor(o.from.email, "email-sign");
                X509Ptr cert;
                PkeyPtr key;
                X509StackPtr chain;
                if (!id || !store.load(*id, cert, key, chain, &error))
                    throw net::Error(error.isEmpty() ? tr("There's no certificate to sign with for %1.").arg(o.from.email) : error);
                entity = smime::sign(content, cert.get(), key.get(), chain.get(), &error);
                if (entity.isEmpty()) throw net::Error(tr("Signing didn't work (%1).").arg(error));
            }
            QStringList encGroup, plainGroup;
            for (const mime::Address &r : o.to + o.cc + o.bcc) {
                const QString e = r.email.toLower();
                if (encGroup.contains(e) || plainGroup.contains(e)) continue;
                (encrypt && !plainFor.contains(e) ? encGroup : plainGroup) << e;
            }
            struct Out { QStringList to; QByteArray message; };
            QList<Out> outs;
            QByteArray sentCopy;
            if (encrypt && !encGroup.isEmpty()) {
                std::vector<X509Ptr> certs;
                for (const QString &e : encGroup) {
                    X509Ptr c = store.personCert(e);
                    if (!c && e == o.from.email.toLower()) {
                        if (const auto own = store.yoursFor(e, "email-encrypt")) {
                            X509Ptr oc; PkeyPtr ok; X509StackPtr och;
                            if (store.load(*own, oc, ok, och, nullptr)) c = std::move(oc);
                        }
                    }
                    if (!c) throw net::Error(tr("Mail can't encrypt to %1: there's no certificate for that address.").arg(e));
                    certs.push_back(std::move(c));
                }
                // Encrypted to the sender too, so Sent stays readable
                const auto own = store.yoursFor(o.from.email, "email-encrypt");
                X509Ptr ownCert; PkeyPtr ownKey; X509StackPtr ownChain;
                if (!own || !store.load(*own, ownCert, ownKey, ownChain, &error))
                    throw net::Error(tr("Encrypting needs your own certificate too, so you can read what you sent. Add one in Control Panel › Certificates."));
                certs.push_back(std::move(ownCert));
                QList<X509 *> raw;
                for (const X509Ptr &c : certs) raw << c.get();
                const QByteArray enc = smime::encrypt(entity, raw, &error);
                if (enc.isEmpty()) throw net::Error(tr("Encrypting didn't work (%1).").arg(error));
                outs << Out{encGroup, headers + enc};
                sentCopy = headers + enc;
            }
            if (!plainGroup.isEmpty()) {
                outs << Out{plainGroup, headers + entity};
                if (sentCopy.isEmpty()) sentCopy = headers + entity;
            }
            if (isDemo) {
                // The demo has no server: the message goes to a folder instead
                privateDir(demoOut);
                QStringList written;
                for (int i = 0; i < outs.size(); ++i) {
                    const QString path = demoOut + "/" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss") + QString("-%1.eml").arg(i + 1);
                    writePrivate(path, outs[i].message);
                    written << path;
                }
                gui([this, sentCopy, written, draftId] {
                    busyStep(-1);
                    if (Folder *f = folderOfUse("demo", "sent")) {
                        const QString uid = "sent-" + QString::number(QDateTime::currentMSecsSinceEpoch());
                        QVariantMap row = net::rowFromMessage(sentCopy);
                        row["uid"] = uid;
                        row["unread"] = false;
                        f->rows.insert(uid, row);
                        f->demoBodies.insert(uid, sentCopy);
                        learnFromSent("demo", {row});
                    }
                    if (!draftId.isEmpty()) discardDraft(draftId);
                    rebuildBoxes();
                    rebuildList();
                    emit sendFinished(true, tr("Demo: nothing was sent; the message is in %1.").arg(QFileInfo(written.value(0)).path()));
                });
                return;
            }
            const QByteArray secret = w.secret();
            for (const Out &out : outs) net::send(w.account, secret, o.from.email, out.to, out.message, w.cancel.get());
            QString note;
            if (!sentPath.isEmpty()) {
                try {
                    w.ready();
                    w.session->append(sentPath, sentCopy, true);
                } catch (const net::Error &e) {
                    note = " " + tr("The copy for Sent couldn't be saved: %1").arg(e.message());
                }
            }
            QJsonArray people;
            for (const mime::Address &r : o.to + o.cc + o.bcc) people << QJsonObject{{"email", r.email.toLower()}, {"name", r.name}};
            gui([this, draftId, note, plain = plainGroup.size(), enc = encGroup.size(), encrypt, people, emails = emailsOf(o.to + o.cc + o.bcc),
                 account = w.account.id] {
                busyStep(-1);
                if (accountById(account)) noteWritten(account, emails);   // not a new sender any more
                if (!draftId.isEmpty()) discardDraft(draftId);
                // Address completion learns who you wrote to (kept a year by Calendar and Contacts' service)
                pim()->ask("wroteTo", QJsonObject{{"people", people}}, PimClient::Answer());
                QString words = tr("Sent.");
                if (encrypt && plain > 0 && enc > 0) words = tr("Sent: encrypted to %1, and without encryption to %2.").arg(enc).arg(plain);
                emit sendFinished(true, words + note);
            });
        } catch (const net::Error &e) {
            gui([this, m = e.message()] {
                busyStep(-1);
                emit sendFinished(false, m);
            });
        }
    });
}

QString MailApp::draftsDir() const
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/zirah/mail/drafts";
}

QString MailApp::fromAppsDir() const
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/zirah/mail/from-apps";
}

QVariantMap MailApp::fromAppDraft(const QString &requestId) const
{
    // Only a note the Email portal wrote, in Mail's own folder; read once
    static const QRegularExpression idForm("^[a-z2-7]{26}$");
    if (!idForm.match(requestId).hasMatch()) return {};
    const QString dir = fromAppsDir() + "/" + requestId;
    const QString notePath = dir + "/request.json";
    const QJsonObject o = QJsonDocument::fromJson(readFile(notePath, 4 * 1024 * 1024)).object();
    if (o.value("version").toInt() != 1) return {};
    QFile::remove(notePath);
    const auto list = [&](const char *key) {
        QStringList out;
        for (const QJsonValue &v : o.value(QLatin1String(key)).toArray())
            if (const QString s = v.toString().simplified().left(320); !s.isEmpty() && out.size() < 50) out << s;
        return out;
    };
    // Files only from this message's own folder (the portal copied them there)
    const QString filesDir = QFileInfo(dir + "/files").canonicalFilePath();
    QVariantList attachments;
    for (const QJsonValue &v : o.value("attachments").toArray()) {
        const QFileInfo fi(v.toString());
        if (filesDir.isEmpty() || !fi.isFile() || QFileInfo(fi.canonicalFilePath()).path() != filesDir) continue;
        attachments << fileInfo(fi.canonicalFilePath());
    }
    const QJsonObject app = o.value("app").toObject();
    const QString appName = app.value("name").toString().simplified().left(80);
    QVariantMap d;
    d["to"] = list("to");
    d["cc"] = list("cc");
    d["bcc"] = list("bcc");
    d["appBcc"] = list("bcc");            // shown, always, with Remove (Compose.qml)
    d["subject"] = o.value("subject").toString().simplified().left(998);
    d["text"] = o.value("body").toString().left(1 << 20);
    d["attachments"] = attachments;
    d["fromApp"] = QVariantMap{{"id", app.value("id").toString().left(200)}, {"name", appName.isEmpty() ? tr("An app") : appName},
                               {"icon", app.value("icon").toString().left(200)}};
    d["fromAppRequest"] = requestId;
    QStringList skipped;
    for (const QJsonValue &v : o.value("skipped").toArray()) skipped << v.toString().left(120);
    d["skipped"] = skipped;
    return d;
}

void MailApp::forgetFromApp(const QString &requestId)
{
    static const QRegularExpression idForm("^[a-z2-7]{26}$");
    if (!idForm.match(requestId).hasMatch()) return;
    // Kept while a draft still has its files
    for (const QVariantMap &d : std::as_const(m_drafts))
        if (d.value("fromAppRequest").toString() == requestId) return;
    QDir(fromAppsDir() + "/" + requestId).removeRecursively();
}

bool MailApp::isPicture(const QString &path) const
{
    const QString type = QMimeDatabase().mimeTypeForFile(path).name();
    return type == "image/jpeg" || type == "image/png" || type == "image/webp" || type == "image/heif" || type == "image/heic"
           || type == "image/avif" || type == "image/bmp" || type == "image/tiff";
}

QVariantMap MailApp::smallerPictures(const QVariantList &attachments, const QString &requestId) const
{
    static const QRegularExpression idForm("^[a-z2-7]{26}$");
    QString dir;
    if (idForm.match(requestId).hasMatch()) dir = fromAppsDir() + "/" + requestId + "/smaller";
    else dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/zirah-mail/smaller";
    privateDir(QFileInfo(dir).path());
    privateDir(dir);
    QVariantList files;
    qint64 before = 0, after = 0;
    int pictures = 0;
    for (const QVariant &v : attachments) {
        const QString path = v.toMap().value("path").toString();
        const qint64 size = QFileInfo(path).size();
        before += size;
        if (!isPicture(path)) {
            files << fileInfo(path);
            after += size;
            continue;
        }
        // Read already made smaller where the kind allows it (JPEG), then to 1600 pixels across
        QImageReader reader(path);
        reader.setAutoTransform(true);
        const QSize full = reader.size();
        if (full.isValid() && qMax(full.width(), full.height()) > 1600) reader.setScaledSize(full.scaled(1600, 1600, Qt::KeepAspectRatio));
        reader.setAllocationLimit(512);
        QImage img = reader.read();
        if (img.isNull()) {
            files << fileInfo(path);
            after += size;
            continue;
        }
        if (qMax(img.width(), img.height()) > 1600) img = img.scaled(1600, 1600, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        if (img.hasAlphaChannel()) {
            QImage flat(img.size(), QImage::Format_RGB32);
            flat.fill(Qt::white);
            QPainter p(&flat);
            p.drawImage(0, 0, img);
            p.end();
            img = flat;
        }
        const QString out = uniquePath(dir, safeFileName(QFileInfo(path).completeBaseName() + ".jpg"));
        if (!img.save(out, "JPEG", 85) || QFileInfo(out).size() >= size) {
            QFile::remove(out);
            files << fileInfo(path);
            after += size;
            continue;
        }
        ++pictures;
        files << fileInfo(out);
        after += QFileInfo(out).size();
    }
    return {{"files", files}, {"before", before}, {"after", after}, {"pictures", pictures},
            {"beforeText", zirah::humanSize(before)}, {"afterText", zirah::humanSize(after)}};
}

QString MailApp::printPdf(const QVariantMap &options) const
{
    if (m_current.isEmpty() || m_currentRaw.isEmpty()) return {};
    const mime::Envelope &env = m_currentEnvelope;
    // The text as text (an HTML message as its words): nothing in it runs or loads while printing
    const QString text = m_currentBody.plain.isEmpty() ? mime::htmlToPlain(m_currentBody.html) : m_currentBody.plain;
    QStringList heading{env.subject.isEmpty() ? tr("(no subject)") : env.subject,
                        tr("From: %1").arg(env.from.full())};
    QStringList to;
    for (const mime::Address &a : env.to) to << a.full();
    if (!to.isEmpty()) heading << tr("To: %1").arg(to.join(", "));
    QStringList cc;
    for (const mime::Address &a : env.cc) cc << a.full();
    if (!cc.isEmpty()) heading << tr("Cc: %1").arg(cc.join(", "));
    if (env.date.isValid()) heading << tr("Date: %1").arg(kUk.toString(env.date.toLocalTime(), "d MMMM yyyy, HH:mm"));
    QStringList names;
    for (const mime::Part &p : m_currentAttachments) names << p.name;
    if (!names.isEmpty()) heading << tr("Attached: %1").arg(names.join(", "));
    return PrintService::textPdf(text, options, env.subject, heading, false);
}

void MailApp::loadDrafts()
{
    if (demo()) return;
    for (const QFileInfo &fi : QDir(draftsDir()).entryInfoList({"*.json"}, QDir::Files)) {
        const QVariantMap d = QJsonDocument::fromJson(readFile(fi.filePath(), 32 * 1024 * 1024)).object().toVariantMap();
        if (!d.value("id").toString().isEmpty()) m_drafts.insert(d.value("id").toString(), d);
    }
}

QString MailApp::saveDraft(const QVariantMap &draft)
{
    QVariantMap d = draft;
    QString id = d.value("id").toString();
    if (id.isEmpty()) id = QString::number(QDateTime::currentMSecsSinceEpoch(), 36) + QString::number(QRandomGenerator::global()->bounded(1000), 36);
    d["id"] = id;
    d["saved"] = QDateTime::currentMSecsSinceEpoch();
    d.remove("mode");
    m_drafts.insert(id, d);
    if (!demo()) {
        privateDir(QFileInfo(draftsDir()).path());
        privateDir(draftsDir());
        writePrivate(draftsDir() + "/" + id + ".json", QJsonDocument(QJsonObject::fromVariantMap(d)).toJson());
    }
    rebuildBoxes();
    if (m_box == "drafts") rebuildList();
    return id;
}

void MailApp::discardDraft(const QString &id)
{
    if (id.isEmpty() || !m_drafts.contains(id)) return;
    m_drafts.remove(id);
    QFile::remove(draftsDir() + "/" + id + ".json");
    rebuildBoxes();
    if (m_box == "drafts") {
        if (m_drafts.isEmpty()) setBox("all");
        else rebuildList();
    }
}

// ---- accounts ------------------------------------------------------------------

QVariantMap MailApp::providerInfo(const QString &provider) const
{
    const bool oauth = oauthClient(provider).configured();
    QVariantMap out{{"oauth", oauth}, {"passwords", provider != "microsoft"}};
    if (provider == "google")
        out["note"] = oauth ? tr("Sign in on Google's page in Firefox. Mail gets permission to read and send your mail, never your password.")
                            : tr("Zirah isn't registered with Google yet, so signing in on Google's own page isn't available. For now, use an app password: Google Account › Security › App passwords (it needs 2-Step Verification). Your normal password won't work here.");
    else if (provider == "microsoft")
        out["note"] = oauth ? tr("Sign in on Microsoft's page in Firefox. Mail gets permission to read and send your mail, never your password.")
                            : tr("Outlook.com and Microsoft 365 no longer accept passwords for mail apps. Microsoft accounts will work in Mail once Zirah is registered with Microsoft. Until then, Outlook on the web works in Firefox.");
    else
        out["note"] = tr("Any provider with IMAP and SMTP. Mail guessed the servers from your address; your provider's help pages have the right ones.");
    return out;
}

QVariantMap MailApp::guessServers(const QString &email) const
{
    const mail::Account a = preset("other", email);
    return {{"imapHost", a.imap.host}, {"imapPort", a.imap.port}, {"imapSecurity", a.imap.security},
            {"smtpHost", a.smtp.host}, {"smtpPort", a.smtp.port}, {"smtpSecurity", a.smtp.security}};
}

namespace
{
mail::Account accountFrom(const QVariantMap &s)
{
    const QString provider = s.value("provider").toString();
    mail::Account a = preset(provider, s.value("email").toString().trimmed());
    a.id = newAccountId();
    a.name = s.value("name").toString().trimmed();
    if (provider == "other") {
        a.imap = {s.value("imapHost").toString().trimmed(), s.value("imapPort").toInt(), s.value("imapSecurity").toString()};
        a.smtp = {s.value("smtpHost").toString().trimmed(), s.value("smtpPort").toInt(), s.value("smtpSecurity").toString()};
        const QString user = s.value("username").toString().trimmed();
        if (!user.isEmpty()) a.username = user;
    }
    return a;
}

QString checkSettings(const mail::Account &a)
{
    if (!mime::plausibleEmail(a.email)) return MailApp::tr("Enter your whole email address, like name@example.com.");
    if (!a.imap.valid()) return MailApp::tr("Check the incoming (IMAP) server: it needs a name, a port and SSL/TLS or STARTTLS.");
    if (!a.smtp.valid()) return MailApp::tr("Check the outgoing (SMTP) server: it needs a name, a port and SSL/TLS or STARTTLS.");
    return {};
}
}

void MailApp::addAccount(const QVariantMap &settings, const QString &password)
{
    if (demo()) {
        emit accountResult(false, tr("The demo doesn't add real accounts."));
        return;
    }
    mail::Account a = accountFrom(settings);
    a.auth = "password";
    if (const QString problem = checkSettings(a); !problem.isEmpty()) {
        emit accountResult(false, problem);
        return;
    }
    if (a.provider == "microsoft") {
        emit accountResult(false, providerInfo("microsoft").value("note").toString());
        return;
    }
    for (const Account *x : m_accounts)
        if (x->account.email.compare(a.email, Qt::CaseInsensitive) == 0) {
            emit accountResult(false, tr("%1 is already in Mail.").arg(a.email));
            return;
        }
    if (password.isEmpty()) {
        emit accountResult(false, tr("Enter the password."));
        return;
    }
    busyStep(1, tr("Checking %1…").arg(a.email));
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, a] {
        watcher->deleteLater();
        busyStep(-1);
        const QString problem = watcher->result();
        if (!problem.isEmpty()) {
            emit accountResult(false, problem);
            return;
        }
        addAccountState(a);
        saveAccountsNow();
        rebuildBoxes();
        sync(m_accounts.last(), true);
        emit accountResult(true, tr("%1 is in Mail now.").arg(a.email));
    });
    watcher->setFuture(QtConcurrent::run([a, pw = password.toUtf8()] {
        try {
            net::check(a, pw, nullptr);
        } catch (const net::Error &e) {
            return e.message();
        }
        if (!SecretStore::instance().write(a.id, "password", pw)) return tr("Mail couldn't keep the password safely, so the account wasn't added.");
        return QString();
    }));
}

void MailApp::signIn(const QVariantMap &settings)
{
    if (m_flow) return;
    const QString provider = settings.value("provider").toString();
    const OAuthClient client = oauthClient(provider);
    if (!client.configured()) {
        emit accountResult(false, providerInfo(provider).value("note").toString());
        return;
    }
    mail::Account probe = accountFrom(settings);
    if (settings.value("id").toString().isEmpty()) {
        if (const QString problem = checkSettings(probe); !problem.isEmpty()) {
            emit accountResult(false, problem);
            return;
        }
    }
    auto *flow = new OAuthFlow(client, probe.email, this);
    m_flow = flow;
    connect(flow, &OAuthFlow::finished, this, [this, flow, settings](const Tokens &t) {
        flow->deleteLater();
        m_flow = nullptr;
        emit signingInChanged();
        finishSignIn(settings, t);
    });
    QString error;
    if (!flow->start(&error)) {
        flow->deleteLater();
        m_flow = nullptr;
        emit accountResult(false, error);
        return;
    }
    emit signingInChanged();
}

void MailApp::cancelSignIn()
{
    if (m_flow) m_flow->cancel();
}

void MailApp::finishSignIn(const QVariantMap &settings, const Tokens &t)
{
    if (!t.error.isEmpty()) {
        emit accountResult(false, t.error);
        return;
    }
    // Signing in again to an account that's already here
    const QString existing = settings.value("id").toString();
    mail::Account a;
    if (Account *acc = accountById(existing)) a = acc->account;
    else {
        a = accountFrom(settings);
        a.auth = "oauth2";
    }
    // IMAP wants the name the token is for: the account Microsoft's page signed in (net.h)
    const bool otherName = !t.signedInAs.isEmpty() && t.signedInAs.compare(a.email, Qt::CaseInsensitive) != 0;
    if (!t.signedInAs.isEmpty()) a.username = otherName ? t.signedInAs : a.email;
    busyStep(1, tr("Checking %1…").arg(a.email));
    using Checked = QPair<QString, QString>;   // a problem, or what to know
    auto *watcher = new QFutureWatcher<Checked>(this);
    connect(watcher, &QFutureWatcher<Checked>::finished, this, [this, watcher, a, t, existing, otherName] {
        watcher->deleteLater();
        busyStep(-1);
        const Checked checked = watcher->result();
        if (!checked.first.isEmpty()) {
            emit accountResult(false, checked.first);
            return;
        }
        Account *acc = accountById(existing);
        if (!acc) {
            addAccountState(a);
            acc = m_accounts.last();
            saveAccountsNow();
        } else if (acc->account.username != a.username) {
            acc->account.username = a.username;
            saveAccountsNow();
        }
        {
            QMutexLocker lock(&acc->tokens->mutex);
            acc->tokens->access = t.access;
            acc->tokens->expires = t.expiresAt;
        }
        setStatusFor(acc, {}, false);
        sync(acc, true);
        QString words = existing.isEmpty() ? tr("%1 is in Mail now.").arg(a.email) : tr("Signed in again.");
        if (otherName) words += " " + tr("Microsoft's page signed in as %1, so that's the mailbox Mail reads.").arg(a.username);
        if (!checked.second.isEmpty()) words += " " + checked.second;
        emit accountResult(true, words);
    });
    watcher->setFuture(QtConcurrent::run([a, t] {
        QString warning;
        try {
            warning = net::check(a, t.access.toUtf8(), nullptr);
        } catch (const net::Error &e) {
            return Checked(e.message(), QString());
        }
        if (!SecretStore::instance().write(a.id, "refresh_token", t.refresh.toUtf8()))
            return Checked(tr("Mail couldn't keep the sign-in safely, so the account wasn't added."), QString());
        return Checked(QString(), warning);
    }));
}

QVariantMap MailApp::accountDetails(const QString &id) const
{
    const Account *a = accountById(id);
    if (!a) return {};
    const mail::Account &acc = a->account;
    auto server = [](const Server &s) {
        return QString("%1:%2 · %3").arg(s.host).arg(s.port).arg(s.security == "starttls" ? "STARTTLS" : "SSL/TLS");
    };
    const QVariantMap identity = identityFor(id);
    return {{"id", acc.id}, {"name", acc.name}, {"email", acc.email}, {"provider", acc.provider}, {"label", acc.label()},
            {"imap", server(acc.imap)}, {"smtp", server(acc.smtp)},
            {"auth", acc.auth == "oauth2" ? tr("Signed in on the provider's page (OAuth). Mail never had the password.")
                                          : (acc.provider == "demo" ? tr("Nothing: the demo reads files.") : tr("A password (or app password)."))},
            {"oauth", acc.auth == "oauth2"}, {"saveSent", acc.saveSent},
            {"secrets", acc.provider == "demo" ? tr("Nothing to keep.") : SecretStore::instance().description()},
            {"problem", a->problem}, {"signIn", a->needsSignIn},
            {"certificate", identity.value("name").toString()}, {"certificateProblem", identity.value("problem").toString()},
            {"checked", a->checked.isValid() ? kUk.toString(a->checked, "HH:mm") : QString()}};
}

void MailApp::saveAccountsNow()
{
    QList<mail::Account> list;
    for (const Account *a : m_accounts) list << a->account;
    saveAccounts(list);
    emit accountsChanged();
}

void MailApp::setSaveSent(const QString &id, bool on)
{
    if (Account *a = accountById(id)) {
        a->account.saveSent = on;
        saveAccountsNow();
    }
}

void MailApp::updatePassword(const QString &id, const QString &password)
{
    Account *a = accountById(id);
    if (!a || password.isEmpty()) return;
    const mail::Account acc = a->account;
    busyStep(1, tr("Checking %1…").arg(acc.email));
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, id] {
        watcher->deleteLater();
        busyStep(-1);
        Account *a = accountById(id);
        if (!a) return;
        if (const QString problem = watcher->result(); !problem.isEmpty()) {
            emit accountResult(false, problem);
            return;
        }
        setStatusFor(a, {}, false);
        sync(a, true);
        emit accountResult(true, tr("The new password works."));
    });
    watcher->setFuture(QtConcurrent::run([acc, pw = password.toUtf8()] {
        try {
            net::check(acc, pw, nullptr);
        } catch (const net::Error &e) {
            return e.message();
        }
        if (!SecretStore::instance().write(acc.id, "password", pw)) return tr("Mail couldn't keep the password safely.");
        return QString();
    }));
}

void MailApp::removeAccount(const QString &id)
{
    Account *a = accountById(id);
    if (!a) return;
    a->cancel->store(true);
    a->pool->clear();
    for (const QString &key : a->folders) delete m_folders.take(key);
    m_accounts.removeOne(a);
    QThreadPool *pool = a->pool;
    // The worker finishes (or stops at its next check) on its own; then it goes
    QThreadPool::globalInstance()->start([pool, id, cache = cacheDir(id)] {
        pool->waitForDone();
        delete pool;
        SecretStore::instance().removeAccount(id);
        QDir(cache).removeRecursively();
    });
    delete a;
    m_written.remove(id);
    if (currentKey().startsWith(id + "|")) closeMessage();
    if (m_box.startsWith(id + "|")) setBox("all");
    saveAccountsNow();
    rebuildBoxes();
    rebuildList();
    emit toast(tr("The account is removed from Mail. Nothing on the server changed."));
}

// ---- other starts and the command line ----------------------------------------

void MailApp::handleArguments(const QStringList &args)
{
    bool composed = false;
    for (const QString &arg : args)
        if (arg.startsWith("mailto:", Qt::CaseInsensitive)) {
            emit composeRequested(draftFor("mailto", arg));
            composed = true;
        }
    // The search box's "Search Mail for …", to a Mail that's already open
    const qsizetype s = args.indexOf(QStringLiteral("--search"));
    if (s >= 0 && s + 1 < args.size()) setSearch(args.at(s + 1));
    if (!composed) emit activateRequested();
}

void MailApp::applyStartup()
{
    if (const QString words = m_startup.value("search").toString(); !words.isEmpty()) setSearch(words);
    const QString text = m_startup.value("open").toString();
    if (!text.isEmpty()) {
        for (const QString &key : m_folders.keys()) {
            const Folder *f = m_folders.value(key);
            for (const QVariantMap &r : f->rows)
                if (zirah::fold(r.value("subject").toString()).contains(zirah::fold(text))) {
                    if (f->use != "inbox") setBox(f->key);
                    open(displayRow(r, f).value("key").toString());
                    return;
                }
        }
    }
}

// ---- Calendar and Contacts (zirah-pim) ----------------------------------------

PimClient *MailApp::pim()
{
    // Mail's narrow door: who matches what was typed, "I wrote to these", invitations
    if (!m_pim) m_pim = new PimClient(PimClient::MailDoor, false, this);
    return m_pim;
}

void MailApp::askInvitation(const QString &key)
{
    if (currentKey() != key || m_currentIcs.isEmpty()) return;
    QString uid;
    const Folder *f = folderFor(key, &uid);
    const Account *a = f ? accountById(f->account) : nullptr;
    const QJsonObject req{{"ics", QString::fromUtf8(m_currentIcs)}, {"from", m_currentEnvelope.from.email.toLower()},
                          {"to", a ? a->account.email.toLower() : QString()}};
    QPointer<MailApp> self(this);
    pim()->ask("invitation", req, [self, key](const QJsonObject &answer) {
        if (!self || self->currentKey() != key) return;
        QVariantMap inv = answer.toVariantMap();
        inv.remove("id");
        if (answer.contains("error")) inv = QVariantMap{{"error", answer.value("error").toString()}};
        self->m_invite = inv;
        self->m_inviteKey = key;
        self->m_current["invitation"] = inv;
        emit self->currentChanged();
        if (inv.value("removed").toBool())
            emit self->toast(tr("“%1” was cancelled, so it's gone from %2.")
                                 .arg(inv.value("invitation").toMap().value("summary").toString(), inv.value("calendarName").toString()));
    });
}

void MailApp::answerInvitation(const QString &how, const QString &comment, bool quiet, const QString &calendar)
{
    const QString key = currentKey();
    if (m_currentIcs.isEmpty() || key.isEmpty()) return;
    QString uid;
    const Folder *f = folderFor(key, &uid);
    const Account *a = f ? accountById(f->account) : nullptr;
    if (!a) return;
    const QString accountId = a->account.id;
    const QJsonObject req{{"ics", QString::fromUtf8(m_currentIcs)}, {"how", how}, {"comment", comment.left(2000)}, {"quiet", quiet},
                          {"calendar", calendar}, {"to", a->account.email.toLower()}};
    QPointer<MailApp> self(this);
    m_invite["answering"] = how;
    m_current["invitation"] = m_invite;
    emit currentChanged();
    pim()->ask("answer", req, [self, key, accountId, how, quiet](const QJsonObject &answer) {
        if (!self) return;
        if (answer.contains("error")) {
            emit self->toast(answer.value("error").toString());
            self->m_invite.remove("answering");
        } else {
            // The reply e-mail, when the answer goes that way (not Google, Microsoft or a scheduling server)
            const QJsonObject r = answer.value("reply").toObject();
            if (!r.isEmpty() && !r.value("to").toString().isEmpty()) {
                QString text = r.value("comment").toString();
                if (text.isEmpty())
                    text = how == "ACCEPTED" ? tr("Yes, I'll be there.") : how == "TENTATIVE" ? tr("Maybe: I'll confirm later.") : tr("Sorry, I can't make it.");
                self->send(QVariantMap{{"account", accountId}, {"to", QStringList{r.value("to").toString()}}, {"subject", r.value("subject").toString()},
                                       {"text", text}, {"calendar", r.value("ics").toString()}, {"calendarMethod", "REPLY"}});
            }
            emit self->toast(answer.value("words").toString());
            self->m_invite.remove("answering");
            self->m_invite["state"] = quiet ? QStringLiteral("declinedQuietly") : QStringLiteral("answered");
            self->m_invite["myStatus"] = how;
        }
        if (self->currentKey() == key) {
            self->m_current["invitation"] = self->m_invite;
            emit self->currentChanged();
        }
    });
}

void MailApp::keepCancelled()
{
    const QVariantMap inv = m_invite;
    if (!inv.value("removed").toBool()) return;
    QPointer<MailApp> self(this);
    pim()->ask("restore", {{"uid", inv.value("invitation").toMap().value("uid").toString()}, {"calendar", inv.value("calendar").toString()}},
               [self](const QJsonObject &answer) {
                   if (!self) return;
                   emit self->toast(answer.contains("error") ? answer.value("error").toString() : tr("It's back in your calendar."));
                   if (!answer.contains("error")) {
                       self->m_invite["removed"] = false;
                       self->m_invite["kept"] = true;
                       self->m_current["invitation"] = self->m_invite;
                       emit self->currentChanged();
                   }
               });
}

void MailApp::complete(const QString &text, const QJSValue &callback)
{
    QPointer<MailApp> self(this);
    QJSValue cb = callback;
    pim()->ask("complete", {{"text", text.left(200)}, {"limit", 8}}, [self, cb](const QJsonObject &answer) mutable {
        if (!self || !cb.isCallable()) return;
        QJSEngine *engine = qjsEngine(self);
        if (!engine) return;
        cb.call({engine->toScriptValue(answer.value("people").toArray().toVariantList())});
    });
}

void MailApp::reloadAccounts()
{
    if (demo()) return;
    if (QFile::exists(pim::accountsPath()) && !m_accountsWatch.files().contains(pim::accountsPath())) m_accountsWatch.addPath(pim::accountsPath());
    const QList<mail::Account> now = loadAccounts();
    QSet<QString> ids;
    bool changed = false;
    for (const mail::Account &acc : now) {
        ids.insert(acc.id);
        if (Account *a = accountById(acc.id)) {
            // Settings changed elsewhere (another start of Mail, Control Panel): taken as they are
            if (a->account.toJson() != acc.toJson()) { a->account = acc; changed = true; }
            continue;
        }
        addAccountState(acc);
        loadCache(m_accounts.last());
        sync(m_accounts.last(), true);
        changed = true;
    }
    for (int i = m_accounts.size() - 1; i >= 0; --i) {
        Account *a = m_accounts[i];
        if (ids.contains(a->account.id) || a->account.provider == "demo") continue;
        // Gone from the list (removed or its Mail part turned off): it leaves Mail; its keyring items and copies stay
        a->cancel->store(true);
        a->pool->clear();
        for (const QString &key : a->folders) delete m_folders.take(key);
        m_accounts.removeAt(i);
        QThreadPool *pool = a->pool;
        QThreadPool::globalInstance()->start([pool] { pool->waitForDone(); delete pool; });
        if (currentKey().startsWith(a->account.id + "|")) closeMessage();
        if (m_box.startsWith(a->account.id + "|")) setBox("all");
        delete a;
        changed = true;
    }
    if (!changed) return;
    rebuildBoxes();
    rebuildList();
    emit accountsChanged();
}
