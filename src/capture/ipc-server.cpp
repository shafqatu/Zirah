// Zirah's IPC server (see ipc-server.hpp). The wire format and the method
// repository are Wayfire 0.9's (plugins/ipc, MIT, see LICENSE.wayfire); the
// server around them is Zirah's own.
#include "ipc-server.hpp"
#include "gate.hpp"
#include "trust.hpp"

#include <wayfire/core.hpp>
#include <wayfire/util/log.hpp>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace zirah_capture
{
namespace
{
// Who may use the IPC socket, and for what. Compiled in on purpose, like the
// gate's lists: nothing at run time can widen them.
struct ipc_program_t
{
    const char *path;
    std::vector<std::string> methods;   // empty: every method
    // Recognised only by the group zirah-capture, never by its file: run
    // in a way that drops the setgid (started under ptrace), it keeps the
    // person's group and can be attached to, so it isn't the program anymore
    bool by_group = false;

    bool may_call(const std::string& method) const
    {
        return methods.empty() || (std::find(methods.begin(), methods.end(), method) != methods.end());
    }
};

const std::vector<ipc_program_t>& ipc_programs()
{
    static const std::vector<ipc_program_t> list = {
        // The desktop itself: the dock's window list (list-views, events),
        // focusing, minimising and closing windows, grid, overview and
        // workspaces, the theme and effects (set-config-options), the
        // person's shortcuts (command/register-binding), the red light
        // (zirah-capture/sessions) and protecting its own overlay
        // Known by its saved group only (it isn't dumpable: capture.h,
        // "Starting a protected desktop program")
        {"/usr/bin/zirah-shell", {}, true},
        // Picking a window or the screen to capture, and Scroll for me
        {"/usr/bin/zirah-screenshot", {"window-rules/list-views", "window-rules/get-focused-view",
            "window-rules/get-focused-output", "zirah-capture/scroll"}, true},
        // The windows offered when an app asks to share one
        {"/usr/libexec/xdg-desktop-portal-zirah", {"window-rules/list-views"}, true},
    };
    return list;
}

// The largest message either way, as Wayfire's server
constexpr uint32_t max_message = 1 << 20;
// Replies and events a client hasn't read yet; past this it is cut off
constexpr size_t max_unread = 16 << 20;
// Reads per wakeup (16 KiB each), so one busy client can't starve the rest
constexpr int max_reads = 16;

int64_t now_ms()
{
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return int64_t(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}

// A 32-bit length in the machine's order (little-endian on every Zirah
// architecture, as Wayfire's server writes it), then the JSON
std::string frame(const nlohmann::json& json)
{
    const std::string body = json.dump(-1, ' ', false, nlohmann::json::error_handler_t::ignore);
    const uint32_t len = body.size();
    std::string out(reinterpret_cast<const char*>(&len), sizeof(len));
    return out + body;
}

std::string exe_of(pid_t pid)
{
    char exe[4096];
    const ssize_t n = readlink(("/proc/" + std::to_string(pid) + "/exe").c_str(), exe, sizeof(exe) - 1);
    return n > 0 ? std::string(exe, n) : std::string();
}

// In the person's own runtime folder (mode 0700, made by logind); /tmp only
// if there is none
std::string socket_path(const std::string& display)
{
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    std::string path;
    if (runtime && (runtime[0] == '/'))
    {
        path = std::string(runtime) + "/wayfire-" + display + ".socket";
    }

    if (path.empty() || (path.size() >= sizeof(sockaddr_un::sun_path)))
    {
        path = "/tmp/wayfire-" + display + ".socket";
    }

    return path;
}
}

struct ipc_server_t::client_t : public wf::ipc::client_interface_t
{
    ipc_server_t *server;
    int fd;
    pid_t pid;
    std::string exe;
    const ipc_program_t *program;
    wl_event_source *source = nullptr;
    std::string in;    // bytes read that aren't a whole message yet
    std::string out;   // bytes the socket hasn't taken yet
    bool broken = false;
    bool waiting_to_write = false;   // the event source also watches for writable
    // The shell's connection made while it held its group (trust.hpp,
    // peer_held_group): only that one may cover the screen (held_methods)
    bool held_group = false;

    client_t(ipc_server_t *server, int fd, pid_t pid, std::string exe, const ipc_program_t *program,
        bool held_group) :
        server(server), fd(fd), pid(pid), exe(std::move(exe)), program(program), held_group(held_group)
    {}

    ~client_t()
    {
        if (source)
        {
            wl_event_source_remove(source);
        }

        close(fd);
    }

    client_t(const client_t&) = delete;
    client_t& operator =(const client_t&) = delete;

    void send_json(nlohmann::json json) override
    {
        if (broken)
        {
            return;
        }

        std::string message = frame(json);
        if (message.size() > max_message)
        {
            LOGE("zirah-capture: IPC: a message for ", exe, " (pid ", pid, ") is too long");
            fail();
            return;
        }

        out += message;
        flush();
    }

    // Hands the socket what it takes now; the rest goes when it is writable.
    void flush()
    {
        size_t sent = 0;
        while (sent < out.size())
        {
            const ssize_t n = send(fd, out.data() + sent, out.size() - sent, MSG_NOSIGNAL | MSG_DONTWAIT);
            if (n > 0)
            {
                sent += n;
            } else if ((n < 0) && (errno == EINTR))
            {
                continue;
            } else if ((n < 0) && ((errno == EAGAIN) || (errno == EWOULDBLOCK)))
            {
                break;
            } else
            {
                fail();
                return;
            }
        }

        out.erase(0, sent);
        if (out.size() > max_unread)
        {
            LOGW("zirah-capture: IPC: ", exe, " (pid ", pid, ") isn't reading its messages; disconnected");
            fail();
            return;
        }

        if (source && (waiting_to_write != !out.empty()))
        {
            waiting_to_write = !out.empty();
            wl_event_source_fd_update(source, WL_EVENT_READABLE | (waiting_to_write ? WL_EVENT_WRITABLE : 0));
        }
    }

    // Stops talking to this client. It may be in the middle of a method
    // call (an event sent to it while another client's call runs), so the
    // server forgets it once the event loop is back.
    void fail()
    {
        if (!broken)
        {
            broken = true;
            out.clear();
            shutdown(fd, SHUT_RDWR);
            server->reap_later();
        }
    }

    // Reads and answers what has arrived. False when the client should go
    // (it hung up, or sent something that isn't a message).
    bool read_messages()
    {
        char buf[16384];
        for (int reads = 0; reads < max_reads; reads++)
        {
            const ssize_t n = recv(fd, buf, sizeof(buf), MSG_DONTWAIT);
            if (n == 0)
            {
                return false;
            }

            if (n < 0)
            {
                if (errno == EINTR)
                {
                    continue;
                }

                return (errno == EAGAIN) || (errno == EWOULDBLOCK);
            }

            in.append(buf, n);
            while (in.size() >= sizeof(uint32_t))
            {
                uint32_t len;
                memcpy(&len, in.data(), sizeof(len));
                if (len > max_message - sizeof(len))
                {
                    LOGW("zirah-capture: IPC: ", exe, " (pid ", pid, ") sent too long a message");
                    return false;
                }

                if (in.size() < sizeof(len) + len)
                {
                    break;
                }

                const std::string body = in.substr(sizeof(len), len);
                in.erase(0, sizeof(len) + len);
                if (!handle(body) || broken)
                {
                    return false;
                }
            }
        }

        return true;
    }

    bool handle(const std::string& body)
    {
        auto message = nlohmann::json::parse(body, nullptr, false);
        if (message.is_discarded() || !message.is_object() || !message.contains("method") ||
            !message["method"].is_string())
        {
            // Wayfire's server takes the compositor down when "method" isn't
            // a string; it drops the client for the rest, and so do we
            LOGW("zirah-capture: IPC: ", exe, " (pid ", pid, ") sent something that isn't a method call");
            return false;
        }

        const auto method = message["method"].get<std::string>();
        // The covered screen's methods hand over this computer's own keys
        // and decide what its screens show: a shell's connection that was
        // made while it held the group, not only one from a process that is
        // the shell now (a program that connected, then executed the shell's
        // file and was stopped, would pass that)
        if (!held_group && ((method == "zirah-capture/cover") || (method == "zirah-capture/cover-fit")))
        {
            if (server->should_log(exe + " " + method))
            {
                LOGW("zirah-capture: IPC: refused ", method, " to ", exe, " (pid ", pid,
                    "): not a connection made while holding the shell's group");
            }

            send_json(wf::ipc::json_error("only the shell's own connection for the covered screen may call " + method));
            return true;
        }

        if (!program->may_call(method))
        {
            if (server->should_log(exe + " " + method))
            {
                LOGW("zirah-capture: IPC: refused ", method, " to ", exe, " (pid ", pid, ")");
            }

            send_json(wf::ipc::json_error("Zirah doesn't let this program call " + method));
            return true;
        }

        nlohmann::json data = message.contains("data") ? message["data"] : nlohmann::json();
        nlohmann::json reply;
        try {
            reply = server->repo->call_method(method, std::move(data), this);
        } catch (const std::exception& e)
        {
            // A method that reads a field as the wrong type throws; under
            // Wayfire's server that ends the session
            LOGW("zirah-capture: IPC: ", method, " from ", exe, " (pid ", pid, ") failed: ", e.what());
            reply = wf::ipc::json_error(method + ": " + e.what());
        }

        send_json(std::move(reply));
        return true;
    }
};

ipc_server_t::ipc_server_t()
{
    path = socket_path(wf::get_core().wayland_display);
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.size() >= sizeof(addr.sun_path))
    {
        LOGE("zirah-capture: IPC: no socket, the path is too long: ", path);
        unsetenv("WAYFIRE_SOCKET");
        return;
    }

    strncpy(addr.sun_path, path.c_str(), sizeof(addr.sun_path) - 1);
    fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    // A socket left by a compositor that crashed
    unlink(path.c_str());
    if ((fd < 0) || (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) ||
        (chmod(path.c_str(), 0700) != 0) || (listen(fd, 16) != 0))
    {
        LOGE("zirah-capture: IPC: no socket at ", path, ": ", strerror(errno));
        if (fd >= 0)
        {
            close(fd);
            fd = -1;
        }

        // Not another compositor's (a session inside this one inherits it)
        unsetenv("WAYFIRE_SOCKET");
        return;
    }

    source = wl_event_loop_add_fd(wf::get_core().ev_loop, fd, WL_EVENT_READABLE, on_listening, this);
    setenv("WAYFIRE_SOCKET", path.c_str(), 1);
    LOGI("zirah-capture: IPC socket at ", path, ", for Zirah's own programs only");
}

ipc_server_t::~ipc_server_t()
{
    // Only when Wayfire shuts down (the plugin can't be unloaded)
    clients.clear();
    if (reaper)
    {
        wl_event_source_remove(reaper);
    }

    if (source)
    {
        wl_event_source_remove(source);
    }

    if (fd >= 0)
    {
        close(fd);
        unlink(path.c_str());
    }
}

int ipc_server_t::on_listening(int, uint32_t, void *data)
{
    static_cast<ipc_server_t*>(data)->accept_clients();
    return 0;
}

void ipc_server_t::accept_clients()
{
    for (;;)
    {
        const int cfd = accept4(fd, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
        if (cfd >= 0)
        {
            admit(cfd);
        } else if (errno != EINTR)
        {
            if ((errno != EAGAIN) && (errno != EWOULDBLOCK))
            {
                LOGW("zirah-capture: IPC: can't accept a connection: ", strerror(errno));
            }

            return;
        }
    }
}

void ipc_server_t::admit(int cfd)
{
    ucred cred{};
    socklen_t len = sizeof(cred);
    std::string exe, why;
    const ipc_program_t *program = nullptr;
    bool held = false;
    if ((getsockopt(cfd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0) || (cred.pid <= 0))
    {
        why = "can't be identified";
    } else if (cred.uid != getuid())
    {
        why = "runs as another user";
    } else if (zirah_trust::peer_is_protected(cfd, zirah_trust::protected_program::shell))
    {
        // The shell, kernel-protected (trust.hpp): its saved group says so
        exe  = "/usr/bin/zirah-shell";
        held = zirah_trust::peer_held_group(cfd, zirah_trust::protected_program::shell);
        for (const auto& p : ipc_programs())
        {
            if (exe == p.path)
            {
                program = &p;
                break;
            }
        }
    } else if ((capture_gid() != static_cast<gid_t>(-1)) && (cred.gid == capture_gid()))
    {
        // Screenshot or the portal: installed setgid zirah-capture, so the
        // kernel recorded that group when it connected (no app can get it
        // into a connection of its own), and not dumpable, so its /proc
        // files can't be read and distrust() can't look (nor can anything
        // attach to it). Each connects once at start, while it holds the group.
        exe = capture_program(cred.pid);
        for (const auto& p : ipc_programs())
        {
            if (p.by_group && (exe == p.path))
            {
                program = &p;
                break;
            }
        }

        if (!program)
        {
            why = "is a capture program without IPC methods of its own";
        }
    } else
    {
        exe = exe_of(cred.pid);
        for (const auto& p : ipc_programs())
        {
            if (!p.by_group && runs(cred.pid, p.path))
            {
                program = &p;
                break;
            }
        }

        if (!program)
        {
            why = "isn't one of Zirah's own programs";
        } else
        {
            why = distrust(cred.pid, exe);
            if (!why.empty())
            {
                program = nullptr;
            }
        }
    }

    const std::string who = exe.empty() ? std::string("a program") : exe;
    if (!program)
    {
        if (should_log(who + " connect"))
        {
            LOGW("zirah-capture: IPC: refused ", who, " (pid ", cred.pid, "): it ", why);
        }

        // One answer, so a script sees why, then nothing more
        const std::string refusal = frame(wf::ipc::json_error(
            "Zirah's compositor answers only Zirah's own programs"));
        (void)!send(cfd, refusal.data(), refusal.size(), MSG_NOSIGNAL | MSG_DONTWAIT);
        shutdown(cfd, SHUT_RDWR);
        close(cfd);
        return;
    }

    LOGI("zirah-capture: IPC: ", exe, " (pid ", cred.pid, ") connected",
        program->methods.empty() ? ", may call every method" : ", may call its own methods");
    auto client = std::make_unique<client_t>(this, cfd, cred.pid, exe, program, held);
    client->source = wl_event_loop_add_fd(wf::get_core().ev_loop, cfd, WL_EVENT_READABLE, on_client,
        client.get());
    clients.push_back(std::move(client));
}

int ipc_server_t::on_client(int, uint32_t mask, void *data)
{
    auto client = static_cast<client_t*>(data);
    auto server = client->server;
    bool keep   = !client->broken;
    if (keep && (mask & WL_EVENT_WRITABLE))
    {
        client->flush();
        keep = !client->broken;
    }

    // What it sent before hanging up is still answered (the reply may be lost)
    if (keep && (mask & WL_EVENT_READABLE))
    {
        keep = client->read_messages();
    }

    if (!keep || (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)))
    {
        server->remove(client);
    }

    return 0;
}

void ipc_server_t::remove(client_t *client)
{
    auto it = std::find_if(clients.begin(), clients.end(),
        [client] (const auto& c) { return c.get() == client; });
    if (it == clients.end())
    {
        return;
    }

    // ipc-rules' event watchers and the command plugin's bindings go with it
    wf::ipc::client_disconnected_signal ev;
    ev.client = client;
    repo->emit(&ev);
    // (the handlers can't add or remove clients: failing ones are reaped later)
    clients.erase(it);
}

void ipc_server_t::reap_later()
{
    if (!reaper)
    {
        reaper = wl_event_loop_add_idle(wf::get_core().ev_loop, on_reap, this);
    }
}

void ipc_server_t::on_reap(void *data)
{
    auto self = static_cast<ipc_server_t*>(data);
    self->reaper = nullptr;
    std::vector<client_t*> broken;
    for (const auto& c : self->clients)
    {
        if (c->broken)
        {
            broken.push_back(c.get());
        }
    }

    for (auto c : broken)
    {
        self->remove(c);
    }
}

bool ipc_server_t::should_log(const std::string& what)
{
    // The same refusal at most every 10 s: a program retrying can't flood the log
    const int64_t now = now_ms();
    if (logged.size() > 256)
    {
        logged.clear();
    }

    auto it = logged.find(what);
    if ((it != logged.end()) && (now - it->second < 10000))
    {
        return false;
    }

    logged[what] = now;
    return true;
}
}
