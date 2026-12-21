#pragma once
// "Open it just this once" (src/once/CONTRACT.md), what Zirah's window frames
// and desktop plugin (src/desktop-plugin) share. (18 Dec 2026)
#include "../once/onceclient.hpp"

#include <wayfire/core.hpp>
#include <wayfire/geometry.hpp>
#include <wayfire/nonstd/wlroots-full.hpp>

#include <cerrno>
#include <csignal>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace zirah_once
{
/**
 * The "Just this once" chip on a window's title bar was clicked or tapped.
 * Emitted on: core, by the frames. The desktop plugin tells the shell (IPC).
 */
struct chip_signal
{
    std::string once;       // the once-locker's id
    std::string output;     // the screen the window is on
    wf::geometry_t box;     // the chip, in that screen's own points
};

/**
 * The Wayland connections that belong to once-lockers, through
 * wf::shared_data::ref_ptr_t<zirah_once::clients_t> (one list for both plugins).
 *
 * Each connection is looked up once, as it's made, not when the answer is
 * needed: all the compositor ever learns is the process that connected, and a
 * program could connect, hand the connection to a child and end, leaving a
 * number that says nothing (or is another program's by then). One that has
 * ended before it could even be looked at is taken for a once-locker's, of no
 * known one: a program waits for the compositor's first answer before it does
 * anything, so only one that wants to hide is that quick.
 */
class clients_t
{
  public:
    clients_t()
    {
        created.self = this;
        created.listener.notify = [] (wl_listener *listener, void *data)
        {
            // (the listener is the first thing in it)
            reinterpret_cast<created_t*>(listener)->self->look_up(static_cast<wl_client*>(data));
        };

        wl_display *display = wf::get_core().display;
        wl_client *client;
        wl_client_for_each(client, wl_display_get_client_list(display))
        {
            look_up(client);
        }

        wl_display_add_client_created_listener(display, &created.listener);
    }

    ~clients_t()
    {
        wl_list_remove(&created.listener.link);
        for (auto& [client, known] : list)
        {
            wl_list_remove(&known->gone.link);
        }
    }

    clients_t(const clients_t&) = delete;
    clients_t& operator =(const clients_t&) = delete;

    /** The once-locker's id, "" for one that can't be told, or nothing for everyone else's programs. */
    std::optional<std::string> find(wl_client *client) const
    {
        auto it = client ? list.find(client) : list.end();
        return it == list.end() ? std::optional<std::string>{} : it->second->id;
    }

    /** Both in the same once-locker (or the same program). */
    bool together(wl_client *a, wl_client *b) const
    {
        const auto one = find(a), other = find(b);
        return (a == b) || (one && other && !one->empty() && (*one == *other));
    }

    /** Calls what(client) for each, until it answers true; whether one did. */
    template<class What> bool any(const What& what) const
    {
        for (const auto& [client, known] : list)
        {
            if (what(client))
            {
                return true;
            }
        }

        return false;
    }

  private:
    struct known_t
    {
        wl_listener gone;
        clients_t *self;
        wl_client *client;
        std::string id;
    };

    struct created_t
    {
        wl_listener listener;
        clients_t *self;
    } created;

    std::map<wl_client*, std::unique_ptr<known_t>> list;

    void look_up(wl_client *client)
    {
        pid_t pid = 0;
        wl_client_get_credentials(client, &pid, nullptr, nullptr);
        std::string id = zirah_once_id(pid);
        if (id.empty() && !((pid > 0) && (kill(pid, 0) == -1) && (errno == ESRCH)))
        {
            return;
        }

        auto known = std::make_unique<known_t>();
        known->self   = this;
        known->client = client;
        known->id     = std::move(id);
        known->gone.notify = [] (wl_listener *listener, void*)
        {
            auto *known = reinterpret_cast<known_t*>(listener);
            wl_list_remove(&known->gone.link);
            known->self->list.erase(known->client);
        };
        wl_client_add_destroy_listener(client, &known->gone);
        list[client] = std::move(known);
    }
};
}
