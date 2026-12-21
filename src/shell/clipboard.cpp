#include "clipboard.h"

#include "clipwatch.h"
#include "emoji.h"
#include "shell.h"
#include "typing.h"

#include <QBuffer>
#include <QPainter>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDebug>
#include <QJSEngine>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>
#include <unistd.h>

namespace {
ClipboardHistory *s_instance = nullptr;
constexpr int kKeep = 25;
// The copies as they came, at most this much in all (big screenshots): past
// it, older copies go first; the newest and pins always stay
constexpr qsizetype kBytes = 64 * 1024 * 1024;

// The panel shows a picture copy in a 34-px square: it keeps a small copy for
// that, not the whole picture (a screenshot decoded is tens of MB). Pasting
// puts back the PNG as it came, so nothing pasted changes.
constexpr int kThumb = 256;
QImage thumbnail(const QImage &img)
{
    if (img.width() <= kThumb && img.height() <= kThumb) return img;
    return img.scaled(kThumb, kThumb, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

// ---- The login keyring (Zirah's Secret Service), for pins ---------------------
struct SecretValue
{
    QDBusObjectPath session;
    QByteArray parameters;
    QByteArray value;
    QString contentType;
};
using StringMap = QMap<QString, QString>;
using SecretMap = QMap<QDBusObjectPath, SecretValue>;
}   // namespace
Q_DECLARE_METATYPE(SecretValue)
Q_DECLARE_METATYPE(SecretMap)

static QDBusArgument &operator<<(QDBusArgument &a, const SecretValue &s)
{
    a.beginStructure();
    a << s.session << s.parameters << s.value << s.contentType;
    a.endStructure();
    return a;
}
static const QDBusArgument &operator>>(const QDBusArgument &a, SecretValue &s)
{
    a.beginStructure();
    a >> s.session >> s.parameters >> s.value >> s.contentType;
    a.endStructure();
    return a;
}

namespace {
const char *kSecrets = "org.freedesktop.secrets";
const StringMap kPinAttributes{{QStringLiteral("xdg:schema"), QStringLiteral("org.zirah.Clipboard")},
                               {QStringLiteral("what"), QStringLiteral("pinned copies")}};

QDBusMessage secretsCall(const QString &path, const QString &iface, const QString &method, const QVariantList &args)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QString::fromLatin1(kSecrets), path, iface, method);
    m.setArguments(args);
    return QDBusConnection::sessionBus().call(m, QDBus::Block, 4000);
}

QDBusObjectPath openSession()
{
    const QDBusMessage r = secretsCall(QStringLiteral("/org/freedesktop/secrets"), QStringLiteral("org.freedesktop.Secret.Service"),
                                       QStringLiteral("OpenSession"), {QStringLiteral("plain"), QVariant::fromValue(QDBusVariant(QString()))});
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().size() < 2) return {};
    return r.arguments().at(1).value<QDBusObjectPath>();
}

QList<QDBusObjectPath> findPins()
{
    const QDBusMessage r = secretsCall(QStringLiteral("/org/freedesktop/secrets"), QStringLiteral("org.freedesktop.Secret.Service"),
                                       QStringLiteral("SearchItems"), {QVariant::fromValue(kPinAttributes)});
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return {};
    return qdbus_cast<QList<QDBusObjectPath>>(r.arguments().first());
}

bool screenLocked()
{
    const QDir proc(QStringLiteral("/proc"));
    const uint me = getuid();
    for (const QString &pid : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!pid.front().isDigit() || QFileInfo(proc.filePath(pid)).ownerId() != me) continue;
        QFile comm(proc.filePath(pid) + QStringLiteral("/comm"));
        if (!comm.open(QIODevice::ReadOnly)) continue;
        const QByteArray name = comm.readAll().trimmed();
        if (name == "swaylock" || name == "zirah-lock") return true;
    }
    return false;
}

bool luhn(const QString &digits)
{
    int sum = 0;
    bool second = false;
    for (int i = digits.size() - 1; i >= 0; --i) {
        int d = digits.at(i).digitValue();
        if (second) { d *= 2; if (d > 9) d -= 9; }
        sum += d;
        second = !second;
    }
    return sum % 10 == 0;
}

// Copies that look secret, checked here and then dropped
QString looksSecret(const QString &text)
{
    const QString t = text.trimmed();
    if (t.contains(QLatin1String("-----BEGIN")) && t.contains(QLatin1String("PRIVATE KEY"))) return QObject::tr("a private key");
    static const QRegularExpression card(QStringLiteral("^[0-9][0-9 -]{11,22}[0-9]$"));
    if (card.match(t).hasMatch()) {
        QString digits = t;
        digits.remove(QLatin1Char(' ')).remove(QLatin1Char('-'));
        if (digits.size() >= 13 && digits.size() <= 19 && luhn(digits)) return QObject::tr("a card number");
    }
    static const QRegularExpression token(QStringLiteral(
        "^(gh[pousr]_[A-Za-z0-9]{30,}|github_pat_[A-Za-z0-9_]{40,}|xox[abpors]-[A-Za-z0-9-]{10,}|AKIA[0-9A-Z]{16}"
        "|AIza[0-9A-Za-z_-]{35}|sk-[A-Za-z0-9_-]{20,}|glpat-[A-Za-z0-9_-]{20}|eyJ[A-Za-z0-9_-]{10,}\\.[A-Za-z0-9_-]{10,}\\.[A-Za-z0-9_-]{10,})$"));
    if (token.match(t).hasMatch()) return QObject::tr("a key for a service");
    static const QRegularExpression code(QStringLiteral("^[0-9]{3}[ -]?[0-9]{3}$|^[0-9]{6,8}$"));
    if (code.match(t).hasMatch()) return QObject::tr("a one-time code");
    return {};
}

const QStringList kTextMimes = {QStringLiteral("text/plain;charset=utf-8"), QStringLiteral("UTF8_STRING"), QStringLiteral("text/plain"),
                                QStringLiteral("TEXT"), QStringLiteral("STRING")};
}   // namespace

// ---- Control Panel's door: org.zirah.Shell.Clipboard at /org/zirah/Shell/Clipboard
class ClipboardBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Shell.Clipboard")
public:
    explicit ClipboardBus(ClipboardHistory *h) : QObject(h), m_h(h)
    {
        connect(h, &ClipboardHistory::changed, this, &ClipboardBus::Changed);
        if (EmojiPicker *e = EmojiPicker::instance()) connect(e, &EmojiPicker::listChanged, this, &ClipboardBus::Changed);
    }
public slots:
    /** {"state", "count", "pinned", "today": [{minute, gone}], "recentEmoji": [{e, n}]} as JSON
        (counts only: Control Panel never sees what was copied) */
    QString State()
    {
        QJsonArray today;
        for (const QVariant &v : m_h->today()) today.append(QJsonObject::fromVariantMap(v.toMap()));
        QJsonArray recent;
        if (EmojiPicker *e = EmojiPicker::instance())
            for (const QVariant &v : e->recent()) recent.append(QJsonObject::fromVariantMap(v.toMap()));
        const QJsonObject o{{"state", m_h->state()}, {"count", int(m_h->items().size())}, {"pinned", m_h->pinnedCount()},
                            {"today", today}, {"recentEmoji", recent}};
        return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
    }
    void Clear() { m_h->clear(); }
    void ClearPins() { m_h->clearPins(); }
    void ReadPins() { m_h->readPins(); }
    void ClearRecentEmoji() { if (EmojiPicker *e = EmojiPicker::instance()) e->clearRecent(); }
signals:
    void Changed();
private:
    ClipboardHistory *m_h;
};

ClipboardHistory::ClipboardHistory(QObject *parent) : QObject(parent)
{
    s_instance = this;
    QDBusConnection::sessionBus().registerObject(QStringLiteral("/org/zirah/Shell/Clipboard"), new ClipboardBus(this),
                                                 QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals);
    qDBusRegisterMetaType<SecretValue>();
    qDBusRegisterMetaType<SecretMap>();
    qDBusRegisterMetaType<StringMap>();
    if (ClipboardWatch *w = ClipboardWatch::instance()) connect(w, &ClipboardWatch::copiedData, this, &ClipboardHistory::onCopied);
    m_hourly.setInterval(60 * 1000);
    connect(&m_hourly, &QTimer::timeout, this, &ClipboardHistory::forgetOld);
    m_hourly.start();
    // Pictures of the shell (ZIRAH_SHELL_PICTURE): made-up copies (Alex's trip)
    if (!qEnvironmentVariableIsEmpty("ZIRAH_SHELL_PICTURE")) {
        m_pictureState = qEnvironmentVariable("ZIRAH_SHELL_PICTURE_OPEN") == QLatin1String("clipboard-ask") ? QStringLiteral("ask") : QStringLiteral("on");
        const QDateTime now = QDateTime::currentDateTime();
        auto make = [&](const char *kind, const QString &text, const char *app, int minutes, bool pinned, const QString &why = {}) {
            Item it;
            it.id = QString::number(m_next++);
            it.kind = QString::fromLatin1(kind);
            it.text = text;
            it.app = QString::fromLatin1(app);
            it.time = now.addSecs(-60 * minutes);
            it.pinned = pinned;
            it.why = why;
            if (it.kind == QLatin1String("picture")) {
                QImage img(1280, 720, QImage::Format_ARGB32_Premultiplied);
                QPainter p(&img);
                QLinearGradient g(0, 0, 1280, 720);
                g.setColorAt(0, QColor("#60A5FA"));
                g.setColorAt(1, QColor("#A78BFA"));
                p.fillRect(img.rect(), g);
                p.end();
                it.size = img.size();
                it.picture = thumbnail(img);
            }
            m_items.append(it);
        };
        make("text", QStringLiteral("alex@example.com"), "Mail", 3000, true);
        make("text", QStringLiteral("Casa Azul, Rua das Flores 21, Lisbon"), "Firefox", 1, false);
        make("link", QStringLiteral("https://tram.example/passes"), "Firefox", 6, false);
        make("picture", QString(), "Screenshot", 12, false);
        make("colour", QStringLiteral("#2563EB"), "Colour from the screen", 20, false);
        make("files", QStringLiteral("/home/alex/Documents/Boarding pass.pdf"), "Files", 34, false);
        make("secret", QString(), "Passwords", 35, false, tr("marked secret"));
        for (int m : {545, 590, 640, 700, 760, 800, 830}) m_today.append({m, false});
        return;
    }
    // Pins come from the login keyring once it's open (a little after login)
    QTimer::singleShot(4000, this, &ClipboardHistory::loadPins);
}

ClipboardHistory *ClipboardHistory::instance()
{
    return s_instance;
}

ClipboardHistory *ClipboardHistory::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance) new ClipboardHistory();
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

QString ClipboardHistory::pref(const char *key, const QString &fallback) const
{
    ShellController *c = ShellController::instance();
    const QVariant v = c ? c->prefs().value(QString::fromLatin1(key)) : QVariant();
    return v.isValid() && !v.toString().isEmpty() ? v.toString() : fallback;
}

QString ClipboardHistory::state() const
{
    if (!m_pictureState.isEmpty()) return m_pictureState;
    return pref("clip.history", QStringLiteral("ask"));
}

// ---- Copies coming in ------------------------------------------------------------

void ClipboardHistory::addFromMac(const QHash<QString, QByteArray> &data)
{
    m_fromMac = true;
    onCopied(data, false);
    m_fromMac = false;
}

void ClipboardHistory::onCopied(const QHash<QString, QByteArray> &data, bool secret)
{
    if (state() != QLatin1String("on") || screenLocked()) return;
    ShellController *c = ShellController::instance();
    const QVariantMap focused = c ? c->focused() : QVariantMap();
    Item item;
    item.app = m_fromMac ? tr("Your Mac") : focused.value(QStringLiteral("name")).toString();
    item.appId = m_fromMac ? QStringLiteral("mac") : focused.value(QStringLiteral("appId")).toString();
    item.time = QDateTime::currentDateTime();
    // Apps the person named, and Passwords: never kept, never said
    const QStringList excluded = pref("clip.exclude", QString()).split(QLatin1Char(','), Qt::SkipEmptyParts);
    if (excluded.contains(item.appId) || item.appId == QLatin1String("org.zirah.Passwords")) return;
    if (secret) {
        item.kind = QStringLiteral("secret");
        item.why = tr("marked secret");
        add(item);
        return;
    }
    QString text;
    for (const QString &m : kTextMimes)
        if (data.contains(m)) { text = QString::fromUtf8(data.value(m)); break; }
    const QByteArray uris = data.value(QStringLiteral("text/uri-list"));
    if (data.contains(QStringLiteral("image/png"))) {
        item.kind = QStringLiteral("picture");
        const QImage full = QImage::fromData(data.value(QStringLiteral("image/png")), "PNG");
        if (full.isNull()) return;
        item.size = full.size();
        item.picture = thumbnail(full);
        item.data.insert(QStringLiteral("image/png"), data.value(QStringLiteral("image/png")));
    } else if (!uris.isEmpty() && uris.trimmed().startsWith("file://")) {
        item.kind = QStringLiteral("files");
        QStringList names;
        for (const QByteArray &line : uris.split('\n')) {
            const QUrl u(QString::fromUtf8(line.trimmed()));
            if (u.isLocalFile()) names.append(u.toLocalFile());
        }
        item.text = names.join(QLatin1Char('\n'));
        item.data.insert(QStringLiteral("text/uri-list"), uris);
        if (!text.isEmpty()) item.data.insert(QStringLiteral("text/plain;charset=utf-8"), text.toUtf8());
    } else if (!text.trimmed().isEmpty()) {
        if (pref("clip.secretCheck", QStringLiteral("true")) != QLatin1String("false")) {
            const QString why = looksSecret(text);
            if (!why.isEmpty()) {
                item.kind = QStringLiteral("secret");
                item.why = tr("looks like %1").arg(why);
                add(item);
                return;
            }
        }
        static const QRegularExpression link(QStringLiteral("^(https?|ftp|mailto):\\S+$"));
        static const QRegularExpression colour(QStringLiteral("^(#[0-9A-Fa-f]{3}|#[0-9A-Fa-f]{6}|#[0-9A-Fa-f]{8}|rgba?\\([0-9., %]+\\))$"));
        const QString t = text.trimmed();
        item.kind = link.match(t).hasMatch() ? QStringLiteral("link") : colour.match(t).hasMatch() ? QStringLiteral("colour") : QStringLiteral("text");
        item.text = text;
        item.data.insert(QStringLiteral("text/plain;charset=utf-8"), text.toUtf8());
    } else {
        return;
    }
    add(item);
}

void ClipboardHistory::add(Item item)
{
    item.id = QString::number(m_next++);
    // The same copy again moves to the top
    for (int i = 0; i < m_items.size(); ++i) {
        const Item &o = m_items.at(i);
        if (!o.pinned && o.kind == item.kind && o.kind != QLatin1String("secret") && o.kind != QLatin1String("picture") && o.text == item.text) {
            m_items.removeAt(i);
            break;
        }
    }
    m_items.prepend(item);
    int unpinned = 0;
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items.at(i).pinned) continue;
        if (++unpinned > kKeep) { m_items.removeAt(i); --i; }
    }
    // …and within kBytes, newest first (the new copy, at 0, always stays)
    qsizetype bytes = 0;
    for (int i = 0; i < m_items.size(); ++i) {
        const Item &o = m_items.at(i);
        if (o.pinned) continue;
        qsizetype size = o.text.size() * qsizetype(sizeof(QChar));
        for (const QByteArray &d : o.data) size += d.size();
        if (i > 0 && bytes + size > kBytes) { m_items.removeAt(i); --i; continue; }
        bytes += size;
    }
    const QTime now = item.time.time();
    m_today.append({now.hour() * 60 + now.minute(), false});
    if (pref("clip.forget", QStringLiteral("logout")) == QLatin1String("never")) savePins();
    emit changed();
}

void ClipboardHistory::forgetOld()
{
    // A new day starts the timeline again
    if (QTime::currentTime().hour() == 0 && QTime::currentTime().minute() == 0) m_today.clear();
    if (pref("clip.forget", QStringLiteral("logout")) != QLatin1String("hour")) return;
    const QDateTime hourAgo = QDateTime::currentDateTime().addSecs(-3600);
    bool any = false;
    for (int i = m_items.size() - 1; i >= 0; --i) {
        if (!m_items.at(i).pinned && m_items.at(i).time < hourAgo) {
            m_items.removeAt(i);
            any = true;
        }
    }
    if (any) {
        for (auto &t : m_today) t.second = true;
        emit changed();
    }
}

// ---- What QML sees -------------------------------------------------------------

QVariantMap ClipboardHistory::toMap(const Item &item) const
{
    QString detail;
    if (item.kind == QLatin1String("picture")) detail = tr("%1 × %2").arg(item.size.width()).arg(item.size.height());
    else if (item.kind == QLatin1String("files")) {
        const QStringList files = item.text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        detail = files.size() == 1 ? QFileInfo(files.first()).fileName() : tr("%n files", nullptr, int(files.size()));
    }
    return QVariantMap{{"id", item.id}, {"kind", item.kind}, {"text", item.text.left(400)}, {"detail", detail},
                       {"app", item.app}, {"appId", item.appId}, {"time", item.time.toMSecsSinceEpoch()},
                       {"pinned", item.pinned}, {"why", item.why}};
}

QVariantList ClipboardHistory::items() const
{
    QVariantList pinned, rest;
    for (const Item &item : m_items) (item.pinned ? pinned : rest).append(toMap(item));
    return pinned + rest;
}

int ClipboardHistory::pinnedCount() const
{
    int n = 0;
    for (const Item &item : m_items) n += item.pinned ? 1 : 0;
    return n;
}

QVariantList ClipboardHistory::today() const
{
    QVariantList out;
    for (const auto &t : m_today) out.append(QVariantMap{{"minute", t.first}, {"gone", t.second}});
    return out;
}

QImage ClipboardHistory::picture(const QString &id) const
{
    for (const Item &item : m_items)
        if (item.id == id) return item.picture;
    return {};
}

QImage ClipboardImages::requestImage(const QString &id, QSize *size, const QSize &requested)
{
    QImage img = ClipboardHistory::instance() ? ClipboardHistory::instance()->picture(id.section(QLatin1Char('?'), 0, 0)) : QImage();
    if (!img.isNull() && requested.isValid()) img = img.scaled(requested, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (size) *size = img.size();
    return img;
}

// ---- Actions ----------------------------------------------------------------------

void ClipboardHistory::toggle()
{
    if (state() == QLatin1String("off")) {
        // History is off: Super+V pastes the last copy, as Ctrl+V would
        if (Typing *t = Typing::instance()) t->pasteKeys(0);
        return;
    }
    m_open = !m_open;
    emit openChanged();
}

void ClipboardHistory::close()
{
    if (!m_open) return;
    m_open = false;
    emit openChanged();
}

void ClipboardHistory::answer(bool on)
{
    if (ShellController *c = ShellController::instance()) c->setPref(QStringLiteral("clip.history"), on ? QStringLiteral("on") : QStringLiteral("off"));
    if (on) {
        loadPins();
        // What's on the clipboard now is the history's first copy
        if (ClipboardWatch *w = ClipboardWatch::instance(); w && !w->lastData().isEmpty()) onCopied(w->lastData(), false);
    } else {
        close();
    }
    emit changed();
}

void ClipboardHistory::paste(const QString &id, bool plain)
{
    const Item *found = nullptr;
    for (const Item &item : m_items)
        if (item.id == id) found = &item;
    if (!found || found->kind == QLatin1String("secret")) return;
    const Item item = *found;
    close();
    Typing *typing = Typing::instance();
    ClipboardWatch *watch = ClipboardWatch::instance();
    const bool textual = item.kind == QLatin1String("text") || item.kind == QLatin1String("link") || item.kind == QLatin1String("colour");
    if ((textual || plain) && !item.text.isEmpty()) {
        // Typed in through Fcitx; with no text box, back on the clipboard and Ctrl+V
        const QString text = item.text;
        if (typing) typing->insert(text, [watch, typing, text] {
            if (watch) watch->setText(text, QStringLiteral("history"));
            typing->pasteKeys(150);
        });
        return;
    }
    // Pictures and files: on the clipboard as they came, then Ctrl+V
    if (watch) watch->setData(item.data, QStringLiteral("history"));
    if (typing) typing->pasteKeys(250);
}

void ClipboardHistory::pin(const QString &id, bool on)
{
    for (Item &item : m_items) {
        if (item.id == id && item.kind != QLatin1String("secret")) item.pinned = on;
    }
    savePins();
    emit changed();
}

void ClipboardHistory::remove(const QString &id)
{
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items.at(i).id == id) {
            const bool pinned = m_items.at(i).pinned;
            m_items.removeAt(i);
            if (pinned) savePins();
            break;
        }
    }
    emit changed();
}

void ClipboardHistory::clear()
{
    for (int i = m_items.size() - 1; i >= 0; --i)
        if (!m_items.at(i).pinned) m_items.removeAt(i);
    for (auto &t : m_today) t.second = true;
    if (pref("clip.forget", QStringLiteral("logout")) == QLatin1String("never")) savePins();
    emit changed();
}

void ClipboardHistory::clearPins()
{
    for (int i = m_items.size() - 1; i >= 0; --i)
        if (m_items.at(i).pinned) m_items.removeAt(i);
    savePins();
    emit changed();
}

void ClipboardHistory::readPins()
{
    // What savePins() keeps is read again; what it doesn't (secrets, big pictures) stays as it is
    const bool everything = pref("clip.forget", QStringLiteral("logout")) == QLatin1String("never");
    for (int i = m_items.size() - 1; i >= 0; --i) {
        const Item &item = m_items.at(i);
        if (item.kind == QLatin1String("secret") || item.data.value(QStringLiteral("image/png")).size() > 4 * 1024 * 1024) continue;
        if (item.pinned || everything) m_items.removeAt(i);
    }
    m_pinsLoaded = false;
    loadPins();
    emit changed();
}

// ---- Pins in the login keyring ---------------------------------------------------------

void ClipboardHistory::savePins()
{
    const bool everything = pref("clip.forget", QStringLiteral("logout")) == QLatin1String("never");
    QJsonArray list;
    for (const Item &item : m_items) {
        if (item.kind == QLatin1String("secret") || (!item.pinned && !everything)) continue;
        QJsonObject o{{"kind", item.kind}, {"text", item.text}, {"app", item.app}, {"appId", item.appId},
                      {"time", item.time.toMSecsSinceEpoch()}, {"pinned", item.pinned}};
        if (item.kind == QLatin1String("picture")) {
            const QByteArray png = item.data.value(QStringLiteral("image/png"));
            if (png.size() > 4 * 1024 * 1024) continue;   // big pictures stay until log-out
            o.insert(QStringLiteral("png"), QString::fromLatin1(png.toBase64()));
        }
        if (item.kind == QLatin1String("files")) o.insert(QStringLiteral("uris"), QString::fromUtf8(item.data.value(QStringLiteral("text/uri-list"))));
        list.append(o);
    }
    const QDBusObjectPath session = openSession();
    if (session.path().isEmpty()) return;
    const QList<QDBusObjectPath> old = findPins();
    if (list.isEmpty()) {
        for (const QDBusObjectPath &p : old) secretsCall(p.path(), QStringLiteral("org.freedesktop.Secret.Item"), QStringLiteral("Delete"), {});
    } else {
        SecretValue secret{session, {}, QJsonDocument(list).toJson(QJsonDocument::Compact), QStringLiteral("application/json")};
        QVariantMap props{{QStringLiteral("org.freedesktop.Secret.Item.Label"), tr("Zirah clipboard: pinned copies")},
                          {QStringLiteral("org.freedesktop.Secret.Item.Attributes"), QVariant::fromValue(kPinAttributes)}};
        const QDBusMessage r = secretsCall(QStringLiteral("/org/freedesktop/secrets/aliases/default"), QStringLiteral("org.freedesktop.Secret.Collection"),
                                           QStringLiteral("CreateItem"), {props, QVariant::fromValue(secret), true});
        if (r.type() != QDBusMessage::ReplyMessage) qWarning() << "zirah-shell: clipboard: pins not saved:" << r.errorMessage();
        secret.value.fill('\0');
    }
    secretsCall(session.path(), QStringLiteral("org.freedesktop.Secret.Session"), QStringLiteral("Close"), {});
}

void ClipboardHistory::loadPins()
{
    if (m_pinsLoaded || state() != QLatin1String("on")) return;
    const QList<QDBusObjectPath> items = findPins();
    m_pinsLoaded = true;
    if (items.isEmpty()) return;
    const QDBusObjectPath session = openSession();
    if (session.path().isEmpty()) return;
    const QDBusMessage r = secretsCall(QStringLiteral("/org/freedesktop/secrets"), QStringLiteral("org.freedesktop.Secret.Service"),
                                       QStringLiteral("GetSecrets"), {QVariant::fromValue(items), QVariant::fromValue(session)});
    secretsCall(session.path(), QStringLiteral("org.freedesktop.Secret.Session"), QStringLiteral("Close"), {});
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return;
    const SecretMap secrets = qdbus_cast<SecretMap>(r.arguments().first());
    for (auto it = secrets.cbegin(); it != secrets.cend(); ++it) {
        const QJsonArray list = QJsonDocument::fromJson(it.value().value).array();
        for (const QJsonValue &v : list) {
            const QJsonObject o = v.toObject();
            Item item;
            item.id = QString::number(m_next++);
            item.kind = o.value(QStringLiteral("kind")).toString();
            item.text = o.value(QStringLiteral("text")).toString();
            item.app = o.value(QStringLiteral("app")).toString();
            item.appId = o.value(QStringLiteral("appId")).toString();
            item.time = QDateTime::fromMSecsSinceEpoch(qint64(o.value(QStringLiteral("time")).toDouble()));
            item.pinned = o.value(QStringLiteral("pinned")).toBool();
            if (item.kind == QLatin1String("picture")) {
                const QByteArray png = QByteArray::fromBase64(o.value(QStringLiteral("png")).toString().toLatin1());
                const QImage full = QImage::fromData(png, "PNG");
                if (full.isNull()) continue;
                item.size = full.size();
                item.picture = thumbnail(full);
                item.data.insert(QStringLiteral("image/png"), png);
            } else if (item.kind == QLatin1String("files")) {
                item.data.insert(QStringLiteral("text/uri-list"), o.value(QStringLiteral("uris")).toString().toUtf8());
            } else {
                item.data.insert(QStringLiteral("text/plain;charset=utf-8"), item.text.toUtf8());
            }
            m_items.append(item);
        }
    }
    emit changed();
}

#include "clipboard.moc"
