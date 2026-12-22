#include "plugins.h"
#include "pluginitems.h"
#include "shell.h"

#include <QDateTime>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTimer>

namespace
{
PluginHost *s_instance = nullptr;

QString hostProgram()
{
    // A development build may point at its own host; the installed one otherwise
    const QString dev = qEnvironmentVariable("ZIRAH_WIDGETS_HOST");
    if (!dev.isEmpty() && QFileInfo(dev).isExecutable()) return dev;
    return QStringLiteral("/usr/libexec/zirah/zirah-widgets");
}
}

PluginHost::PluginHost(QObject *parent) : QObject(parent)
{
    s_instance = this;
    m_restart = new QTimer(this);
    m_restart->setSingleShot(true);
    connect(m_restart, &QTimer::timeout, this, &PluginHost::launch);
    m_second.start();
    // The shell's pictures (main.cpp): a plugin's item and tile, made up
    if (!qEnvironmentVariableIsEmpty("ZIRAH_SHELL_PICTURE")) loadPictureSamples();
}

PluginHost::~PluginHost()
{
    if (s_instance == this) s_instance = nullptr;
    if (m_process) {
        m_process->disconnect(this);
        m_process->closeWriteChannel();   // the host ends when its stdin does
        if (!m_process->waitForFinished(1500)) m_process->kill();
    }
}

PluginHost *PluginHost::instance() { return s_instance; }

PluginHost *PluginHost::create(QQmlEngine *, QJSEngine *)
{
    if (!s_instance) new PluginHost(nullptr);
    QQmlEngine::setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    return s_instance;
}

bool PluginHost::running() const { return m_process && m_process->state() == QProcess::Running; }

QVariantList PluginHost::tiles() const
{
    QVariantList out;
    for (const QVariantMap &t : m_tiles) out << t;
    return out;
}

void PluginHost::start()
{
    if (m_wanted || !qEnvironmentVariableIsEmpty("ZIRAH_SHELL_PICTURE")) return;
    m_wanted = true;
    launch();
}

void PluginHost::launch()
{
    if (m_process) return;
    const QString program = hostProgram();
    if (!QFileInfo(program).isExecutable()) {
        qInfo("zirah-shell: no widget host (%s)", qPrintable(program));
        return;
    }
    m_process = new QProcess(this);
    m_process->setProgram(program);
    // Its log goes where the shell's goes; its stdout is only for the lines below
    m_process->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    // Nothing of the shell's: no descriptor (the compositor's sockets), not the
    // group it keeps (exec gives that up too), no signal handling of its own
    QProcess::UnixProcessParameters params;
    params.flags = QProcess::UnixProcessFlag::CloseFileDescriptors | QProcess::UnixProcessFlag::ResetIds
                 | QProcess::UnixProcessFlag::ResetSignalHandlers | QProcess::UnixProcessFlag::IgnoreSigPipe;
    params.lowestFileDescriptorToClose = 3;
    m_process->setUnixProcessParameters(params);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    for (const QString &key : env.keys())
        if (key.startsWith(QLatin1String("ZIRAH_SHELL")) || key.startsWith(QLatin1String("QT_WAYLAND_SHELL"))
            || key == QLatin1String("QT_QUICK_BACKEND") || key == QLatin1String("QT_QPA_PLATFORM")
            || key.startsWith(QLatin1String("LD_")) || key == QLatin1String("QML_IMPORT_PATH")
            || key == QLatin1String("QML2_IMPORT_PATH") || key == QLatin1String("QT_PLUGIN_PATH"))
            env.remove(key);
    env.insert(QStringLiteral("ZIRAH_WIDGETS_FROM_SHELL"), QStringLiteral("1"));
    m_process->setProcessEnvironment(env);
    connect(m_process, &QProcess::readyReadStandardOutput, this, &PluginHost::readLines);
    connect(m_process, &QProcess::finished, this, &PluginHost::ended);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) ended();
    });
    m_process->start(QIODevice::ReadWrite);
    emit runningChanged();
}

void PluginHost::ended()
{
    if (!m_process) return;
    m_process->deleteLater();
    m_process = nullptr;
    m_buffer.clear();
    forgetAll();
    emit runningChanged();
    if (!m_wanted) return;
    // Again after 2 s, 10 s, then a minute; not after 5 ends within 5 minutes
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    m_ends << now;
    while (!m_ends.isEmpty() && now - m_ends.first() > 5 * 60 * 1000) m_ends.removeFirst();
    if (m_ends.size() >= 5) {
        qWarning("zirah-shell: the widget host ended 5 times in 5 minutes; not starting it again");
        return;
    }
    const int wait = m_ends.size() <= 1 ? 2000 : m_ends.size() == 2 ? 10000 : 60000;
    m_restart->start(wait);
}

void PluginHost::forgetAll()
{
    const bool hadItems = !m_items.isEmpty(), hadTiles = !m_tiles.isEmpty();
    m_items.clear();
    m_order.clear();
    m_tiles.clear();
    if (hadItems) emit itemsChanged();
    if (hadTiles) emit tilesChanged();
}

void PluginHost::readLines()
{
    if (!m_process) return;
    m_buffer += m_process->readAllStandardOutput();
    // A line longer than 8 KB is thrown away whole
    for (;;) {
        const int nl = m_buffer.indexOf('\n');
        if (nl < 0) {
            if (m_buffer.size() > 8192) m_buffer.clear();
            return;
        }
        const QByteArray line = m_buffer.left(nl);
        m_buffer.remove(0, nl + 1);
        if (m_second.elapsed() >= 1000) {
            m_second.restart();
            m_linesThisSecond = 0;
        }
        if (++m_linesThisSecond > 20) continue;   // at most 20 lines a second
        take(line);
    }
}

void PluginHost::take(const QByteArray &line)
{
    zirah::pluginitems::Line l;
    QString why;
    if (!zirah::pluginitems::read(line, &l, &why)) {
        qInfo("zirah-shell: a line from the widget host was dropped: %s", qPrintable(why));
        return;
    }
    const QString barId = QStringLiteral("plugin:") + l.id;
    if (l.kind == QLatin1String("gone")) {
        if (l.goneKind == QLatin1String("item") && m_items.remove(barId)) {
            m_order.removeAll(barId);
            emit itemsChanged();
        }
        if (l.goneKind == QLatin1String("tile")) {
            for (int i = 0; i < m_tiles.size(); ++i)
                if (m_tiles.at(i).value(QStringLiteral("id")) == l.id) {
                    m_tiles.removeAt(i);
                    emit tilesChanged();
                    break;
                }
        }
        return;
    }
    if (l.kind == QLatin1String("item")) {
        if (!m_items.contains(barId)) {
            if (m_items.size() >= 20) return;
            m_order << barId;
        }
        if (m_items.value(barId).toMap() == l.value) return;
        m_items.insert(barId, l.value);
        m_names.insert(barId, l.value.value(QStringLiteral("from")));
        m_symbols.insert(barId, l.value.value(QStringLiteral("symbol")));
        emit itemsChanged();
        return;
    }
    for (QVariantMap &t : m_tiles)
        if (t.value(QStringLiteral("id")) == l.id) {
            if (t == l.value) return;
            t = l.value;
            emit tilesChanged();
            return;
        }
    if (m_tiles.size() >= 8) return;
    m_tiles << l.value;
    emit tilesChanged();
}

void PluginHost::send(const QVariantMap &line)
{
    if (!running()) return;
    m_process->write(QJsonDocument(QJsonObject::fromVariantMap(line)).toJson(QJsonDocument::Compact) + '\n');
}

void PluginHost::pick(const QString &barId, const QString &row)
{
    if (!m_items.contains(barId)) return;
    send({{"t", "row"}, {"id", barId.mid(7)}, {"row", row.left(40)}});
}

void PluginHost::clickTile(const QString &id)
{
    for (const QVariantMap &t : m_tiles)
        if (t.value(QStringLiteral("id")) == id) send({{"t", "tile"}, {"id", id}});
}

void PluginHost::showSheet()
{
    if (running()) {
        send({{"t", "sheet"}});
        return;
    }
    // Not started by this shell (a development session): the running host, if any
    QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(
        QStringLiteral("org.zirah.Widgets"), QStringLiteral("/org/zirah/Widgets"), QStringLiteral("org.zirah.Widgets"), QStringLiteral("ShowSheet")));
}

void PluginHost::openSettings()
{
    if (ShellController *shell = ShellController::instance()) {
        shell->closePanels();
        shell->openSettingsPage(QStringLiteral("widgets"));
    }
}

void PluginHost::loadPictureSamples()
{
    const QString which = qEnvironmentVariable("ZIRAH_SHELL_PICTURE_PLUGINS");
    if (which.isEmpty()) return;
    take(R"({"t":"item","id":"own/pomodoro","from":"Pomodoro","symbol":"tomato","text":"18:42","head":"Pomodoro",)"
         R"("sub":"18 minutes 42 seconds of focus left","rows":[{"name":"pause","label":"Pause","symbol":"pause"},)"
         R"({"name":"skip","label":"Skip to the break","symbol":"skip"},{"line":true},)"
         R"({"name":"m25","label":"25 minutes","radio":true,"on":true},{"name":"m50","label":"50 minutes","radio":true}]})");
    take(R"({"t":"tile","id":"own/pomodoro","from":"Pomodoro","symbol":"tomato","text":"Focus","sub":"18:42","on":true})");
    take(R"({"t":"item","id":"script/cpu.5s.sh","from":"cpu.5s.sh","symbol":"chart","text":"CPU 14%","rows":[{"name":"Top","label":"Top"}]})");
    if (qEnvironmentVariable("ZIRAH_SHELL_PICTURE_OPEN") == QLatin1String("pluginmenu")) m_menuFor = QStringLiteral("plugin:own/pomodoro");
}
