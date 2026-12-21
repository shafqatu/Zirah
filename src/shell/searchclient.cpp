#include "searchclient.h"
#include "opener.h"
#include "shell.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QStandardPaths>

namespace
{
const QString kService = QStringLiteral("org.zirah.Search");
const QString kPath = QStringLiteral("/org/zirah/Search");
const QString kInterface = QStringLiteral("org.zirah.Search");
}

SearchClient::SearchClient(QObject *parent) : QObject(parent)
{
    // Typing fast: one question per pause, not one per letter
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(70);
    connect(&m_debounce, &QTimer::timeout, this, [this] {
        const quint64 serial = ++m_querySerial;
        ++m_waiting;
        emit resultsChanged();
        call(QStringLiteral("Query"), {m_pendingText, QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(m_pendingOptions)).toJson(QJsonDocument::Compact))},
             [this, serial](const QJsonObject &o) {
                 --m_waiting;
                 if (serial != m_querySerial) { emit resultsChanged(); return; }   // words typed since
                 m_results = o.toVariantMap();
                 emit resultsChanged();
             });
    });
    m_meaningDebounce.setSingleShot(true);
    connect(&m_meaningDebounce, &QTimer::timeout, this, [this] { if (m_meaningAsk) m_meaningAsk(); });
    QDBusConnection::sessionBus().connect(kService, kPath, kInterface, QStringLiteral("Changed"), this, SLOT(loadStatus()));
    // Wake the service a little after the desktop has started, so the index is
    // ready by the time anyone searches
    QTimer::singleShot(6000, this, &SearchClient::loadStatus);
    // Full-screen apps and calls: the service waits while one is on (its hold
    // lapses by itself after 10 minutes, so it's renewed while it lasts)
    if (ShellController *s = ShellController::instance()) {
        connect(s, &ShellController::windowsChanged, this, &SearchClient::updateHold);
        connect(s, &ShellController::privacyChanged, this, &SearchClient::updateHold);
    }
    m_holdRenew.setInterval(5 * 60 * 1000);
    connect(&m_holdRenew, &QTimer::timeout, this, [this] { call(QStringLiteral("Hold"), {true}, nullptr); });
}

void SearchClient::updateHold()
{
    const ShellController *s = ShellController::instance();
    if (!s) return;
    const QVariantMap p = s->privacy();
    const bool hold = s->focused().value(QStringLiteral("fullscreen")).toBool() || p.value(QStringLiteral("camera")).toBool()
                      || p.value(QStringLiteral("mic")).toBool();
    if (hold == m_hold) return;
    m_hold = hold;
    if (hold) m_holdRenew.start();
    else m_holdRenew.stop();
    call(QStringLiteral("Hold"), {hold}, nullptr);
}

void SearchClient::call(const QString &method, const QVariantList &args, const std::function<void(const QJsonObject &)> &then, int ms)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, method);
    m.setArguments(args);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, ms), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, then] {
        w->deleteLater();
        const QDBusPendingCall &r = *w;
        setAvailable(!r.isError());
        const QString answer = r.isError() ? QString() : r.reply().arguments().value(0).toString();
        if (then) then(QJsonDocument::fromJson(answer.toUtf8()).object());
    });
}

void SearchClient::setAvailable(bool on)
{
    if (m_available == on) return;
    m_available = on;
    emit availableChanged();
}

void SearchClient::query(const QString &text, const QVariantMap &options)
{
    m_pendingText = text;
    m_pendingOptions = options;
    m_debounce.start();
}

void SearchClient::clear()
{
    m_debounce.stop();
    ++m_querySerial;
    m_results.clear();
    forgetMeaning();
    m_preview.clear();
    emit resultsChanged();
    emit previewChanged();
}

void SearchClient::loadRecent()
{
    call(QStringLiteral("Recent"), {}, [this](const QJsonObject &o) {
        m_recent = o.toVariantMap();
        emit recentChanged();
    });
}

void SearchClient::loadPreview(const QString &path, const QString &text)
{
    const quint64 serial = ++m_previewSerial;
    if (path.isEmpty()) {
        m_preview.clear();
        emit previewChanged();
        return;
    }
    call(QStringLiteral("Preview"), {path, text}, [this, serial](const QJsonObject &o) {
        if (serial != m_previewSerial) return;
        m_preview = o.toVariantMap();
        emit previewChanged();
    });
}

// ---- by meaning ---------------------------------------------------------------------------------

namespace
{
QString text(const QVariantMap &o) { return QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(o)).toJson(QJsonDocument::Compact)); }
// The first question may wait for the model to be read in, from a slow disk
constexpr int kMeaningMs = 60 * 1000;
}

void SearchClient::askMeaning(const QString &words, const QVariantMap &options)
{
    if (!byMeaning() || words.trimmed().isEmpty()) { forgetMeaning(); return; }
    const quint64 serial = ++m_meaningSerial;
    QVariantMap o = options;
    o.insert(QStringLiteral("marks"), true);
    if (!m_meaningBusy) { m_meaningBusy = true; emit meaningChanged(); }
    m_meaningAsk = [this, serial, words, o] {
        call(QStringLiteral("Meaning"), {words, text(o)}, [this, serial](const QJsonObject &a) {
            if (serial != m_meaningSerial) return;
            m_meaningBusy = false;
            m_meaning = a.toVariantMap();
            emit meaningChanged();
        }, kMeaningMs);
    };
    // After a pause in typing: half a word means nothing yet
    m_meaningDebounce.start(280);
}

void SearchClient::askSimilar(const QString &path, const QString &words)
{
    const quint64 serial = ++m_meaningSerial;
    m_meaningBusy = true;
    emit meaningChanged();
    m_meaningAsk = [this, serial, path, words] {
        call(QStringLiteral("Similar"), {path, words, text({{"limit", 24}})}, [this, serial](const QJsonObject &a) {
            if (serial != m_meaningSerial) return;
            m_meaningBusy = false;
            m_meaning = a.toVariantMap();
            m_meaning.insert(QStringLiteral("like"), true);
            emit meaningChanged();
        }, kMeaningMs);
    };
    m_meaningDebounce.start(words.isEmpty() ? 0 : 280);
}

void SearchClient::forgetMeaning()
{
    ++m_meaningSerial;
    m_meaningDebounce.stop();
    if (m_meaning.isEmpty() && !m_meaningBusy) return;
    m_meaning.clear();
    m_meaningBusy = false;
    emit meaningChanged();
}

void SearchClient::loadWhy(const QString &path, const QString &words, const QVariantMap &options)
{
    const quint64 serial = ++m_whySerial;
    if (path.isEmpty()) {
        m_why.clear();
        emit whyChanged();
        return;
    }
    call(QStringLiteral("MeaningPreview"), {path, words, text(options)}, [this, serial](const QJsonObject &a) {
        if (serial != m_whySerial) return;
        m_why = a.toVariantMap();
        emit whyChanged();
    }, kMeaningMs);
}

void SearchClient::warm()
{
    if (byMeaning()) call(QStringLiteral("Warm"), {}, nullptr);
}

QString SearchClient::find(const QString &words)
{
    const QString ticket = QStringLiteral("find%1").arg(++m_tickets);
    call(QStringLiteral("Meaning"), {words, text({{"limit", 3}, {"withExact", true}})}, [this, ticket](const QJsonObject &a) { emit found(ticket, a.toVariantMap()); }, kMeaningMs);
    return ticket;
}

QString SearchClient::read(const QString &path, const QString &question, int letters)
{
    const QString ticket = QStringLiteral("read%1").arg(++m_tickets);
    call(QStringLiteral("Read"), {path, question, letters}, [this, ticket](const QJsonObject &a) { emit fileRead(ticket, a.toVariantMap()); }, kMeaningMs);
    return ticket;
}

void SearchClient::loadStatus()
{
    call(QStringLiteral("Status"), {}, [this](const QJsonObject &o) {
        if (o.isEmpty()) return;
        m_status = o.toVariantMap();
        emit statusChanged();
    });
}

void SearchClient::openFile(const QString &path, const QString &text)
{
    if (path.isEmpty()) return;
    noteUsed(QStringLiteral("file"), path, QFileInfo(path).fileName());
    // A PDF opens in Zirah Reader with the words found marked (org.zirah.PDF:
    // its name before 0.21, still in some people's choices until zirah-migrate runs)
    const QString reader = zirah::defaultAppFor(path);
    if (path.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive) && !text.trimmed().isEmpty()
        && (reader == QLatin1String("org.zirah.Reader") || reader == QLatin1String("org.zirah.PDF"))) {
        if (zirah::launchDetached({QStringLiteral("zirah-reader"), QStringLiteral("--find"), text.trimmed(), path}, QStringLiteral("org.zirah.Reader"))) return;
    }
    if (QFileInfo(path).isDir()) {
        zirah::launchDetached({QStringLiteral("zirah-files"), path}, QStringLiteral("org.zirah.Files"));
        return;
    }
    zirah::openDocument(path);
}

void SearchClient::openAt(const QString &path, int page)
{
    const QString reader = zirah::defaultAppFor(path);
    if (page > 1 && path.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive) && (reader == QLatin1String("org.zirah.Reader") || reader == QLatin1String("org.zirah.PDF"))
        && zirah::launchDetached({QStringLiteral("zirah-reader"), QStringLiteral("--page"), QString::number(page), path}, QStringLiteral("org.zirah.Reader"))) {
        noteUsed(QStringLiteral("file"), path, QFileInfo(path).fileName());
        return;
    }
    openFile(path, {});
}

void SearchClient::showInFiles(const QString &path)
{
    const QFileInfo fi(path);
    zirah::launchDetached({QStringLiteral("zirah-files"), fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath()}, QStringLiteral("org.zirah.Files"));
}

void SearchClient::searchMail(const QString &text)
{
    // Mail searches its own messages: they're never in search's index
    zirah::launchDetached({QStringLiteral("zirah-mail"), QStringLiteral("--search"), text.trimmed()}, QStringLiteral("org.zirah.Mail"));
}

void SearchClient::searchWeb(const QString &text)
{
    // Only when the person presses it: the words go to Firefox's search engine
    zirah::launchDetached({QStringLiteral("firefox-esr"), QStringLiteral("--search"), text.trimmed()}, QStringLiteral("firefox-esr"));
}

void SearchClient::openCalculator(const QString &expression)
{
    if (QClipboard *c = QGuiApplication::clipboard()) c->setText(expression);
    zirah::launchDetached({QStringLiteral("zirah-calculator")}, QStringLiteral("org.zirah.Calculator"));
}

void SearchClient::copy(const QString &text)
{
    if (QClipboard *c = QGuiApplication::clipboard()) c->setText(text);
}

void SearchClient::openSettings(const QString &page)
{
    zirah::launchDetached({QStringLiteral("zirah-control-panel"), QStringLiteral("--page"), page}, QStringLiteral("org.zirah.ControlPanel"));
}

void SearchClient::noteUsed(const QString &kind, const QString &key, const QString &title, const QString &detail)
{
    call(QStringLiteral("NoteUsed"), {kind, key, title, detail}, nullptr);
}

void SearchClient::clearRecent()
{
    call(QStringLiteral("ClearRecent"), {}, [this](const QJsonObject &) { loadRecent(); });
}
