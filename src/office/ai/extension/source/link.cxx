#include "link.hxx"

#include <com/sun/star/awt/AsyncCallback.hpp>
#include <com/sun/star/awt/XCallback.hpp>
#include <com/sun/star/awt/XRequestCallback.hpp>
#include <cppuhelper/implbase1.hxx>

#include <cerrno>
#include <chrono>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>

namespace zirahai
{
namespace
{
std::string socketPath() { return "/run/user/" + std::to_string(::getuid()) + "/zirah-office-ai/socket"; }

int connectDoor()
{
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    const std::string path = socketPath();
    if (path.size() >= sizeof addr.sun_path) {
        ::close(fd);
        return -1;
    }
    std::memcpy(addr.sun_path, path.c_str(), path.size());
    if (::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) != 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

bool writeAll(int fd, const std::string &data)
{
    size_t done = 0;
    while (done < data.size()) {
        const ssize_t n = ::send(fd, data.data() + done, data.size() - done, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        done += size_t(n);
    }
    return true;
}

Json failed(const char *why)
{
    return Json::parse(std::string("{\"ev\":\"failed\",\"why\":") + jsonQuote(std::string(why)) + "}");
}

// Hands the batches to the main thread
class Callback : public cppu::WeakImplHelper1<css::awt::XCallback>
{
public:
    explicit Callback(std::shared_ptr<Answer> a) : m_answer(std::move(a)) {}
    void SAL_CALL notify(const Any &) override
    {
        if (m_answer) m_answer->deliver();
        m_answer.reset();
    }

private:
    std::shared_ptr<Answer> m_answer;
};
}

Json request(const std::string &line, int timeoutMs)
{
    const int fd = connectDoor();
    if (fd < 0) return failed("The professor's door isn't open: the AI service can't be reached from Zirah Office.");
    struct Closer
    {
        int fd;
        ~Closer() { ::close(fd); }
    } closer{fd};
    if (!writeAll(fd, line)) return failed("The professor's door closed.");
    std::string in;
    char buf[16384];
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (in.find('\n') == std::string::npos && in.size() < 4 * 1024 * 1024) {
        const int left = int(std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now()).count());
        if (left <= 0) return failed("The AI service didn't answer in time.");
        pollfd p{fd, POLLIN, 0};
        const int r = ::poll(&p, 1, left);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) continue;
        const ssize_t n = ::read(fd, buf, sizeof buf);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        in.append(buf, size_t(n));
    }
    if (in.empty()) return failed("The professor's door closed without an answer.");
    return Json::parse(in.substr(0, in.find('\n')));
}

Json status() { return request("{\"op\":\"status\"}\n", 9000); }

std::shared_ptr<Answer> Answer::ask(const Reference<css::uno::XComponentContext> &ctx, const std::string &line, AnswerListener *listener)
{
    std::shared_ptr<Answer> a(new Answer);
    a->m_ctx = ctx;
    a->m_listener = listener;
    a->m_fd = connectDoor();
    if (a->m_fd < 0 || !writeAll(a->m_fd, line)) {
        Event e{3, "The professor's door isn't open: the AI service can't be reached from Zirah Office.", Json()};
        a->m_finished = true;
        a->post(std::move(e));
        return a;
    }
    std::thread([a] { a->read(); }).detach();
    return a;
}

Answer::~Answer()
{
    if (m_fd >= 0) ::close(m_fd);
}

void Answer::read()
{
    std::string in;
    char buf[16384];
    auto lastFlush = std::chrono::steady_clock::now();
    for (;;) {
        pollfd p{m_fd, POLLIN, 0};
        const int r = ::poll(&p, 1, 120);
        if (m_cancelled) break;
        if (r < 0 && errno == EINTR) continue;
        if (r > 0) {
            const ssize_t n = ::read(m_fd, buf, sizeof buf);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) {
                if (!m_finished) post({3, "The professor's door closed before the answer was done.", Json()});
                break;
            }
            in.append(buf, size_t(n));
            size_t nl;
            while ((nl = in.find('\n')) != std::string::npos) {
                const Json j = Json::parse(in.substr(0, nl));
                in.erase(0, nl + 1);
                const std::string ev = j["ev"].s;
                if (ev == "token") {
                    std::lock_guard<std::mutex> g(m_lock);
                    m_pending += j["text"].s;
                } else if (ev == "started") {
                    post({0, std::string(), j});
                } else if (ev == "done") {
                    flushTokens();
                    m_finished = true;
                    post({2, std::string(), j});
                } else if (ev == "failed") {
                    flushTokens();
                    m_finished = true;
                    post({3, j["why"].s, j});
                }
            }
        }
        // Words go to the main loop in batches, a few times a second
        if (std::chrono::steady_clock::now() - lastFlush > std::chrono::milliseconds(150)) {
            flushTokens();
            lastFlush = std::chrono::steady_clock::now();
        }
    }
}

void Answer::flushTokens()
{
    std::string t;
    {
        std::lock_guard<std::mutex> g(m_lock);
        t.swap(m_pending);
    }
    if (!t.empty()) post({1, t, Json()});
}

void Answer::post(Event e)
{
    {
        std::lock_guard<std::mutex> g(m_lock);
        m_events.push_back(std::move(e));
    }
    try {
        Reference<css::awt::XRequestCallback> cb = css::awt::AsyncCallback::create(m_ctx);
        cb->addCallback(new Callback(shared_from_this()), Any());
    } catch (...) {
    }
}

void Answer::deliver()
{
    std::deque<Event> events;
    {
        std::lock_guard<std::mutex> g(m_lock);
        events.swap(m_events);
    }
    for (const Event &e : events) {
        if (m_cancelled || !m_listener) return;
        switch (e.kind) {
        case 0: m_listener->answerStarted(); break;
        case 1: m_listener->answerTokens(S(e.text)); break;
        case 2: m_listener->answerDone(e.json); break;
        default: m_listener->answerFailed(S(e.text)); break;
        }
    }
}

void Answer::stop()
{
    if (m_fd >= 0 && !m_finished) writeAll(m_fd, "{\"op\":\"stop\"}\n");
}

void Answer::used(const char *what)
{
    if (m_fd >= 0) writeAll(m_fd, std::string("{\"op\":\"used\",\"what\":") + jsonQuote(std::string(what)) + "}\n");
    m_listener = nullptr;
    m_cancelled = true;
    // (the worker sees the door close after the helper logs it)
}

void Answer::cancel()
{
    m_listener = nullptr;
    m_cancelled = true;
    if (m_fd >= 0) ::shutdown(m_fd, SHUT_RDWR);
}
}
