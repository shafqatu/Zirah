#include "runtime.h"

#include <framelink.h>
#include <rules.h>
#include <widgetfeed.h>

#include <QBuffer>
#include <QThread>
#include <atomic>

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJSValue>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSocketNotifier>
#include <QWindow>

#include <cerrno>
#include <cstdio>
#include <poll.h>
#include <unistd.h>

namespace walled
{
namespace
{
Agreed s_agreed;

bool under(const QString &path, const QString &dir) { return !dir.isEmpty() && (path == dir || path.startsWith(dir + u'/')); }

QUrl refused() { return QUrl(QStringLiteral("qrc:/zirah-widget-walled/refused")); }

QString cut(const QVariant &v, int n)
{
    QString s = v.toString();
    s.removeIf([](QChar c) { return c.category() == QChar::Other_Control || c.category() == QChar::Other_Format; });
    return s.left(n);
}

constexpr int kPad = 24;   // room for the shadow around a preview's card
}

void setAgreed(const Agreed &agreed) { s_agreed = agreed; }

bool hostAgreed(const QUrl &url)
{
    return zirah::widgetnet::urlAllowed(url, s_agreed.online);
}

// ---- what a widget may reach ------------------------------------------------------------

QUrl Interceptor::intercept(const QUrl &url, DataType type)
{
    const QString scheme = url.scheme();
    if (scheme == u"qrc") return url;
    if (scheme == u"file") {
        const QString path = QDir::cleanPath(url.toLocalFile());
        if (under(path, s_agreed.dir)) return type == QmldirFile ? refused() : url;
        if (under(path, s_agreed.qtQml)) return url;
        if (type == UrlString && (under(path, QStringLiteral("/usr/share/fonts")) || under(path, QStringLiteral("/usr/share/zirah"))))
            return url;
        return refused();
    }
    if (scheme == u"https" && type != QmldirFile && hostAgreed(url)) return url;
    if (scheme == u"data" && type == UrlString) return url;
    return refused();
}

WalledNetwork::WalledNetwork(bool viaCourier, QObject *parent) : QNetworkAccessManager(parent), m_viaCourier(viaCourier)
{
    setProxy(QNetworkProxy::NoProxy);
    setRedirectPolicy(QNetworkRequest::UserVerifiedRedirectPolicy);
}

namespace {
QByteArray methodOf(QNetworkAccessManager::Operation op, const QNetworkRequest &request)
{
    switch (op) {
    case QNetworkAccessManager::GetOperation: return "GET";
    case QNetworkAccessManager::HeadOperation: return "HEAD";
    case QNetworkAccessManager::PostOperation: return "POST";
    case QNetworkAccessManager::CustomOperation: return request.attribute(QNetworkRequest::CustomVerbAttribute).toByteArray().toUpper();
    default: return {};
    }
}
}

QNetworkReply *WalledNetwork::createRequest(Operation op, const QNetworkRequest &request, QIODevice *data)
{
    using namespace zirah::widgetnet;
    const QByteArray method = methodOf(op, request);
    QByteArray body;
    bool fits = true;
    if (data) {
        body = data->read(MaxBody + 1);
        fits = body.size() <= MaxBody;
    }
    if (!methodAllowed(method) || !hostAgreed(request.url()) || !fits || (!body.isEmpty() && method != "POST"))
        return QNetworkAccessManager::createRequest(GetOperation, QNetworkRequest(QUrl(QStringLiteral("zirah-refused:"))), nullptr);
    // The widget's own headers, without the ones Zirah keeps
    QNetworkRequest r(request.url());
    for (const QByteArray &name : request.rawHeaderList())
        if (headerAllowed(name) && headerValueAllowed(request.rawHeader(name))) r.setRawHeader(name, request.rawHeader(name));
    if (m_viaCourier) return new CourierReply(op, r, method, body, this);
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
    r.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    r.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    r.setTransferTimeout(30000);
    auto *sent = new QBuffer(this);
    sent->setData(body);
    sent->open(QIODevice::ReadOnly);
    QNetworkReply *reply = QNetworkAccessManager::createRequest(op == CustomOperation ? (method == "POST" ? PostOperation : method == "HEAD" ? HeadOperation : GetOperation) : op,
                                                                r, method == "POST" ? sent : nullptr);
    sent->setParent(reply);
    connect(reply, &QNetworkReply::redirected, reply, [reply](const QUrl &to) {
        if (hostAgreed(to)) emit reply->redirectAllowed();
        else reply->abort();
    });
    return reply;
}

// ---- the courier ------------------------------------------------------------------------------

namespace {
CourierLink *s_link = nullptr;
std::atomic<quint64> s_nextId{0};
}

CourierLink::CourierLink(int fd, QObject *parent) : QObject(parent)
{
    s_link = this;
    m_link = new zirah::widgetnet::Link(fd, zirah::widgetnet::MaxReply, this);
    connect(m_link, &zirah::widgetnet::Link::message, this, [this](const QJsonObject &head, const QByteArray &body) {
        const double id = head.value(QLatin1StringView("id")).toDouble(0);
        if (id >= 1) emit answered(quint64(id), head, body);
    });
    connect(m_link, &zirah::widgetnet::Link::closed, this, &CourierLink::gone);
}

CourierLink *CourierLink::instance() { return s_link; }
quint64 CourierLink::nextId() { return ++s_nextId; }

void CourierLink::post(quint64 id, const QJsonObject &head, const QByteArray &body)
{
    QJsonObject h = head;
    h.insert(QStringLiteral("id"), double(id));
    QMetaObject::invokeMethod(this, [this, h, body] { m_link->send(h, body); }, Qt::QueuedConnection);
}

void CourierLink::cancel(quint64 id)
{
    const QJsonObject h{{QStringLiteral("id"), double(id)}, {QStringLiteral("t"), QStringLiteral("cancel")}};
    QMetaObject::invokeMethod(this, [this, h] { m_link->send(h); }, Qt::QueuedConnection);
}

CourierReply::CourierReply(QNetworkAccessManager::Operation op, const QNetworkRequest &request, const QByteArray &method, const QByteArray &body,
                           QObject *parent)
    : QNetworkReply(parent)
{
    setRequest(request);
    setUrl(request.url());
    setOperation(op);
    open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    CourierLink *link = CourierLink::instance();
    if (!link) {
        QMetaObject::invokeMethod(this, [this] { failWith(UnknownNetworkError, QStringLiteral("failed")); }, Qt::QueuedConnection);
        return;
    }
    m_id = CourierLink::nextId();
    // (queued: the answer comes back in this reply's own thread)
    connect(link, &CourierLink::answered, this, &CourierReply::answered, Qt::QueuedConnection);
    connect(link, &CourierLink::gone, this, [this] { failWith(UnknownNetworkError, QStringLiteral("failed")); }, Qt::QueuedConnection);
    QJsonObject headers;
    for (const QByteArray &name : request.rawHeaderList()) headers.insert(QString::fromLatin1(name), QString::fromUtf8(request.rawHeader(name)));
    link->post(m_id, {{QStringLiteral("method"), QString::fromLatin1(method)}, {QStringLiteral("url"), request.url().toString(QUrl::FullyEncoded)},
                      {QStringLiteral("headers"), headers}},
               body);
}

void CourierReply::answered(quint64 id, const QJsonObject &head, const QByteArray &body)
{
    if (id != m_id || m_done) return;
    m_done = true;
    disconnect(CourierLink::instance(), nullptr, this, nullptr);
    const int status = head.value(QLatin1StringView("status")).toInt(0);
    if (status <= 0) {
        const QString error = head.value(QLatin1StringView("error")).toString().left(20);
        const NetworkError code = error == u"certificate" ? SslHandshakeFailedError
                                : error == u"timeout" ? TimeoutError
                                : error == u"refused" || error == u"needskey" || error == u"toomany" ? ContentAccessDenied
                                : UnknownNetworkError;
        m_done = false;
        return failWith(code, error.isEmpty() ? QStringLiteral("failed") : error);
    }
    setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
    setAttribute(QNetworkRequest::HttpReasonPhraseAttribute, head.value(QLatin1StringView("reason")).toString().left(200).toUtf8());
    const QJsonObject hs = head.value(QLatin1StringView("headers")).toObject();
    for (auto it = hs.begin(); it != hs.end(); ++it)
        if (zirah::widgetnet::replyHeaderKept(it.key().toLatin1())) setRawHeader(it.key().toLatin1(), it.value().toString().toUtf8());
    setHeader(QNetworkRequest::ContentLengthHeader, body.size());
    m_data = body;
    emit metaDataChanged();
    setFinished(true);
    if (!m_data.isEmpty()) emit readyRead();
    emit finished();
}

void CourierReply::failWith(NetworkError code, const QString &why)
{
    if (m_done) return;
    m_done = true;
    if (CourierLink::instance()) disconnect(CourierLink::instance(), nullptr, this, nullptr);
    setError(code, why);
    setFinished(true);
    emit errorOccurred(code);
    emit finished();
}

void CourierReply::abort()
{
    if (m_done) return;
    if (CourierLink *link = CourierLink::instance()) link->cancel(m_id);
    failWith(OperationCanceledError, QStringLiteral("canceled"));
}

qint64 CourierReply::readData(char *data, qint64 max)
{
    const qint64 n = qMin<qint64>(max, m_data.size() - m_pos);
    if (n <= 0) return m_done ? -1 : 0;
    memcpy(data, m_data.constData() + m_pos, size_t(n));
    m_pos += n;
    return n;
}

bool WindowGuard::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Show) {
        auto *w = qobject_cast<QWindow *>(watched);
        if (w && !ours.contains(w)) {
            fprintf(stderr, "zirah-widget-walled: a widget's own window was closed\n");
            const QPointer<QWindow> p(w);
            QMetaObject::invokeMethod(w, [p] {
                if (!p) return;
                p->hide();
                p->destroy();
            }, Qt::QueuedConnection);
        }
    }
    return false;
}

// ---- the look -------------------------------------------------------------------------------

void applyLook(QQmlEngine &engine, const QVariantMap &look)
{
    WidgetFeed::instance()->setLook(look);
    QGuiApplication::setLayoutDirection(look.value(QStringLiteral("rtl")).toBool() ? Qt::RightToLeft : Qt::LeftToRight);
    QObject *theme = engine.singletonInstance<QObject *>("Zirah.Ui", "Theme");
    if (!theme) return;
    static const QStringList names{QStringLiteral("Frosted"), QStringLiteral("Glass"), QStringLiteral("Gel"),
                                   QStringLiteral("Unix Classic"), QStringLiteral("Gray Classic"), QStringLiteral("Mono")};
    static const QStringList levels{QStringLiteral("Full"), QStringLiteral("Balanced"), QStringLiteral("Basic")};
    static const QRegularExpression colour(QStringLiteral("^#[0-9A-Fa-f]{6}$"));
    const QString name = look.value(QStringLiteral("name")).toString();
    theme->setProperty("name", names.contains(name) ? name : names.first());
    const QString level = look.value(QStringLiteral("level")).toString();
    theme->setProperty("level", levels.contains(level) ? level : levels.first());
    const QString accent = look.value(QStringLiteral("accent")).toString();
    theme->setProperty("accentOverride", colour.match(accent).hasMatch() ? accent : QString());
    const QVariant night = look.contains(QStringLiteral("night")) ? look.value(QStringLiteral("night")) : look.value(QStringLiteral("dark"));
    theme->setProperty("night", night.toBool());
    for (const char *font : {"uiFont", "monoFont"}) {
        const QString f = cut(look.value(QLatin1StringView(font)), 64);
        theme->setProperty(font, f);
    }
    bool ok = false;
    const double scale = look.value(QStringLiteral("textScale")).toDouble(&ok);
    theme->setProperty("textScale", ok && scale >= 0.8 && scale <= 1.6 ? scale : 1.0);
}

// ---- lines ------------------------------------------------------------------------------------

bool say(const QJsonObject &line)
{
    const QByteArray bytes = QJsonDocument(line).toJson(QJsonDocument::Compact) + '\n';
    if (bytes.size() > 8192) return true;   // the host would drop it anyway
    const char *p = bytes.constData();
    qsizetype left = bytes.size();
    while (left > 0) {
        const ssize_t n = ::write(STDOUT_FILENO, p, size_t(left));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            QCoreApplication::exit(0);   // the host is gone
            return false;
        }
        p += n;
        left -= n;
    }
    return true;
}

HostLines::HostLines(QQmlEngine &engine, QObject *parent) : QObject(parent), m_engine(engine) {}

void HostLines::waitForLook(int ms)
{
    QElapsedTimer t;
    t.start();
    while (!m_sawLook && t.elapsed() < ms) {
        pollfd p{STDIN_FILENO, POLLIN, 0};
        if (poll(&p, 1, int(qMax<qint64>(1, ms - t.elapsed()))) <= 0) break;
        char buf[4096];
        const ssize_t n = ::read(STDIN_FILENO, buf, sizeof buf);
        if (n <= 0) break;
        m_buffer.append(buf, n);
        qsizetype nl;
        while ((nl = m_buffer.indexOf('\n')) >= 0) {
            const QByteArray line = m_buffer.left(nl);
            m_buffer.remove(0, nl + 1);
            handle(line);
        }
    }
}

void HostLines::start()
{
    m_notifier = new QSocketNotifier(STDIN_FILENO, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &HostLines::readSome);
}

void HostLines::readSome()
{
    char buf[4096];
    const ssize_t n = ::read(STDIN_FILENO, buf, sizeof buf);
    if (n < 0 && (errno == EINTR || errno == EAGAIN)) return;
    if (n <= 0) {
        m_notifier->setEnabled(false);
        emit ended();
        return;
    }
    m_buffer.append(buf, n);
    qsizetype nl;
    while ((nl = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(nl);
        m_buffer.remove(0, nl + 1);
        handle(line);
    }
    if (m_buffer.size() > 65536) m_buffer.clear();   // a line that never ends
}

void HostLines::handle(const QByteArray &line)
{
    if (line.size() > 65536) return;
    const QJsonObject o = QJsonDocument::fromJson(line).object();
    const QString t = o.value(QLatin1StringView("t")).toString();
    if (t == u"look" || t == u"feed") {
        WidgetFeed::instance()->setFromJson(o);
        if (t == u"look") {
            applyLook(m_engine, WidgetFeed::instance()->look());
            m_sawLook = true;
        }
    } else if (t == u"row") {
        const QString row = o.value(QLatin1StringView("row")).toString();
        if (!row.isEmpty() && row.size() <= 40) WidgetFeed::instance()->pickRow(row);
    } else if (t == u"tile") {
        WidgetFeed::instance()->clickTile();
    } else if (t == u"key") {
        const QString state = o.value(QLatin1StringView("state")).toString();
        const QString host = o.value(QLatin1StringView("host")).toString();
        if ((state == u"ok" || state == u"missing" || state == u"refused") && zirah::widgetnet::isHostName(host))
            WidgetFeed::instance()->setKey(state == u"ok" ? QString() : state, host);
    }
}

// ---- a widget on the desktop ---------------------------------------------------------------------

void Shown::moved(const QString &screen, int x, int y)
{
    say({{QStringLiteral("t"), QStringLiteral("moved")}, {QStringLiteral("screen"), cut(screen, 64)}, {QStringLiteral("x"), x}, {QStringLiteral("y"), y}});
}

void Shown::removeAsked() { say({{QStringLiteral("t"), QStringLiteral("remove")}}); }

void Shown::item(const QVariantMap &item)
{
    QJsonArray rows;
    const QVariantList list = item.value(QStringLiteral("rows")).toList();
    for (const QVariant &v : list) {
        if (rows.size() >= 12) break;
        const QVariantMap r = v.toMap();
        if (r.value(QStringLiteral("line")).toBool()) {
            rows.append(QJsonObject{{QStringLiteral("line"), true}});
            continue;
        }
        QJsonObject row{{QStringLiteral("name"), cut(r.value(QStringLiteral("name")), 40)}, {QStringLiteral("label"), cut(r.value(QStringLiteral("label")), 40)}};
        if (const QString s = cut(r.value(QStringLiteral("symbol")), 24); !s.isEmpty()) row.insert(QStringLiteral("symbol"), s);
        for (const char *flag : {"radio", "check", "on"})
            if (r.contains(QLatin1StringView(flag))) row.insert(QLatin1StringView(flag), r.value(QLatin1StringView(flag)).toBool());
        rows.append(row);
    }
    say({{QStringLiteral("t"), QStringLiteral("item")},
         {QStringLiteral("symbol"), cut(item.value(QStringLiteral("symbol")), 24)},
         {QStringLiteral("text"), cut(item.value(QStringLiteral("text")), 24)},
         {QStringLiteral("head"), cut(item.value(QStringLiteral("head")), 60)},
         {QStringLiteral("sub"), cut(item.value(QStringLiteral("sub")), 60)},
         {QStringLiteral("rows"), rows}});
}

void Shown::itemGone() { say({{QStringLiteral("t"), QStringLiteral("gone")}, {QStringLiteral("kind"), QStringLiteral("item")}}); }

void Shown::tile(const QVariantMap &tile)
{
    say({{QStringLiteral("t"), QStringLiteral("tile")},
         {QStringLiteral("symbol"), cut(tile.value(QStringLiteral("symbol")), 24)},
         {QStringLiteral("text"), cut(tile.value(QStringLiteral("text")), 24)},
         {QStringLiteral("sub"), cut(tile.value(QStringLiteral("sub")), 60)},
         {QStringLiteral("on"), tile.value(QStringLiteral("on")).toBool()}});
}

void Shown::tileGone() { say({{QStringLiteral("t"), QStringLiteral("gone")}, {QStringLiteral("kind"), QStringLiteral("tile")}}); }

void Shown::askKey() { say({{QStringLiteral("t"), QStringLiteral("askkey")}}); }

// ---- previews ------------------------------------------------------------------------------------

void sampleFeed()
{
    auto *feed = WidgetFeed::instance();
    feed->setAllowed({QStringLiteral("battery"), QStringLiteral("computer"), QStringLiteral("weather"), QStringLiteral("calendar")});
    feed->setBattery({{QStringLiteral("present"), true}, {QStringLiteral("percent"), 76}, {QStringLiteral("charging"), false}});
    QVariantList history;
    for (int v : {12, 18, 10, 26, 22, 30, 16, 20, 34, 28, 18, 24, 14, 20, 12, 16, 22, 19, 25, 31, 27, 18, 15, 21, 26, 23, 17, 13, 19, 14})
        history << v;
    feed->setComputer({{QStringLiteral("cpu"), 14}, {QStringLiteral("cpuHistory"), history},
                       {QStringLiteral("memoryUsed"), 5476083302.0}, {QStringLiteral("memoryTotal"), 17179869184.0}});
    QVariantList hours;
    const struct { const char *hour; int temp; const char *glyph; } h[] = {{"18", 20, "sun"}, {"19", 19, "night"}, {"20", 17, "night"},
                                                                            {"21", 16, "nightCloud"}, {"22", 15, "nightCloud"}};
    for (const auto &x : h)
        hours << QVariantMap{{QStringLiteral("hour"), QString::fromLatin1(x.hour)}, {QStringLiteral("temp"), x.temp}, {QStringLiteral("glyph"), QString::fromLatin1(x.glyph)}};
    feed->setWeather({{QStringLiteral("place"), QCoreApplication::translate("Preview", "Lahore")}, {QStringLiteral("now"), 21},
                      {QStringLiteral("sky"), QCoreApplication::translate("Preview", "Clear")}, {QStringLiteral("high"), 24},
                      {QStringLiteral("low"), 11}, {QStringLiteral("glyph"), QStringLiteral("sun")}, {QStringLiteral("hours"), hours}});
    feed->setCalendar({QVariantMap{{QStringLiteral("title"), QCoreApplication::translate("Preview", "Dentist")},
                                   {QStringLiteral("when"), QCoreApplication::translate("Preview", "Tomorrow, 10:30")}, {QStringLiteral("color"), QStringLiteral("#2563EB")}},
                       QVariantMap{{QStringLiteral("title"), QCoreApplication::translate("Preview", "Ali’s birthday")},
                                   {QStringLiteral("when"), QCoreApplication::translate("Preview", "Wednesday")}, {QStringLiteral("color"), QStringLiteral("#DB2777")}},
                       QVariantMap{{QStringLiteral("title"), QCoreApplication::translate("Preview", "Pay the electricity bill")},
                                   {QStringLiteral("when"), QCoreApplication::translate("Preview", "Friday")}, {QStringLiteral("color"), QStringLiteral("#16A34A")}}});
}

QString folderProblem(const QString &dir)
{
    if (!QFileInfo(dir + QStringLiteral("/widget.qml")).isFile()) return QStringLiteral("there is no widget.qml");
    for (QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories); it.hasNext();) {
        it.next();
        if (it.fileName().compare(u"qmldir", Qt::CaseInsensitive) == 0) return QStringLiteral("a widget can't have a qmldir file");
    }
    return {};
}

namespace {
QColor backdropOf(QQmlEngine &engine)
{
    QObject *theme = engine.singletonInstance<QObject *>("Zirah.Ui", "Theme");
    QVariant t = theme ? theme->property("t") : QVariant();
    if (t.canConvert<QJSValue>()) t = t.value<QJSValue>().toVariant();
    const QColor c(t.toMap().value(QStringLiteral("winSolid")).toString());
    return c.isValid() ? c : QColor(0xE6, 0xEC, 0xF5);
}
} // namespace

Preview::Preview(QQmlEngine &engine, QQuickWindow &view, const QString &dir, const QString &out, QObject *parent)
    : QObject(parent), m_engine(engine), m_view(view), m_dir(dir), m_out(out)
{
    m_every.setInterval(2000);
    connect(&m_every, &QTimer::timeout, this, &Preview::draw);
    m_soon.setSingleShot(true);
    m_soon.setInterval(150);
    connect(&m_soon, &QTimer::timeout, this, [this] {
        reload();
        draw();
        watch();
    });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_soon, qOverload<>(&QTimer::start));
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_soon, qOverload<>(&QTimer::start));
}

void Preview::start()
{
    reload();
    draw();
    watch();
    m_every.start();
}

void Preview::watch()
{
    // Editors save by replacing files: watch them all again each time
    if (!m_watcher.files().isEmpty()) m_watcher.removePaths(m_watcher.files());
    if (!m_watcher.directories().isEmpty()) m_watcher.removePaths(m_watcher.directories());
    QStringList paths{m_dir};
    for (QDirIterator it(m_dir, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories); it.hasNext() && paths.size() < 200;)
        paths << it.next();
    m_watcher.addPaths(paths);
}

void Preview::reload()
{
    if (m_item) delete m_item.data();
    m_engine.clearComponentCache();
    m_failed = false;
    auto fail = [this](int line, const QString &message) {
        m_failed = true;
        say({{QStringLiteral("t"), QStringLiteral("error")}, {QStringLiteral("line"), line}, {QStringLiteral("message"), message.left(500)}});
    };
    if (const QString problem = folderProblem(m_dir); !problem.isEmpty()) return fail(0, problem);
    QQmlComponent component(&m_engine, QUrl::fromLocalFile(m_dir + QStringLiteral("/widget.qml")), QQmlComponent::PreferSynchronous);
    if (component.isError() || !component.isReady()) {
        const QList<QQmlError> errors = component.errors();
        return fail(errors.isEmpty() ? 0 : errors.first().line(), errors.isEmpty() ? QStringLiteral("not loaded") : errors.first().description());
    }
    QObject *object = component.create();
    auto *item = qobject_cast<QQuickItem *>(object);
    if (!item) {
        const QList<QQmlError> errors = component.errors();
        delete object;
        return fail(errors.isEmpty() ? 0 : errors.first().line(), errors.isEmpty() ? QStringLiteral("the root isn't a Widget") : errors.first().description());
    }
    item->setParent(&m_view);
    item->setParentItem(m_view.contentItem());
    item->setPosition(QPointF(kPad, kPad));
    m_item = item;
}

void Preview::draw()
{
    if (m_failed || !m_item) return;
    const int w = qBound(120, qRound(m_item->width()), 480), h = qBound(120, qRound(m_item->height()), 480);
    if (m_view.width() != w + 2 * kPad || m_view.height() != h + 2 * kPad) {
        m_view.resize(w + 2 * kPad, h + 2 * kPad);
        QCoreApplication::processEvents();
    }
    struct Look { const char *file; const char *name; bool rtl; };
    static const Look looks[] = {{"frosted", "Frosted", false}, {"glass", "Glass", false}, {"gel", "Gel", false}, {"unix", "Unix Classic", false},
                                 {"gray", "Gray Classic", false}, {"mono", "Mono", false}, {"urdu", "Frosted", true}};
    for (const Look &l : looks) {
        applyLook(m_engine, {{QStringLiteral("name"), QString::fromLatin1(l.name)}, {QStringLiteral("level"), QStringLiteral("Full")},
                             {QStringLiteral("night"), false}, {QStringLiteral("rtl"), l.rtl}, {QStringLiteral("textScale"), 1.0}});
        // On the look's own backdrop, as a window shows it: an offscreen picture
        // has no see-through parts, and a glassy card would be drawn on black
        m_view.setColor(backdropOf(m_engine));
        QCoreApplication::processEvents();
        const QImage picture = m_view.grabWindow();
        const QString done = m_out + u'/' + QLatin1StringView(l.file) + QStringLiteral(".png");
        const QString part = m_out + QStringLiteral("/.") + QLatin1StringView(l.file) + QStringLiteral(".png.part");
        if (picture.isNull() || !picture.save(part, "PNG") || ::rename(QFile::encodeName(part).constData(), QFile::encodeName(done).constData()) != 0) {
            fprintf(stderr, "zirah-widget-walled: couldn't write %s\n", qPrintable(done));
            continue;
        }
    }
    say({{QStringLiteral("t"), QStringLiteral("drawn")}, {QStringLiteral("n"), ++m_drawn}});
}
}
