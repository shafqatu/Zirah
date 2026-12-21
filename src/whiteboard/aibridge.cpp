#include "aibridge.h"

#include "aitools.h"
#include "board.h"
#include "canvas.h"
#include "policy.h"

#include <QBuffer>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QStandardPaths>

#include <unistd.h>

namespace Wb
{
AiBridge::AiBridge(Board *board, QObject *parent) : QObject(parent), m_board(board)
{
    // The bot's sign stays a few seconds after its last change, then fades
    m_fade.setSingleShot(true);
    m_fade.setInterval(qEnvironmentVariableIntValue("WB_AI_FADE_MS") > 0 ? qEnvironmentVariableIntValue("WB_AI_FADE_MS") : 4000);
    connect(&m_fade, &QTimer::timeout, this, [this] {
        m_editing = false;
        m_glow.clear();
        emit activityChanged();
    });
    connect(Policy::instance(), &Policy::changed, this, [this] {
        if (!allowed() && m_server) {
            m_server->close();
            m_listening = false;
        } else if (allowed() && !m_listening) start();
        emit stateChanged();
    });
}

AiBridge::~AiBridge()
{
    if (m_server) m_server->close();
}

QString AiBridge::socketPath()
{
    const QString given = qEnvironmentVariable("WB_AI_SOCKET");
    if (!given.isEmpty()) return given;
#ifdef Q_OS_MACOS
    return QDir::homePath() + QStringLiteral("/Library/Application Support/Zirah Whiteboard/ai.sock");
#else
    const QString run = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (!run.isEmpty() && QFileInfo(run).isDir()) return run + QStringLiteral("/zirah-whiteboard-ai.sock");
    return QDir::tempPath() + QStringLiteral("/zirah-whiteboard-ai-%1.sock").arg(getuid());
#endif
}

bool AiBridge::allowed() const { return Policy::instance()->allowAI(); }

void AiBridge::start()
{
    if (!allowed() || m_listening) return;
    const QString path = socketPath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    // Another Whiteboard answering there already: it keeps it
    {
        QLocalSocket probe;
        probe.connectToServer(path);
        if (probe.waitForConnected(150)) {
            probe.disconnectFromServer();
            emit stateChanged();
            return;
        }
    }
    QLocalServer::removeServer(path);    // (one left by a Whiteboard that crashed)
    if (!m_server) {
        m_server = new QLocalServer(this);
        m_server->setSocketOptions(QLocalServer::UserAccessOption);   // this account only
        connect(m_server, &QLocalServer::newConnection, this, [this] {
            while (QLocalSocket *s = m_server->nextPendingConnection()) {
                connect(s, &QLocalSocket::readyRead, this, [this, s] { readFrom(s); });
                connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
            }
        });
    }
    m_listening = m_server->listen(path);
    if (!m_listening) qWarning("AI apps can't reach the board: %s", qPrintable(m_server->errorString()));
    emit stateChanged();
}

void AiBridge::stop()
{
    m_stopped = true;
    m_editing = false;
    m_glow.clear();
    m_fade.stop();
    emit stateChanged();
    emit activityChanged();
}

void AiBridge::allow()
{
    m_stopped = false;
    emit stateChanged();
}

void AiBridge::readFrom(QLocalSocket *s)
{
    while (s->canReadLine()) {
        const QByteArray line = s->readLine().trimmed();
        if (line.isEmpty()) continue;
        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(line, &err);
        QJsonObject reply;
        if (!doc.isObject()) reply = {{"error", QStringLiteral("Not JSON: %1").arg(err.errorString())}};
        else reply = handle(doc.object());
        s->write(QJsonDocument(reply).toJson(QJsonDocument::Compact) + '\n');
        s->flush();
    }
}

QJsonObject AiBridge::handle(const QJsonObject &request)
{
    QJsonObject reply{{"id", request.value("id")}};
    const QString tool = request.value("tool").toString();
    QString client = request.value("client").toString().trimmed().left(40);
    if (client.isEmpty()) client = QStringLiteral("AI");
    if (tool == QLatin1String("hello")) {
        reply["result"] = QJsonObject{{"board", m_board->name()}, {"live", true}, {"stopped", m_stopped}};
        return reply;
    }
    if (!allowed()) {
        reply["error"] = tr("Your organization has turned off AI apps' access to Whiteboard.");
        return reply;
    }
    if (m_stopped && Ai::changesBoard(tool)) {
        reply["error"] = tr("The person at the board pressed Stop. Ask them to press “Allow” on the board before changing it again.");
        return reply;
    }
    if (tool == QLatin1String("open_board")) {
        const QString path = request.value("args").toObject().value("file").toString();
        if (!QFileInfo(path).isFile()) {
            reply["error"] = tr("There's no board file at %1.").arg(path);
            return reply;
        }
        emit openRequested(path);
        reply["result"] = QJsonObject{{"opened", m_board->path() == QFileInfo(path).absoluteFilePath()}, {"board", m_board->name()}};
        return reply;
    }
    Ai::Context ctx;
    ctx.client = client;
    ctx.live = true;
    ctx.file = m_board->path();
    if (m_canvas) {
        ctx.view = m_canvas->visibleArea();
        ctx.selection = m_canvas->selectedIds();
        ctx.style = m_canvas->styleFor(Type::Rect);
        ctx.mermaid = m_canvas->mermaidOptions();
    }
    const bool changes = Ai::ownStep(tool);
    if (changes) m_board->begin();
    Ai::Reply r = Ai::call(*m_board, tool, request.value("args").toObject(), ctx);
    if (changes) {
        if (r.changes) {
            m_board->nameStep(QStringLiteral("%1: %2").arg(client, ctx.step));
            m_board->commit();
        } else {
            m_board->cancel();
        }
    }
    if (r.changes) worked(ctx.touched, client, ctx.step);
    if (m_canvas) {
        if (ctx.showPage >= 0 && ctx.showPage != m_board->page()) m_board->setPage(ctx.showPage);
        if (!ctx.show.isEmpty()) m_canvas->bringIntoView(ctx.show, true);
    }
    reply["result"] = r.result;
    if (!r.error.isEmpty()) reply["error"] = r.error;
    if (!r.image.isNull()) {
        QByteArray png;
        QBuffer buf(&png);
        buf.open(QIODevice::WriteOnly);
        r.image.save(&buf, "PNG");
        reply["image"] = QString::fromLatin1(png.toBase64());
    }
    return reply;
}

void AiBridge::worked(const QList<int> &ids, const QString &client, const QString &step)
{
    QRectF where;
    QVariantList glow;
    for (int id : ids) {
        const Element *e = m_board->find(id);
        if (!e || !m_board->onPage(*e)) continue;
        glow << id;
        where = where.isNull() ? bounds(*e) : where.united(bounds(*e));
    }
    m_client = client;
    m_lastStep = step;
    m_editing = true;
    m_glow = glow;
    if (!where.isNull()) m_at = QPointF(where.right(), where.top());
    m_page = m_board->page();
    m_fade.start();
    emit activityChanged();
}
}
