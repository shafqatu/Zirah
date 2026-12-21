// Zirah AI inside Zirah Office: the one door out of LibreOffice's walls,
// /run/user/<uid>/zirah-office-ai/socket (zirah-office-ai, outside, asks
// the AI service). One connection per request. An answer is read on a thread
// of its own and handed to LibreOffice's main loop in small batches
// (css.awt.AsyncCallback), so the window never waits on the model.
#pragma once

#include "common.hxx"

#include <atomic>
#include <deque>
#include <memory>
#include <mutex>

namespace zirahai
{
// A status, or "open the settings": one line out, one line back (or a
// {"ev":"failed","why":…} made here when the door can't be reached)
Json request(const std::string &line, int timeoutMs = 8000);
Json status();

class AnswerListener
{
public:
    virtual ~AnswerListener() = default;
    virtual void answerStarted() {}
    virtual void answerTokens(const OUString &text) = 0;
    virtual void answerDone(const Json &done) = 0;
    virtual void answerFailed(const OUString &why) = 0;
};

class Answer : public std::enable_shared_from_this<Answer>
{
public:
    // Starts the question (askLine()); events come to the listener on the
    // main thread until cancel()
    static std::shared_ptr<Answer> ask(const Reference<css::uno::XComponentContext> &ctx, const std::string &line, AnswerListener *listener);
    ~Answer();

    void stop();                          // stop the answer (what came stays)
    void used(const char *what);          // kept, undone, copied… for the AI log, then the door closes
    void cancel();                        // no more events; the door closes (an answer still coming stops)
    bool running() const { return !m_finished; }

    // (the main thread, from the callback)
    void deliver();

private:
    struct Event
    {
        int kind;   // 0 started, 1 tokens, 2 done, 3 failed
        std::string text;
        Json json;
    };
    Answer() = default;
    void read();
    void post(Event e);
    void flushTokens();

    Reference<css::uno::XComponentContext> m_ctx;
    AnswerListener *m_listener = nullptr;
    int m_fd = -1;
    std::atomic<bool> m_cancelled{false};
    std::atomic<bool> m_finished{false};
    std::mutex m_lock;
    std::deque<Event> m_events;
    std::string m_pending;
};
}
