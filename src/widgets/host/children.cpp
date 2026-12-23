#include "children.h"
#include "store.h"
#include "zwidget.h"

#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include "keybox.h"

#include <QJsonArray>

#include <csignal>
#include <fcntl.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifndef CLOSE_RANGE_CLOEXEC
#define CLOSE_RANGE_CLOEXEC (1U << 2)
#endif

namespace zirah::widgets {

// (another program in their place only in a build made with
// -DZIRAH_WIDGETS_DEV_PROGRAMS: the courier is handed the person's keys)
QString walledProgram()
{
#ifdef ZIRAH_WIDGETS_DEV_PROGRAMS
    const QString dev = qEnvironmentVariable("ZIRAH_WIDGET_WALLED");
    if (!dev.isEmpty() && QFileInfo(dev).isExecutable()) return dev;
#endif
    return QStringLiteral("/usr/libexec/zirah/zirah-widget-walled");
}

QString courierProgram()
{
#ifdef ZIRAH_WIDGETS_DEV_PROGRAMS
    const QString dev = qEnvironmentVariable("ZIRAH_WIDGET_NET");
    if (!dev.isEmpty() && QFileInfo(dev).isExecutable()) return dev;
#endif
    return QStringLiteral("/usr/libexec/zirah/zirah-widget-net");
}

QProcessEnvironment childEnvironment()
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    for (const QString &key : env.keys())
        if (key.startsWith(QLatin1String("LD_")) || key == QLatin1String("QML_IMPORT_PATH") || key == QLatin1String("QML2_IMPORT_PATH")
            || key == QLatin1String("QT_PLUGIN_PATH") || key == QLatin1String("QT_QPA_PLATFORM_PLUGIN_PATH")
            || key.startsWith(QLatin1String("ZIRAH_WIDGETS")) || key == QLatin1String("DBUS_SESSION_BUS_ADDRESS")
            || key == QLatin1String("SSH_AUTH_SOCK") || key == QLatin1String("GNUPGHOME"))
            env.remove(key);
    return env;
}

namespace {
// Every descriptor but 0–2 closed, the host's signal handling not kept, and
// gone when the host is
void startWalled(QProcess *p)
{
    QProcess::UnixProcessParameters params;
    params.flags = QProcess::UnixProcessFlag::CloseFileDescriptors | QProcess::UnixProcessFlag::ResetSignalHandlers
                 | QProcess::UnixProcessFlag::IgnoreSigPipe;
    params.lowestFileDescriptorToClose = 3;
    p->setUnixProcessParameters(params);
    p->setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGKILL); });
    p->setProcessEnvironment(childEnvironment());
    p->setProcessChannelMode(QProcess::ForwardedErrorChannel);
}

} // namespace

// As startWalled, with fd as descriptor 3. Qt's own CloseFileDescriptors
// isn't used: whether it runs before or after the modifier isn't promised,
// so the modifier does it (marks every descriptor above 3 close-on-exec)
void startWithSocket(QProcess *p, int fd)
{
    QProcess::UnixProcessParameters params;
    params.flags = QProcess::UnixProcessFlag::ResetSignalHandlers | QProcess::UnixProcessFlag::IgnoreSigPipe;
    p->setUnixProcessParameters(params);
    p->setChildProcessModifier([fd] {
        ::prctl(PR_SET_PDEATHSIG, SIGKILL);
        if (fd == 3) {
            if (::fcntl(3, F_SETFD, 0) != 0) ::_exit(127);
        } else if (::dup2(fd, 3) != 3) {
            ::_exit(127);
        }
        // Nothing of the host's (its keyring connection, its bus) goes along
        if (::syscall(SYS_close_range, 4U, ~0U, CLOSE_RANGE_CLOEXEC) != 0) ::_exit(127);
    });
    p->setProcessEnvironment(childEnvironment());
    p->setProcessChannelMode(QProcess::ForwardedErrorChannel);
}

namespace {
QByteArray jsonLine(const QVariantMap &m)
{
    return QJsonDocument(QJsonObject::fromVariantMap(m)).toJson(QJsonDocument::Compact) + '\n';
}
} // namespace

QList<QByteArray> LineReader::take(const QByteArray &more)
{
    QList<QByteArray> out;
    m_buffer += more;
    if (!m_second.isValid()) m_second.start();
    for (;;) {
        const qsizetype nl = m_buffer.indexOf('\n');
        if (nl < 0) {
            if (m_buffer.size() > 8192) m_buffer.clear();   // a line too long is dropped whole
            break;
        }
        const QByteArray line = m_buffer.left(nl);
        m_buffer.remove(0, nl + 1);
        if (m_second.elapsed() >= 1000) {
            m_second.restart();
            m_count = 0;
        }
        if (line.size() > 8192 || ++m_count > 20) continue;
        out << line;
    }
    return out;
}

// ---------------------------------------------------------------------------

WalledWidget::WalledWidget(const Setup &s, QObject *parent) : QObject(parent), m_setup(s)
{
    m_restart.setSingleShot(true);
    connect(&m_restart, &QTimer::timeout, this, &WalledWidget::launch);
    launch();
}

WalledWidget::~WalledWidget()
{
    m_quitting = true;
    for (QProcess *p : {m_process.data(), m_courier.data()}) {
        if (!p) continue;
        p->disconnect(this);
        p->closeWriteChannel();   // it ends when its stdin does
        if (!p->waitForFinished(800)) p->kill();
    }
    wipe(m_keysLine);
}

void WalledWidget::launch()
{
    if (m_process || m_quitting) return;
    const QString program = walledProgram();
    if (!QFileInfo(program).isExecutable()) {
        qWarning("zirah-widgets: no %s; %s isn't shown", qPrintable(program), qPrintable(m_setup.placement));
        return;
    }
    // With keys: its courier first, the two joined by a socket
    int pair[2] = {-1, -1};
    if (hasKeys()) {
        const QString net = courierProgram();
        if (!QFileInfo(net).isExecutable() || ::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair) != 0) {
            qWarning("zirah-widgets: no courier for %s; it isn't shown", qPrintable(m_setup.placement));
            return;
        }
        auto *c = new QProcess(this);
        startWithSocket(c, pair[1]);
        QStringList keyHosts;
        for (const auto &k : std::as_const(m_setup.keys)) keyHosts << k.host;
        c->setProgram(net);
        c->setArguments({QStringLiteral("--online"), m_setup.online.join(u','), QStringLiteral("--keys"), keyHosts.join(u',')});
        connect(c, &QProcess::readyReadStandardOutput, this, [this, c] {
            for (const QByteArray &line : m_courierLines.take(c->readAllStandardOutput())) fromCourier(line);
        });
        connect(c, &QProcess::started, this, &WalledWidget::sendKeys);
        // The courier gone: its widget too (and both start again)
        connect(c, &QProcess::finished, this, [this] { if (m_process) m_process->kill(); });
        connect(c, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart && m_process) m_process->kill();
        });
        m_courier = c;
        c->start(QIODevice::ReadWrite);
        ::close(pair[1]);
    }
    auto *p = new QProcess(this);
    if (hasKeys()) startWithSocket(p, pair[0]);
    else startWalled(p);
    QStringList args{QStringLiteral("--widget"), m_setup.dir, QStringLiteral("--id"), m_setup.placement,
                     QStringLiteral("--screen"), m_setup.screen, QStringLiteral("--x"), QString::number(m_setup.x),
                     QStringLiteral("--y"), QString::number(m_setup.y)};
    if (!m_setup.reads.isEmpty()) args << QStringLiteral("--reads") << m_setup.reads.join(u',');
    if (!m_setup.online.isEmpty()) args << QStringLiteral("--online") << m_setup.online.join(u',');
    if (hasKeys()) args << QStringLiteral("--courier");
    p->setProgram(program);
    p->setArguments(args);
    connect(p, &QProcess::readyReadStandardOutput, this, [this, p] {
        for (const QByteArray &line : m_lines.take(p->readAllStandardOutput())) take(line);
    });
    connect(p, &QProcess::started, this, [this] {
        if (!m_lastLook.isEmpty()) send(m_lastLook);
        if (!m_lastFeed.isEmpty()) send(m_lastFeed);
        if (!m_lastKey.isEmpty()) send(m_lastKey);
    });
    connect(p, &QProcess::finished, this, &WalledWidget::ended);
    connect(p, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) ended(); });
    m_process = p;
    p->start(QIODevice::ReadWrite);
    if (pair[0] >= 0) ::close(pair[0]);
}

void WalledWidget::setKeys(const QList<QPair<zirah::widgetnet::KeySpec, QByteArray>> &keys)
{
    using zirah::widgetnet::KeySpec;
    QJsonArray list;
    for (const auto &k : keys) {
        const QString how = k.first.how == KeySpec::Bearer ? QStringLiteral("bearer") : k.first.how == KeySpec::Query ? QStringLiteral("query")
                                                                                                                    : QStringLiteral("header");
        list << QJsonObject{{QStringLiteral("host"), k.first.host}, {QStringLiteral("how"), how}, {QStringLiteral("name"), k.first.name},
                            {QStringLiteral("key"), QString::fromLatin1(k.second)}};
    }
    wipe(m_keysLine);
    m_keysLine = QJsonDocument(QJsonObject{{QStringLiteral("t"), QStringLiteral("keys")}, {QStringLiteral("keys"), list}}).toJson(QJsonDocument::Compact) + '\n';
    sendKeys();
}

void WalledWidget::sendKeys()
{
    if (m_courier && m_courier->state() == QProcess::Running && !m_keysLine.isEmpty()) m_courier->write(m_keysLine);
}

void WalledWidget::keyState(const QString &state, const QString &host)
{
    const QString s = state.isEmpty() ? QStringLiteral("ok") : state;
    const QVariantMap line{{QStringLiteral("t"), QStringLiteral("key")}, {QStringLiteral("state"), s}, {QStringLiteral("host"), host}};
    if (line == m_lastKey) return;
    m_lastKey = line;
    send(line);
}

void WalledWidget::fromCourier(const QByteArray &line)
{
    const QJsonObject o = QJsonDocument::fromJson(line).object();
    const QString t = o.value(QStringLiteral("t")).toString(), host = o.value(QStringLiteral("host")).toString();
    // Only a site of its own keys
    if (std::none_of(m_setup.keys.begin(), m_setup.keys.end(), [&host](const zirah::widgetnet::KeySpec &k) { return k.host == host; })) return;
    if (t == QLatin1String("used")) {
        emit keyUsed(m_setup.widget, host, qBound(0, o.value(QStringLiteral("status")).toInt(), 999));
    } else if (t == QLatin1String("needs")) {
        const QString why = o.value(QStringLiteral("why")).toString();
        if (why == QLatin1String("missing") || why == QLatin1String("refused")) emit keyNeeded(m_setup.widget, host, why);
    }
}

void WalledWidget::ended()
{
    if (!m_process) return;
    m_process->deleteLater();
    m_process = nullptr;
    m_lines = LineReader();
    if (m_courier) {
        // (it ends with its stdin, and with its widget's socket)
        QProcess *c = m_courier;
        m_courier = nullptr;
        c->disconnect(this);
        if (c->state() == QProcess::NotRunning) {
            c->deleteLater();
        } else {
            c->closeWriteChannel();
            QTimer::singleShot(1000, c, [c] { c->kill(); });
            connect(c, &QProcess::finished, c, &QObject::deleteLater);
        }
        m_courierLines = LineReader();
    }
    if (m_hadItem) emit toShell({{QStringLiteral("t"), QStringLiteral("gone")}, {QStringLiteral("id"), m_setup.widget}, {QStringLiteral("kind"), QStringLiteral("item")}});
    if (m_hadTile) emit toShell({{QStringLiteral("t"), QStringLiteral("gone")}, {QStringLiteral("id"), m_setup.widget}, {QStringLiteral("kind"), QStringLiteral("tile")}});
    m_hadItem = m_hadTile = false;
    if (m_quitting) return;
    // Again after 2 s, 10 s, then a minute; not after 5 ends within 5 minutes
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    m_ends << now;
    while (!m_ends.isEmpty() && now - m_ends.first() > 5 * 60 * 1000) m_ends.removeFirst();
    if (m_ends.size() >= 5) {
        qWarning("zirah-widgets: %s ended 5 times in 5 minutes; not starting it again", qPrintable(m_setup.placement));
        return;
    }
    m_restart.start(m_ends.size() <= 1 ? 2000 : m_ends.size() == 2 ? 10000 : 60000);
}

void WalledWidget::send(const QVariantMap &line)
{
    if (m_process && m_process->state() == QProcess::Running) m_process->write(jsonLine(line));
}

void WalledWidget::feed(const QVariantMap &all)
{
    QVariantMap f{{QStringLiteral("t"), QStringLiteral("feed")}};
    for (const QString &r : m_setup.reads)
        if (all.contains(r)) f.insert(r, all.value(r));
    if (f.size() == 1 || f == m_lastFeed) return;
    m_lastFeed = f;
    send(f);
}

void WalledWidget::look(const QVariantMap &look)
{
    const QVariantMap l{{QStringLiteral("t"), QStringLiteral("look")}, {QStringLiteral("look"), look}};
    if (l == m_lastLook) return;
    m_lastLook = l;
    send(l);
}

void WalledWidget::take(const QByteArray &line)
{
    const QJsonDocument doc = QJsonDocument::fromJson(line);
    if (!doc.isObject()) return;
    QVariantMap m = doc.object().toVariantMap();
    const QString t = m.value(QStringLiteral("t")).toString();
    if (t == QLatin1String("item") || t == QLatin1String("tile")) {
        // Who it is comes from the host, never from the widget
        m.insert(QStringLiteral("id"), m_setup.widget);
        m.insert(QStringLiteral("from"), m_setup.title);
        (t == QLatin1String("item") ? m_hadItem : m_hadTile) = true;
        emit toShell(m);
    } else if (t == QLatin1String("gone")) {
        const QString kind = m.value(QStringLiteral("kind")).toString();
        if (kind != QLatin1String("item") && kind != QLatin1String("tile")) return;
        (kind == QLatin1String("item") ? m_hadItem : m_hadTile) = false;
        emit toShell({{QStringLiteral("t"), QStringLiteral("gone")}, {QStringLiteral("id"), m_setup.widget}, {QStringLiteral("kind"), kind}});
    } else if (t == QLatin1String("moved")) {
        static const QRegularExpression screenName(QStringLiteral("^[A-Za-z0-9._ -]{1,64}$"));
        const QString screen = m.value(QStringLiteral("screen")).toString();
        if (!screenName.match(screen).hasMatch()) return;
        const int x = qBound(0, m.value(QStringLiteral("x")).toInt(), 32000), y = qBound(0, m.value(QStringLiteral("y")).toInt(), 32000);
        m_setup.screen = screen;
        m_setup.x = x;
        m_setup.y = y;
        emit moved(m_setup.placement, screen, x, y);
    } else if (t == QLatin1String("remove")) {
        emit removeAsked(m_setup.placement);
    } else if (t == QLatin1String("askkey")) {
        if (hasKeys()) emit keyAsked(m_setup.widget);
    }
}

// ---------------------------------------------------------------------------

namespace {
const QRegularExpression &scriptName()
{
    // (lowercase: the bar's ids are; "script/" + this stays within 60)
    static const QRegularExpression re(QStringLiteral("^[a-z0-9][a-z0-9._-]{0,49}$"));
    return re;
}
} // namespace

BarScripts::BarScripts(QObject *parent) : QObject(parent)
{
    m_watch = new QFileSystemWatcher(this);
    connect(m_watch, &QFileSystemWatcher::directoryChanged, this, &BarScripts::rescan);
    // The folder may be made later; looked at again now and then
    auto *again = new QTimer(this);
    again->setInterval(30000);
    connect(again, &QTimer::timeout, this, &BarScripts::rescan);
    again->start();
}

int BarScripts::everyOf(const QString &file)
{
    static const QRegularExpression re(QStringLiteral("\\.(\\d{1,5})s(\\.|$)"));
    const auto m = re.match(file);
    if (!m.hasMatch()) return 10;
    return qBound(2, m.captured(1).toInt(), 86400);
}

QStringList BarScripts::files() const
{
    QStringList out;
    const QFileInfoList list = QDir(Store::scriptsDir()).entryInfoList(QDir::Files | QDir::Executable, QDir::Name);
    for (const QFileInfo &fi : list)
        if (scriptName().match(fi.fileName()).hasMatch() && !fi.isSymLink() && out.size() < 20) out << fi.fileName();
    return out;
}

void BarScripts::setOn(bool on)
{
    if (on == m_on) return;
    m_on = on;
    if (!on) {
        for (const QString &f : m_scripts.keys()) drop(f);
        if (!m_watch->directories().isEmpty()) m_watch->removePaths(m_watch->directories());
        return;
    }
    rescan();
}

void BarScripts::rescan()
{
    if (!m_on) return;
    if (m_watch->directories().isEmpty() && QFileInfo(Store::scriptsDir()).isDir()) m_watch->addPath(Store::scriptsDir());
    const QStringList now = files();
    for (const QString &f : m_scripts.keys())
        if (!now.contains(f)) drop(f);
    for (const QString &f : now) {
        if (m_scripts.contains(f)) continue;
        Script s;
        s.timer = new QTimer(this);
        s.timer->setInterval(everyOf(f) * 1000);
        connect(s.timer, &QTimer::timeout, this, [this, f] { run(f); });
        s.timer->start();
        m_scripts.insert(f, s);
        run(f);
    }
}

void BarScripts::drop(const QString &file)
{
    auto it = m_scripts.find(file);
    if (it == m_scripts.end()) return;
    if (it->timer) it->timer->deleteLater();
    if (it->process) {
        it->process->disconnect(this);
        it->process->kill();
        it->process->deleteLater();
    }
    const bool shown = it->shown;
    m_scripts.erase(it);
    if (shown) emit toShell({{QStringLiteral("t"), QStringLiteral("gone")}, {QStringLiteral("id"), QStringLiteral("script/") + file}, {QStringLiteral("kind"), QStringLiteral("item")}});
}

void BarScripts::pick(const QString &id, const QString &row)
{
    if (!id.startsWith(QLatin1String("script/"))) return;
    const QString file = id.mid(7);
    if (m_scripts.contains(file)) run(file, row.left(40));
}

void BarScripts::run(const QString &file, const QString &row)
{
    auto it = m_scripts.find(file);
    if (it == m_scripts.end()) return;
    if (it->process) {
        if (!row.isEmpty()) it->pending = row;   // after this run
        return;
    }
    auto *p = new QProcess(this);
    startWalled(p);
    QStringList args{QStringLiteral("--script"), QDir(Store::scriptsDir()).filePath(file)};
    if (!row.isEmpty()) args << QStringLiteral("--row") << row;
    p->setProgram(walledProgram());
    p->setArguments(args);
    p->setStandardInputFile(QProcess::nullDevice());
    it->process = p;
    // At most 5 seconds a run
    QTimer::singleShot(5000, p, [p] { if (p->state() != QProcess::NotRunning) p->kill(); });
    connect(p, &QProcess::finished, this, [this, p, file] {
        const QByteArray out = p->readAllStandardOutput().left(4096);
        p->deleteLater();
        auto s = m_scripts.find(file);
        if (s == m_scripts.end()) return;
        s->process = nullptr;
        const QVariantMap item = itemFrom(file, out);
        if (item.isEmpty()) {
            if (s->shown) emit toShell({{QStringLiteral("t"), QStringLiteral("gone")}, {QStringLiteral("id"), QStringLiteral("script/") + file}, {QStringLiteral("kind"), QStringLiteral("item")}});
            s->shown = false;
        } else {
            s->shown = true;
            emit toShell(item);
        }
        if (!s->pending.isEmpty()) {
            const QString again = s->pending;
            s->pending.clear();
            run(file, again);
        }
    });
    connect(p, &QProcess::errorOccurred, this, [this, p, file](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        if (auto s = m_scripts.find(file); s != m_scripts.end()) s->process = nullptr;
    });
    p->start(QIODevice::ReadOnly);
}

QVariantMap BarScripts::itemFrom(const QString &file, const QByteArray &output)
{
    const QStringList lines = QString::fromUtf8(output.left(4096)).split(u'\n');
    QString head;
    QVariantList rows;
    bool inRows = false;
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line == QLatin1String("---")) {
            if (inRows && !rows.isEmpty()) rows << QVariantMap{{QStringLiteral("line"), true}};
            inRows = true;
            continue;
        }
        if (line.isEmpty()) continue;
        if (!inRows) {
            if (head.isEmpty()) head = line;
            continue;
        }
        if (rows.size() < 24) rows << QVariantMap{{QStringLiteral("name"), line.left(40)}, {QStringLiteral("label"), line.left(40)}};
    }
    // (a line twice, or at the end, says nothing)
    for (qsizetype i = rows.size() - 1; i >= 0; --i)
        if (rows[i].toMap().contains(QStringLiteral("line")) && (i == rows.size() - 1 || rows[i + 1].toMap().contains(QStringLiteral("line")))) rows.removeAt(i);
    if (head.isEmpty()) return {};
    QString symbol;
    static const QRegularExpression sym(QStringLiteral("^:([a-z-]{1,20}):\\s*"));
    if (const auto m = sym.match(head); m.hasMatch()) {
        symbol = m.captured(1);
        head = head.mid(m.capturedEnd());
    }
    QVariantMap item{{QStringLiteral("t"), QStringLiteral("item")}, {QStringLiteral("id"), QStringLiteral("script/") + file},
                     {QStringLiteral("from"), file}, {QStringLiteral("text"), head.left(60)}, {QStringLiteral("rows"), rows}};
    if (!symbol.isEmpty()) item.insert(QStringLiteral("symbol"), symbol);
    return item;
}

} // namespace zirah::widgets
