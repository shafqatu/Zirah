#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// A clock without seconds needs the processor once a minute, not once a
// second: this calls you as each minute turns, and at once when the clock is
// set (by hand or over the network) or the computer wakes. A new time zone
// doesn't move the clock itself: listen for org.freedesktop.timedate1 where
// that can happen (the desktop).
#include <QObject>
#include <QSocketNotifier>
#include <QTimer>

#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>

#include <functional>

namespace zirah
{
class MinuteClock
{
public:
    MinuteClock() = default;
    MinuteClock(const MinuteClock &) = delete;
    MinuteClock &operator=(const MinuteClock &) = delete;
    ~MinuteClock() { if (m_fd >= 0) ::close(m_fd); }

    void start(QObject *owner, std::function<void()> tick)
    {
        m_tick = std::move(tick);
        m_fd = ::timerfd_create(CLOCK_REALTIME, TFD_NONBLOCK | TFD_CLOEXEC);
        if (m_fd < 0 || !arm()) {
            // (no such timer here: once a second, as it was)
            m_plain.setInterval(1000);
            QObject::connect(&m_plain, &QTimer::timeout, owner, m_tick);
            m_plain.start();
            return;
        }
        auto *n = new QSocketNotifier(m_fd, QSocketNotifier::Read, owner);
        QObject::connect(n, &QSocketNotifier::activated, owner, [this] {
            uint64_t turns = 0;
            // ECANCELED: the clock was set, or the computer woke
            if (::read(m_fd, &turns, sizeof turns) < 0 && errno == EAGAIN) return;
            arm();
            m_tick();
        });
    }

private:
    bool arm()
    {
        timespec now{};
        ::clock_gettime(CLOCK_REALTIME, &now);
        itimerspec t{};
        t.it_value.tv_sec = (now.tv_sec / 60 + 1) * 60;      // (time zones are whole minutes off, all but a few historic ones)
        t.it_interval.tv_sec = 60;
        return ::timerfd_settime(m_fd, TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET, &t, nullptr) == 0;
    }

    int m_fd = -1;
    std::function<void()> m_tick;
    QTimer m_plain;
};
}
