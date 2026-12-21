#include "children.h"
#include "store.h"
#include "zwidget.h"

#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <csignal>
#include <sys/prctl.h>

namespace zirah::widgets {

QString walledProgram()
{
    const QString dev = qEnvironmentVariable("ZIRAH_WIDGET_WALLED");
    if (!dev.isEmpty() && QFileInfo(dev).isExecutable()) return dev;
    return QStringLiteral("/usr/libexec/zirah/zirah-widget-walled");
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
    if (m_process) {
        m_process->disconnect(this);
        m_process->closeWriteChannel();   // it ends when its stdin does
        if (!m_process->waitForFinished(800)) m_process->kill();
    }
}

void WalledWidget::launch()
{
    if (m_process || m_quitting) return;
    const QString program = walledProgram();
    if (!QFileInfo(program).isExecutable()) {
        qWarning("zirah-widgets: no %s; %s isn't shown", qPrintable(program), qPrintable(m_setup.placement));
        return;
    }
    auto *p = new QProcess(this);
    startWalled(p);
    QStringList args{QStringLiteral("--widget"), m_setup.dir, QStringLiteral("--id"), m_setup.placement,
                     QStringLiteral("--screen"), m_setup.screen, QStringLiteral("--x"), QString::number(m_setup.x),
                     QStringLiteral("--y"), QString::number(m_setup.y)};
    if (!m_setup.reads.isEmpty()) args << QStringLiteral("--reads") << m_setup.reads.join(u',');
    if (!m_setup.online.isEmpty()) args << QStringLiteral("--online") << m_setup.online.join(u',');
    p->setProgram(program);
    p->setArguments(args);
    connect(p, &QProcess::readyReadStandardOutput, this, [this, p] {
        for (const QByteArray &line : m_lines.take(p->readAllStandardOutput())) take(line);
    });
    connect(p, &QProcess::started, this, [this] {
        if (!m_lastLook.isEmpty()) send(m_lastLook);
        if (!m_lastFeed.isEmpty()) send(m_lastFeed);
    });
    connect(p, &QProcess::finished, this, &WalledWidget::ended);
    connect(p, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) ended(); });
    m_process = p;
    p->start(QIODevice::ReadWrite);
}

void WalledWidget::ended()
{
    if (!m_process) return;
    m_process->deleteLater();
    m_process = nullptr;
    m_lines = LineReader();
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
