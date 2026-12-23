#include "host.h"
#include "children.h"
#include "zwidget.h"
#include "opener.h"
#include "widgetfeed.h"

#include <QCoreApplication>
#include <QCursor>
#include <QDBusConnection>
#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusUnixFileDescriptor>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRect>
#include <QScreen>
#include <QSocketNotifier>
#include <QUrl>

#include "../../capture/trust.hpp"

#include <algorithm>
#include <sys/syscall.h>
#include <unistd.h>

namespace zirah::widgets {

namespace {
Host *s_host = nullptr;

constexpr const char *OwnD = "M4 4h7v7H4z M13 4h7v7h-7z M4 13h7v7H4z M16.5 13v7 M13 16.5h7";
} // namespace

const QList<ZirahWidget> &zirahWidgets()
{
    static const QList<ZirahWidget> list = [] {
        QList<ZirahWidget> out;
        QFile f(QStringLiteral(":/zirah/ownwidgets.json"));
        if (!f.open(QIODevice::ReadOnly)) return out;
        for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("widgets")).toArray()) {
            const QJsonObject o = v.toObject();
            ZirahWidget z;
            z.id = o.value(QStringLiteral("id")).toString();
            z.title = o.value(QStringLiteral("title")).toString();
            z.file = o.value(QStringLiteral("file")).toString();
            z.w = o.value(QStringLiteral("w")).toInt(300);
            z.h = o.value(QStringLiteral("h")).toInt(206);
            for (const QJsonValue &r : o.value(QStringLiteral("reads")).toArray()) z.reads << r.toString();
            z.readsWords = o.value(QStringLiteral("readsWords")).toString();
            z.icon = o.value(QStringLiteral("icon")).toString();
            z.menu = o.value(QStringLiteral("menu")).toArray().toVariantList();
            if (z.id.startsWith(QLatin1String("zirah/")) && !z.file.isEmpty()) out << z;
        }
        return out;
    }();
    return list;
}

static const ZirahWidget *zirahWidget(const QString &id)
{
    for (const ZirahWidget &z : zirahWidgets())
        if (id == z.id) return &z;
    return nullptr;
}

Host::Host(QObject *parent) : QObject(parent)
{
    s_host = this;
    m_store.load();
    m_keyBox = new KeyBox(this);
    m_usageSave.setSingleShot(true);
    m_usageSave.setInterval(15000);
    connect(&m_usageSave, &QTimer::timeout, this, [this] { m_store.save(); emit changed(); });
    // Placements of widgets that are gone (an own folder deleted by hand) are forgotten
    const qsizetype before = m_store.placed.size();
    m_store.placed.removeIf([this](const Placement &p) { return dirOf(p.widget).isEmpty() && !zirahWidget(p.widget); });
    if (m_store.placed.size() != before) m_store.save();
    m_scripts = new BarScripts(this);
    connect(m_scripts, &BarScripts::toShell, this, &Host::toShell);
    m_scripts->setOn(m_store.scripts);
    m_ownWatch = new QFileSystemWatcher(this);
    connect(m_ownWatch, &QFileSystemWatcher::directoryChanged, this, &Host::ownChanged);
    connect(m_ownWatch, &QFileSystemWatcher::fileChanged, this, [this](const QString &file) { ownChanged(QFileInfo(file).absolutePath()); });
    watchOwn();
    syncChildren();
    // Keys of removed widgets the keyring didn't let go of last time (it starts with the session too)
    forgetGoneKeys();
    if (!m_store.forget.isEmpty()) QTimer::singleShot(30000, this, &Host::retryForget);
}

Host::~Host()
{
    if (m_usageSave.isActive()) m_store.save();
    qDeleteAll(m_walled);   // each child ends with its stdin
    if (s_host == this) s_host = nullptr;
}

Host *Host::create(QQmlEngine *, QJSEngine *)
{
    if (!s_host) new Host(nullptr);
    QQmlEngine::setObjectOwnership(s_host, QQmlEngine::CppOwnership);
    return s_host;
}

Host *Host::instance() { return s_host; }

// ---------------------------------------------------------------------------
// The shell's lines

void Host::listenToShell()
{
    if (m_stdin) return;
    m_stdin = new QSocketNotifier(STDIN_FILENO, QSocketNotifier::Read, this);
    connect(m_stdin, &QSocketNotifier::activated, this, &Host::readShell);
}

void Host::readShell()
{
    char buf[4096];
    const ssize_t n = ::read(STDIN_FILENO, buf, sizeof buf);
    if (n <= 0) {
        // The shell is gone (or ended us): so are we
        m_stdin->setEnabled(false);
        QCoreApplication::quit();
        return;
    }
    m_stdinBuffer.append(buf, n);
    for (;;) {
        const qsizetype nl = m_stdinBuffer.indexOf('\n');
        if (nl < 0) {
            if (m_stdinBuffer.size() > 8192) m_stdinBuffer.clear();
            return;
        }
        const QByteArray line = m_stdinBuffer.left(nl);
        m_stdinBuffer.remove(0, nl + 1);
        fromShell(line);
    }
}

void Host::fromShell(const QByteArray &line)
{
    const QJsonObject o = QJsonDocument::fromJson(line).object();
    const QString t = o.value(QStringLiteral("t")).toString(), id = o.value(QStringLiteral("id")).toString();
    if (t == QLatin1String("sheet")) {
        openSheet();
        return;
    }
    if (t != QLatin1String("row") && t != QLatin1String("tile")) return;
    const QString row = o.value(QStringLiteral("row")).toString().left(40);
    if (id.startsWith(QLatin1String("script/"))) {
        if (t == QLatin1String("row")) m_scripts->pick(id, row);
        return;
    }
    if (!Store::isWidgetId(id)) return;
    if (zirahWidget(id)) {
        if (t == QLatin1String("row")) emit zirahRow(id, row);
        else emit zirahTile(id);
        return;
    }
    // The first placement of that widget answers for it
    for (const Placement &p : std::as_const(m_store.placed)) {
        if (p.widget != id) continue;
        if (WalledWidget *w = m_walled.value(p.id)) {
            if (t == QLatin1String("row")) w->row(row);
            else w->tile();
        }
        return;
    }
}

void Host::toShell(const QVariantMap &line)
{
    if (!m_stdin) return;   // not started by a shell: nobody to tell
    const QByteArray out = QJsonDocument(QJsonObject::fromVariantMap(line)).toJson(QJsonDocument::Compact) + '\n';
    if (out.size() > 8192) return;
    qsizetype done = 0;
    while (done < out.size()) {
        const ssize_t n = ::write(STDOUT_FILENO, out.constData() + done, size_t(out.size() - done));
        if (n <= 0) return;
        done += n;
    }
}

void Host::zirahLine(const QString &widget, const QVariantMap &line)
{
    const ZirahWidget *z = zirahWidget(widget);
    if (!z) return;
    QVariantMap m = line;
    m.insert(QStringLiteral("id"), widget);
    m.insert(QStringLiteral("from"), tr(z->title.toUtf8().constData()));
    toShell(m);
}

// ---------------------------------------------------------------------------
// Placements

QString Host::dirOf(const QString &widget) const
{
    if (widget.startsWith(QLatin1String("own/"))) {
        const QString dir = Store::ownDir() + u'/' + widget.mid(4);
        return QFileInfo::exists(dir + QStringLiteral("/widget.qml")) ? dir : QString();
    }
    if (widget.startsWith(QLatin1String("shared/"))) {
        const QString dir = Store::sharedDir() + u'/' + widget.mid(7);
        return m_store.added.contains(widget) && QFileInfo::exists(dir + QStringLiteral("/widget.qml")) ? dir : QString();
    }
    return {};
}

QString Host::titleOf(const QString &widget) const
{
    if (const ZirahWidget *z = zirahWidget(widget)) return tr(z->title.toUtf8().constData());
    if (widget.startsWith(QLatin1String("shared/")) && m_store.added.contains(widget)) return m_store.added.value(widget).title;
    const QString dir = dirOf(widget);
    QFile f(dir + QStringLiteral("/widget.qml"));
    if (!dir.isEmpty() && f.open(QIODevice::ReadOnly)) {
        const QString t = zwidget::title(QString::fromUtf8(f.read(256 * 1024)));
        if (!t.isEmpty()) return t;
    }
    return widget.section(u'/', 1);
}

QSize Host::sizeOf(const QString &widget) const
{
    if (const ZirahWidget *z = zirahWidget(widget)) return {z->w, z->h};
    return {300, 206};
}

QString Host::primaryScreen() const
{
    const QScreen *s = QGuiApplication::screenAt(QCursor::pos());
    if (!s) s = QGuiApplication::primaryScreen();
    return s ? s->name() : QString();
}

QPoint Host::freeSpot(const QString &screen, QSize size) const
{
    QRect area(0, 0, 1920, 1080);
    for (const QScreen *s : QGuiApplication::screens())
        if (s->name() == screen) area = QRect(QPoint(0, 0), s->geometry().size());
    QList<QRect> taken;
    for (const Placement &p : m_store.placed)
        if (p.screen == screen) taken << QRect(QPoint(p.x, p.y), sizeOf(p.widget)).adjusted(-12, -12, 12, 12);
    // Down the side away from the desktop's icons, then the next column
    const bool rtl = QGuiApplication::layoutDirection() == Qt::RightToLeft;
    const int top = 56, side = 24, step = 24;
    for (int col = 0; col < area.width(); col += step) {
        const int xx = rtl ? area.width() - side - size.width() - col : side + col;
        if (xx < 0 || xx + size.width() > area.width()) break;
        for (int y = top; y + size.height() <= area.height() - 80; y += step) {
            const QRect r(QPoint(xx, y), size);
            if (std::none_of(taken.begin(), taken.end(), [&r](const QRect &t) { return t.intersects(r); })) return r.topLeft();
        }
    }
    return {rtl ? area.width() - side - size.width() : side, top};
}

QString Host::place(const QString &widget)
{
    const QString screen = primaryScreen();
    const QPoint at = freeSpot(screen, sizeOf(widget));
    return placeAt(widget, screen, at.x(), at.y());
}

QString Host::placeAt(const QString &widget, const QString &screen, int x, int y)
{
    if (!Store::isWidgetId(widget) || (!zirahWidget(widget) && dirOf(widget).isEmpty())) return {};
    if (m_store.placed.size() >= 40) return {};
    const QString id = m_store.nextId(widget);
    if (id.isEmpty()) return {};
    m_store.placed << Placement{id, widget, screen.left(64), qBound(0, x, 32000), qBound(0, y, 32000)};
    saveAndTell();
    syncChildren();
    if (zirahWidget(widget)) emit placedChanged();
    emit wantedChanged();
    return id;
}

void Host::moved(const QString &placement, const QString &screen, int x, int y)
{
    Placement *p = m_store.find(placement);
    if (!p) return;
    p->screen = screen.left(64);
    p->x = qBound(0, x, 32000);
    p->y = qBound(0, y, 32000);
    m_store.save();
    // (Zirah's own are drawn where they were dragged already; nothing to redraw)
}

void Host::removePlacement(const QString &placement)
{
    Placement *p = m_store.find(placement);
    if (!p) return;
    const QString widget = p->widget;
    m_store.placed.removeIf([&placement](const Placement &q) { return q.id == placement; });
    if (WalledWidget *w = m_walled.take(placement)) delete w;
    if (m_store.countOf(widget) == 0) {
        toShell({{QStringLiteral("t"), QStringLiteral("gone")}, {QStringLiteral("id"), widget}, {QStringLiteral("kind"), QStringLiteral("item")}});
        toShell({{QStringLiteral("t"), QStringLiteral("gone")}, {QStringLiteral("id"), widget}, {QStringLiteral("kind"), QStringLiteral("tile")}});
    }
    saveAndTell();
    if (zirahWidget(widget)) emit placedChanged();
    emit wantedChanged();
}

void Host::remove(const QString &widget)
{
    if (!Store::isWidgetId(widget)) return;
    QStringList ids;
    for (const Placement &p : std::as_const(m_store.placed))
        if (p.widget == widget) ids << p.id;
    for (const QString &id : ids) removePlacement(id);
    forgetKeys(widget);
    if (widget.startsWith(QLatin1String("shared/"))) {
        QDir(Store::sharedDir() + u'/' + widget.mid(7)).removeRecursively();
        m_store.added.remove(widget);
    } else if (widget.startsWith(QLatin1String("own/"))) {
        const QString dir = Store::ownDir() + u'/' + widget.mid(4);
        if (QFileInfo(dir).isDir() && !QFile::moveToTrash(dir)) qWarning("zirah-widgets: couldn't move %s to the Trash", qPrintable(dir));
    }
    toShell({{QStringLiteral("t"), QStringLiteral("gone")}, {QStringLiteral("id"), widget}, {QStringLiteral("kind"), QStringLiteral("item")}});
    toShell({{QStringLiteral("t"), QStringLiteral("gone")}, {QStringLiteral("id"), widget}, {QStringLiteral("kind"), QStringLiteral("tile")}});
    saveAndTell();
}

void Host::saveAndTell()
{
    if (!m_store.save()) qWarning("zirah-widgets: couldn't save %s", qPrintable(Store::path()));
    emit changed();
}

// Every placed own or shared widget has its walled program; nothing else does
void Host::syncChildren()
{
    for (auto it = m_walled.begin(); it != m_walled.end();) {
        if (!it.value() || !m_store.find(it.key())) {
            delete it.value();
            it = m_walled.erase(it);
        } else {
            ++it;
        }
    }
    for (const Placement &p : std::as_const(m_store.placed)) {
        if (zirahWidget(p.widget) || m_walled.contains(p.id)) continue;
        const QString dir = dirOf(p.widget);
        if (dir.isEmpty()) continue;
        WalledWidget::Setup s;
        s.placement = p.id;
        s.widget = p.widget;
        s.title = titleOf(p.widget).left(30);
        s.dir = dir;
        s.screen = p.screen;
        s.x = p.x;
        s.y = p.y;
        if (p.widget.startsWith(QLatin1String("shared/"))) {
            // What was agreed when it was added, never what its files say now
            s.reads = m_store.added.value(p.widget).reads;
            s.online = m_store.added.value(p.widget).online;
        } else {
            QFile f(dir + QStringLiteral("/widget.qml"));
            if (f.open(QIODevice::ReadOnly)) {
                const zwidget::Lists l = zwidget::scan(QString::fromUtf8(f.read(256 * 1024)));
                s.reads = l.reads;
                s.online = l.online;
            }
        }
        s.keys = keySpecsOf(p.widget);
        auto *w = new WalledWidget(s, this);
        connect(w, &WalledWidget::toShell, this, &Host::toShell);
        connect(w, &WalledWidget::keyUsed, this, &Host::keyUsed);
        connect(w, &WalledWidget::keyNeeded, this, &Host::keyNeeded);
        connect(w, &WalledWidget::keyAsked, this, &Host::keyAsked);
        connect(w, &WalledWidget::moved, this, &Host::moved);
        connect(w, &WalledWidget::removeAsked, this, [this](const QString &placement) {
            // (after the line that asked is handled)
            QMetaObject::invokeMethod(this, [this, placement] { removePlacement(placement); }, Qt::QueuedConnection);
        });
        if (!m_look.isEmpty()) w->look(m_look);
        if (!m_feed.isEmpty()) w->feed(m_feed);
        m_walled.insert(p.id, w);
        if (w->hasKeys()) {
            // Until the keyring answers, it shows as it last did
            keyStatesOf(p.widget, m_missing.value(p.widget));
            loadKeys(p.widget);
        }
    }
}

// A widget made, removed or saved in Control Panel: the list, and a placed one drawn again
void Host::ownChanged(const QString &dir)
{
    if (dir.startsWith(Store::ownDir() + u'/')) {
        const QString widget = QStringLiteral("own/") + QFileInfo(dir).fileName();
        for (auto it = m_walled.begin(); it != m_walled.end();) {
            if (it.value() && it.value()->setup().widget == widget) {
                delete it.value();
                it = m_walled.erase(it);
            } else {
                ++it;
            }
        }
        syncChildren();
        forgetGoneKeys();
    }
    watchOwn();
    emit changed();
}

void Host::watchOwn()
{
    if (!m_ownWatch->directories().isEmpty()) m_ownWatch->removePaths(m_ownWatch->directories());
    if (!m_ownWatch->files().isEmpty()) m_ownWatch->removePaths(m_ownWatch->files());
    if (!QFileInfo(Store::ownDir()).isDir()) {
        // Not there yet (Control Panel makes it with the first widget): the
        // nearest folder above it that is, until it comes
        for (QString up = QFileInfo(Store::ownDir()).absolutePath(); up.size() > QDir::homePath().size(); up = QFileInfo(up).absolutePath())
            if (QFileInfo(up).isDir()) {
                m_ownWatch->addPath(up);
                break;
            }
        return;
    }
    QStringList paths{Store::ownDir()};
    for (const QString &name : QDir(Store::ownDir()).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!zwidget::isFolderName(name)) continue;
        paths << Store::ownDir() + u'/' + name;
        if (QFileInfo::exists(Store::ownDir() + u'/' + name + QStringLiteral("/widget.qml")))
            paths << Store::ownDir() + u'/' + name + QStringLiteral("/widget.qml");
    }
    m_ownWatch->addPaths(paths.mid(0, 200));
}

QStringList Host::wanted() const
{
    QStringList out;
    for (const Placement &p : m_store.placed) {
        QStringList reads;
        if (const ZirahWidget *z = zirahWidget(p.widget)) reads = z->reads;
        else if (const WalledWidget *w = m_walled.value(p.id)) reads = w->setup().reads;
        for (const QString &r : reads)
            if (!out.contains(r)) out << r;
    }
    return out;
}

QVariantList Host::zirahPlaced() const
{
    QVariantList out;
    for (const Placement &p : m_store.placed)
        if (const ZirahWidget *z = zirahWidget(p.widget))
            out << QVariantMap{{QStringLiteral("id"), p.id}, {QStringLiteral("widget"), p.widget},
                               {QStringLiteral("file"), z->file}, {QStringLiteral("screen"), p.screen},
                               {QStringLiteral("x"), p.x}, {QStringLiteral("y"), p.y}, {QStringLiteral("menu"), z->menu}};
    return out;
}

QVariantList Host::catalog() const
{
    QVariantList out;
    auto entry = [this](const QString &widget, const QString &kind, const QString &icon, const QStringList &reads,
                        const QStringList &online, bool bar, QSize size, const QString &readsWords = {}) {
        return QVariantMap{{QStringLiteral("widget"), widget}, {QStringLiteral("title"), titleOf(widget)}, {QStringLiteral("kind"), kind},
                           {QStringLiteral("readsWords"), readsWords},
                           {QStringLiteral("icon"), icon}, {QStringLiteral("reads"), reads}, {QStringLiteral("online"), online},
                           {QStringLiteral("bar"), bar}, {QStringLiteral("placed"), m_store.countOf(widget)},
                           {QStringLiteral("w"), size.width()}, {QStringLiteral("h"), size.height()}};
    };
    for (const ZirahWidget &z : zirahWidgets())
        out << entry(z.id, QStringLiteral("zirah"), z.icon, z.reads, {}, false, {z.w, z.h}, tr(z.readsWords.toUtf8().constData()));
    auto fromDir = [&](const QString &widget, const QString &kind, QStringList reads, QStringList online) {
        QFile f(dirOf(widget) + QStringLiteral("/widget.qml"));
        if (!f.open(QIODevice::ReadOnly)) return;
        const QString qml = QString::fromUtf8(f.read(256 * 1024));
        if (kind == QLatin1String("own")) {
            const zwidget::Lists l = zwidget::scan(qml);
            reads = l.reads;
            online = l.online;
        }
        out << entry(widget, kind, QString::fromLatin1(OwnD), reads, online, zwidget::hasBarItem(qml) || zwidget::hasTile(qml), {300, 206});
    };
    if (QFileInfo(Store::ownDir()).isDir())
        for (const QString &name : QDir(Store::ownDir()).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
            if (zwidget::isFolderName(name)) fromDir(QStringLiteral("own/") + name, QStringLiteral("own"), {}, {});
    for (auto it = m_store.added.begin(); it != m_store.added.end(); ++it)
        if (!dirOf(it.key()).isEmpty()) fromDir(it.key(), QStringLiteral("shared"), it->reads, it->online);
    return out;
}

QString Host::list() const
{
    QJsonArray a;
    for (const QVariant &v : catalog()) {
        QVariantMap m = v.toMap();
        m.remove(QStringLiteral("icon"));
        m.remove(QStringLiteral("w"));
        m.remove(QStringLiteral("h"));
        a << QJsonObject::fromVariantMap(m);
    }
    return QString::fromUtf8(QJsonDocument(a).toJson(QJsonDocument::Compact));
}

void Host::setScripts(bool on)
{
    if (m_store.scripts == on) return;
    m_store.scripts = on;
    m_scripts->setOn(on);
    saveAndTell();
}

void Host::setLook(const QVariantMap &look)
{
    if (look == m_look) return;
    m_look = look;
    WidgetFeed::instance()->setLook(look);   // Zirah's own, drawn here
    for (WalledWidget *w : std::as_const(m_walled))
        if (w) w->look(look);
}

void Host::setFeed(const QVariantMap &all)
{
    m_feed = all;
    for (WalledWidget *w : std::as_const(m_walled))
        if (w) w->feed(all);
}

// ---------------------------------------------------------------------------
// The sheet and the card

void Host::openSheet()
{
    m_sheetScreen = primaryScreen();
    m_sheetOpen = true;
    emit sheetChanged();
}

void Host::closeSheet()
{
    if (!m_sheetOpen && m_card.isEmpty()) return;
    m_sheetOpen = false;
    m_card.clear();
    m_cardPath.clear();
    emit cardChanged();
    emit sheetChanged();
}

void Host::addFile(const QString &path)
{
    zwidget::Package p;
    QString why;
    const QString name = QFileInfo(path).fileName().left(80);
    if (!zwidget::readFile(path, &p, &why)) {
        m_card = {{QStringLiteral("error"), why}, {QStringLiteral("file"), name}};
        m_cardPath.clear();
    } else {
        QVariantList keys;
        for (const zirah::widgetnet::KeySpec &k : zirah::widgetnet::parseKeys(p.keys, p.online))
            keys << QVariantMap{{QStringLiteral("host"), k.host}, {QStringLiteral("how"), int(k.how)}, {QStringLiteral("name"), k.name},
                                {QStringLiteral("link"), k.link}, {QStringLiteral("spec"), k.text()}};
        m_card = {{QStringLiteral("title"), p.title}, {QStringLiteral("file"), name}, {QStringLiteral("reads"), p.reads},
                  {QStringLiteral("online"), p.online}, {QStringLiteral("keys"), keys}, {QStringLiteral("keyList"), p.keys},
                  {QStringLiteral("bar"), zwidget::hasBarItem(QString::fromUtf8(p.files.value(QStringLiteral("widget.qml"))))
                                          || zwidget::hasTile(QString::fromUtf8(p.files.value(QStringLiteral("widget.qml"))))}};
        m_cardPath = path;
    }
    emit cardChanged();
    if (!m_sheetOpen) openSheet();
}

void Host::cancelAdd()
{
    m_card.clear();
    m_cardPath.clear();
    emit cardChanged();
}

void Host::confirmAdd(const QStringList &keys)
{
    if (m_cardPath.isEmpty()) return cancelAdd();
    zwidget::Package p;
    QString why;
    // Read again: what is added is what the card showed, or nothing
    if (!zwidget::readFile(m_cardPath, &p, &why) || p.title != m_card.value(QStringLiteral("title")).toString()
        || p.reads != m_card.value(QStringLiteral("reads")).toStringList() || p.online != m_card.value(QStringLiteral("online")).toStringList()
        || p.keys != m_card.value(QStringLiteral("keyList")).toStringList()) {
        m_card = {{QStringLiteral("error"), why.isEmpty() ? tr("The file changed after it was opened. Open it again.") : why},
                  {QStringLiteral("file"), m_card.value(QStringLiteral("file"))}};
        m_cardPath.clear();
        emit cardChanged();
        return;
    }
    // Its own folder; another widget's name is never taken over
    const QString base = zwidget::folderName(p.title).left(36);
    QString name = base;
    for (int n = 2; QFileInfo::exists(Store::sharedDir() + u'/' + name) || m_store.added.contains(QStringLiteral("shared/") + name); ++n)
        name = base + u'-' + QString::number(n);
    if (!zwidget::unpack(p, Store::sharedDir() + u'/' + name, &why)) {
        m_card = {{QStringLiteral("error"), why}, {QStringLiteral("file"), m_card.value(QStringLiteral("file"))}};
        m_cardPath.clear();
        emit cardChanged();
        return;
    }
    const QString widget = QStringLiteral("shared/") + name;
    m_store.added.insert(widget, Added{p.title, p.reads, p.online, p.keys, QFileInfo(m_cardPath).fileName().left(120),
                                       QDate::currentDate().toString(Qt::ISODate)});
    // A name used before: nothing of the old one's keys. It had its own id
    // in the keyring; this one gets a new one (its items never match the old)
    forgetKeys(widget);
    const QString keyId = keyIdOf(widget, true);
    m_store.save();
    // The keys pasted in the card, into the keyring (before it starts: the
    // keyring answers in order, so its courier finds them)
    const QList<zirah::widgetnet::KeySpec> specs = zirah::widgetnet::parseKeys(p.keys, p.online);
    for (qsizetype i = 0; i < specs.size() && i < keys.size(); ++i) {
        QByteArray key = zirah::widgetnet::cleanKey(keys.at(i));
        if (key.isEmpty()) continue;
        const QString host = specs.at(i).host, ending = zirah::widgetnet::endingOf(key);
        m_keyBox->put(widget, keyId, host, tr("Widget key: %1 (%2)").arg(p.title, host), key,
                      [this, widget, host, ending](bool ok) { keyKept(widget, host, ending, ok); });
        wipe(key);
    }
    m_card.clear();
    m_cardPath.clear();
    emit cardChanged();
    place(widget);
}

void Host::openControlPanel()
{
    closeSheet();
    zirah::launchApp(QStringLiteral("org.zirah.ControlPanel"), {QStringLiteral("--page"), QStringLiteral("widgets")});
}

// ---------------------------------------------------------------------------

WidgetsBus::WidgetsBus(Host *host) : QObject(host), m_host(host)
{
    connect(host, &Host::changed, this, &WidgetsBus::Changed);
}

void WidgetsBus::ShowSheet() { m_host->openSheet(); }
void WidgetsBus::AddFile(const QString &path) { m_host->addFile(path); }
void WidgetsBus::Place(const QString &widget) { m_host->place(widget); }
void WidgetsBus::Remove(const QString &widget) { m_host->remove(widget); }
QString WidgetsBus::List() { return m_host->list(); }
void WidgetsBus::SetScripts(bool on) { m_host->setScripts(on); }
namespace {
// The pid a process descriptor refers to now, -1 once that process ended
long pidOfPidfd(int pidfd)
{
    QFile info(QStringLiteral("/proc/self/fdinfo/%1").arg(pidfd));
    if (!info.open(QIODevice::ReadOnly)) return -1;
    for (const QByteArray &line : info.read(4096).split('\n'))
        if (line.startsWith("Pid:")) return line.mid(4).trimmed().toLong();
    return -1;
}
}

bool WidgetsBus::fromControlPanel()
{
    if (!calledFromDBus()) return false;
    // The caller's process as the bus knows it, with its process descriptor
    // where the bus gives one (taken when it connected): a pid used again by
    // another process meanwhile doesn't pass (as src/common/protectedcaller.cpp)
    QDBusMessage ask = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                                      QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetConnectionCredentials"));
    ask << message().service();
    const QDBusMessage reply = connection().call(ask, QDBus::Block, 5000);
    uint pid = 0;
    QDBusUnixFileDescriptor desc;   // (closed when it goes)
    if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
        const QVariantMap creds = qdbus_cast<QVariantMap>(reply.arguments().constFirst());
        pid = creds.value(QStringLiteral("ProcessID")).toUInt();
        const QVariant fd = creds.value(QStringLiteral("ProcessFD"));
        if (fd.isValid()) desc = qdbus_cast<QDBusUnixFileDescriptor>(fd);
    }
    int pidfd = desc.isValid() ? desc.fileDescriptor() : -1, own = -1;
    if (pid != 0 && pidfd < 0) pidfd = own = int(::syscall(SYS_pidfd_open, pid_t(pid), 0));
    bool ok = pid != 0 && pidfd >= 0 && pidOfPidfd(pidfd) == long(pid);
    ok = ok && zirah_trust::runs(pid_t(pid), kControlPanel) && zirah_trust::distrust(pid_t(pid), kControlPanel).empty();
    ok = ok && pidOfPidfd(pidfd) == long(pid);   // (still that very process after /proc was read)
    if (own >= 0) ::close(own);
    if (ok) return true;
    sendErrorReply(QDBusError::AccessDenied, QStringLiteral("A widget’s keys are Control Panel’s to use."));
    return false;
}

QString WidgetsBus::Keys(const QString &widget)
{
    return fromControlPanel() ? m_host->keysOf(widget) : QString();
}

void WidgetsBus::AskKey(const QString &widget, const QString &host)
{
    if (fromControlPanel()) m_host->askKey(widget, host);
}

void WidgetsBus::RemoveKey(const QString &widget, const QString &host)
{
    if (fromControlPanel()) m_host->removeKey(widget, host);
}

QDBusUnixFileDescriptor WidgetsBus::PreviewCourier(const QString &widget)
{
    if (!fromControlPanel()) return {};
    const int fd = m_host->previewCourier(widget);
    if (fd < 0) return {};
    QDBusUnixFileDescriptor out(fd);   // (a copy of it)
    ::close(fd);
    return out;
}

} // namespace zirah::widgets
