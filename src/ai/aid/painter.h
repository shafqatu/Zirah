#pragma once
// The painter's door (docs/design.md, "The professor's pictures"): HTTP over
// the unix socket stable-diffusion.cpp's server listens on
// (/run/zirah-ai-paint/paint.sock), inside its walls
// (zirah-ai-paint.service). Only zirah-aid (root) can open that socket.
// Short requests, one reply each: a picture is a job the server keeps, and
// zirah-aid asks after it every second (its native API, /sdcpp/v1).
#include <QByteArray>
#include <QJsonObject>
#include <QObject>

#include <functional>

class QLocalSocket;

class Painter : public QObject
{
    Q_OBJECT
public:
    explicit Painter(const QString &socketPath, QObject *parent = nullptr);

    // status: the HTTP status (0: no answer: not listening, closed, or
    // silent past the time limit); json: the reply's JSON object
    using Reply = std::function<void(int status, const QJsonObject &json)>;

    // GET /sdcpp/v1/models/status: listening, with its model configured
    void ready(const Reply &then);
    // POST /sdcpp/v1/img_gen: a new picture; json.id names its job
    void submit(const QJsonObject &body, const Reply &then);
    // GET /sdcpp/v1/jobs/ID: its state, progress and, once done, the picture
    void job(const QString &id, const Reply &then);
    // POST /sdcpp/v1/jobs/ID/cancel: it stops at its next step
    void cancel(const QString &id, const Reply &then = nullptr);
    // Drops every request still out (their replies never come)
    void abort();

private:
    void send(const QByteArray &method, const QByteArray &path, const QByteArray &body, int limitMs, const Reply &then);

    QString m_path;
    QList<QLocalSocket *> m_out;
};
