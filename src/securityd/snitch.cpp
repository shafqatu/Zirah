// SPDX-License-Identifier: GPL-3.0-or-later
#include "snitch.h"

#include "ui.grpc.pb.h"

#include <grpcpp/grpcpp.h>

#include <chrono>
#include <ctime>
#include <mutex>

#include <sys/stat.h>
#include <unistd.h>

namespace snitch {
namespace {

QString q(const std::string &s) { return QString::fromStdString(s); }

Connection convert(const protocol::Connection &c)
{
    Connection out;
    out.proto = q(c.protocol());
    out.srcIp = q(c.src_ip());
    out.srcPort = quint16(c.src_port());
    out.dstIp = q(c.dst_ip());
    out.dstPort = quint16(c.dst_port());
    out.host = q(c.dst_host());
    out.uid = c.user_id();
    out.pid = c.process_id();
    out.path = q(c.process_path());
    out.cwd = q(c.process_cwd());
    for (const std::string &a : c.process_args()) out.args << q(a);
    for (const auto &[k, v] : c.process_env()) out.env.insert(q(k), q(v));
    return out;
}

class UiService final : public protocol::UI::Service
{
public:
    explicit UiService(Handler *h) : m_h(h) {}

    grpc::Status Ping(grpc::ServerContext *, const protocol::PingRequest *req, protocol::PingReply *reply) override
    {
        reply->set_id(req->id());
        std::vector<Event> out;
        {
            // The engine sends its recent events with every ping; take the new ones
            std::lock_guard lock(m_mutex);
            int64_t newest = m_lastNano;
            for (const protocol::Event &e : req->stats().events()) {
                if (e.unixnano() <= m_lastNano) continue;
                Event ev;
                ev.c = convert(e.connection());
                ev.rule = q(e.rule().name());
                ev.action = q(e.rule().action());
                ev.nano = e.unixnano();
                newest = std::max(newest, e.unixnano());
                out.push_back(std::move(ev));
            }
            m_lastNano = newest;
        }
        if (!out.empty()) m_h->events(std::move(out));
        m_h->engineSeen(q(req->stats().daemon_version()));
        return grpc::Status::OK;
    }

    grpc::Status AskRule(grpc::ServerContext *, const protocol::Connection *req, protocol::Rule *reply) override
    {
        Verdict v;   // deny unless answered
        std::future<Verdict> answer = m_h->ask(convert(*req));
        if (answer.wait_for(std::chrono::seconds(45)) == std::future_status::ready) v = answer.get();
        // Only this connection: lasting answers are written as rule files
        reply->set_created(std::time(nullptr));
        reply->set_name("zirah-answer");
        reply->set_enabled(true);
        // A block refuses the connection at once rather than letting it time out
        reply->set_action(v.action == QLatin1String("allow") ? "allow" : "reject");
        reply->set_duration("once");
        protocol::Operator *op = reply->mutable_operator_();
        op->set_type("simple");
        op->set_operand("process.path");
        op->set_data(req->process_path());
        return grpc::Status::OK;
    }

    grpc::Status Subscribe(grpc::ServerContext *, const protocol::ClientConfig *req, protocol::ClientConfig *reply) override
    {
        *reply = *req;
        m_h->engineSeen(q(req->version()));
        return grpc::Status::OK;
    }

    // The engine keeps this stream open for commands; Zirah changes rules by
    // writing rule files (the engine reloads them), so it only listens.
    grpc::Status Notifications(grpc::ServerContext *, grpc::ServerReaderWriter<protocol::Notification, protocol::NotificationReply> *stream) override
    {
        protocol::NotificationReply r;
        while (stream->Read(&r)) {}
        return grpc::Status::OK;
    }

    grpc::Status PostAlert(grpc::ServerContext *, const protocol::Alert *req, protocol::MsgResponse *reply) override
    {
        reply->set_id(req->id());
        return grpc::Status::OK;
    }

private:
    Handler *m_h;
    std::mutex m_mutex;
    int64_t m_lastNano = 0;
};

}   // namespace

struct Server::Impl {
    explicit Impl(Handler *h) : service(h) {}
    UiService service;
    std::unique_ptr<grpc::Server> server;
};

Server::Server(Handler *handler) : d(std::make_unique<Impl>(handler)) {}
Server::~Server() { stop(); }

bool Server::start(const std::string &socketPath)
{
    ::unlink(socketPath.c_str());
    grpc::ServerBuilder builder;
    builder.AddListeningPort("unix://" + socketPath, grpc::InsecureServerCredentials());
    builder.RegisterService(&d->service);
    builder.SetMaxReceiveMessageSize(32 << 20);
    d->server = builder.BuildAndStart();
    if (!d->server) return false;
    ::chmod(socketPath.c_str(), 0600);   // only root (the engine) may talk to it
    return true;
}

void Server::stop()
{
    if (d->server) {
        d->server->Shutdown(std::chrono::system_clock::now() + std::chrono::seconds(2));
        d->server.reset();
    }
}

}   // namespace snitch
