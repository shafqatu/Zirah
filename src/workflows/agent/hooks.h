#pragma once
// The web hook starter (0.9.7, off until a workflow has one): the agent
// listens on 127.0.0.1:47811 only, so only programs on this computer can call
// it, and only while an allowed workflow has a web hook. A program starts one
// with
//   POST /run/ID   Authorization: Bearer SECRET   (the body is the text that goes in)
// and gets 202 at once (the run goes on its own; its result is on the Runs
// page). Each workflow has its own secret (core/trust.h, hooks.json, never
// in the file). A browser's page can't use it: a request with an Origin
// header, or for another Host than 127.0.0.1 or localhost, is turned away,
// so neither a page's form nor a renamed address (DNS rebinding) gets in.
// A request has 5 seconds and 1 MB; a workflow, 30 runs a minute.
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <functional>

class QTcpServer;
class QTcpSocket;

namespace wf
{
class HookServer : public QObject
{
    Q_OBJECT
public:
    explicit HookServer(QObject *parent = nullptr);
    // The workflows that have a hook now (allowed ones only): listens while there are any
    void setFlows(const QStringList &ids);
    bool listening() const;
    quint16 port() const { return m_port; }
    void setPort(quint16 p) { m_port = p; }   // the tests'

signals:
    void hit(const QString &flowId, const QString &text);

private:
    void accept();
    void read(QTcpSocket *s);
    void reply(QTcpSocket *s, int status, const QByteArray &json);
    QTcpServer *m_server = nullptr;
    QStringList m_flows;
    QHash<QString, QList<qint64>> m_recent;   // flow → its runs' times in the last minute
    quint16 m_port;
};
}
