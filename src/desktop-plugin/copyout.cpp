#include "copyout.hpp"

#include <cstring>

zirah_copyout *zirah_copyout::one = nullptr;

void zirah_copyout::listen(listener_t& to, wl_signal& signal, wl_notify_func_t call)
{
    to.self = this;
    to.link.notify = call;
    // At the head: wl_signal_add would put it after Wayfire's
    wl_list_insert(&signal.listener_list, &to.link.link);
}

void zirah_copyout::init(wlr_seat *on, zirah_once::clients_t *known, std::function<bool()> may)
{
    seat    = on;
    clients = known;
    allowed = std::move(may);
    one     = this;
    // (The listener is the first thing in each)
    listen(selection, seat->events.request_set_selection, [] (wl_listener *l, void *data)
    {
        reinterpret_cast<listener_t*>(l)->self->on_selection(
            static_cast<wlr_seat_request_set_selection_event*>(data));
    });
    listen(primary, seat->events.request_set_primary_selection, [] (wl_listener *l, void *data)
    {
        reinterpret_cast<listener_t*>(l)->self->on_primary(
            static_cast<wlr_seat_request_set_primary_selection_event*>(data));
    });
    listen(drag, seat->events.request_start_drag, [] (wl_listener *l, void *data)
    {
        reinterpret_cast<listener_t*>(l)->self->on_drag(
            static_cast<wlr_seat_request_start_drag_event*>(data));
    });
    // Something was copied outside: what a once-locker's programs copied for
    // themselves is old now
    listen(selected, seat->events.set_selection, [] (wl_listener *l, void*)
    {
        auto self = reinterpret_cast<listener_t*>(l)->self;
        if (self->seat->selection_source)
        {
            self->let_go(false, [] (const held_t&) { return true; });
        }
    });
    listen(primary_selected, seat->events.set_primary_selection, [] (wl_listener *l, void*)
    {
        auto self = reinterpret_cast<listener_t*>(l)->self;
        if (self->seat->primary_selection_source)
        {
            self->let_go(true, [] (const held_t&) { return true; });
        }
    });
}

void zirah_copyout::fini()
{
    for (auto l : {&selection, &primary, &drag, &selected, &primary_selected})
    {
        wl_list_remove(&l->link.link);
    }

    for (auto& h : held)
    {
        wl_list_remove(&h.gone.link);
    }

    held.clear();
    dragging = nullptr;
    one = nullptr;
}

void zirah_copyout::hold(void *source, wl_signal& destroyed, wl_client *client, bool middle)
{
    for (auto& h : held)
    {
        if (h.source == source)
        {
            return;
        }
    }

    // What this locker copied before is replaced by it
    let_go(middle, [&] (const held_t& h) { return clients->together(h.client, client); });
    held.push_back({{}, this, source, client, middle});
    auto& h = held.back();
    h.gone.notify = [] (wl_listener *l, void*)
    {
        auto it = reinterpret_cast<held_t*>(l);
        wl_list_remove(&it->gone.link);
        it->self->held.remove_if([&] (const held_t& other) { return &other == it; });
    };
    wl_signal_add(&destroyed, &h.gone);
}

void zirah_copyout::let_go(bool middle, const std::function<bool(const held_t&)>& which)
{
    std::list<void*> old;
    for (auto& h : held)
    {
        if ((h.middle == middle) && which(h))
        {
            old.push_back(h.source);
        }
    }

    for (auto source : old)     // (each takes itself off the list, above)
    {
        if (middle)
        {
            wlr_primary_selection_source_destroy(static_cast<wlr_primary_selection_source*>(source));
        } else
        {
            wlr_data_source_destroy(static_cast<wlr_data_source*>(source));
        }
    }
}

/**
 * Whether a program in a once-locker asks for this selection. wlroots 0.18's
 * event doesn't say who does. A @source is the user data of its protocol
 * object (@kind), so it's looked for among those programs' objects. Without
 * one ("nothing is selected any more") only the serial tells: that of a key or
 * click the program was sent. @who: that program.
 */
bool zirah_copyout::refuse(void *source, const char *kind, uint32_t serial, wl_client **who)
{
    if (allowed())
    {
        return false;
    }

    return clients->any([&] (wl_client *client)
    {
        if (!source)
        {
            auto here = wlr_seat_client_for_wl_client(seat, client);
            *who = client;
            return here && wlr_seat_client_validate_event_serial(here, serial);
        }

        struct look_t
        {
            void *source;
            const char *kind;
            bool found;
        } look{source, kind, false};
        wl_client_for_each_resource(client, [] (wl_resource *resource, void *data)
        {
            auto look = static_cast<look_t*>(data);
            if ((wl_resource_get_user_data(resource) == look->source) &&
                !std::strcmp(wl_resource_get_class(resource), look->kind))
            {
                look->found = true;
                return WL_ITERATOR_STOP;
            }

            return WL_ITERATOR_CONTINUE;
        }, &look);
        *who = client;
        return look.found;
    });
}

// Refused: the source stays the program's own, and the request becomes one for
// what is selected already. Wayfire passes that on and wlroots does nothing, so what
// the person had copied stays.

void zirah_copyout::on_selection(wlr_seat_request_set_selection_event *ev)
{
    wl_client *who = nullptr;
    if ((ev->source == seat->selection_source) || !refuse(ev->source, "wl_data_source", ev->serial, &who))
    {
        return;
    }

    if (ev->source)
    {
        hold(ev->source, ev->source->events.destroy, who, false);
    } else
    {
        let_go(false, [&] (const held_t& h) { return h.client == who; });
    }

    ev->source = seat->selection_source;
    ev->serial = seat->selection_serial;
}

void zirah_copyout::on_primary(wlr_seat_request_set_primary_selection_event *ev)
{
    wl_client *who = nullptr;
    if ((ev->source == seat->primary_selection_source) ||
        !refuse(ev->source, "zwp_primary_selection_source_v1", ev->serial, &who))
    {
        return;
    }

    if (ev->source)
    {
        hold(ev->source, ev->source->events.destroy, who, true);
    } else
    {
        let_go(true, [&] (const held_t& h) { return h.client == who; });
    }

    ev->source = seat->primary_selection_source;
    ev->serial = seat->primary_selection_serial;
}

// A drag may go on inside its own locker, so moving text about in a document
// works. Over any other window it's as over the bare desktop: that window is
// never told of it, and letting go there cancels it.

static const wlr_pointer_grab_interface *real_pointer;
static const wlr_touch_grab_interface *real_touch;
static wlr_pointer_grab_interface own_pointer;
static wlr_touch_grab_interface own_touch;

void zirah_copyout::on_drag(wlr_seat_request_start_drag_event *ev)
{
    dragging = nullptr;
    wlr_drag *what = ev->drag;
    if (!what || !what->seat_client || !clients->find(what->seat_client->client) || allowed())
    {
        return;
    }

    dragging     = what->seat_client->client;
    real_pointer = what->pointer_grab.interface;
    real_touch   = what->touch_grab.interface;
    own_pointer  = *real_pointer;
    own_touch    = *real_touch;
    own_pointer.enter = pointer_enter;
    own_touch.enter   = touch_enter;
    what->pointer_grab.interface = &own_pointer;
    what->touch_grab.interface   = &own_touch;
}

bool zirah_copyout::may_drop_on(wlr_surface *surface) const
{
    return surface && dragging && clients->together(dragging, wl_resource_get_client(surface->resource));
}

void zirah_copyout::pointer_enter(wlr_seat_pointer_grab *grab, wlr_surface *surface, double sx, double sy)
{
    if (one && one->may_drop_on(surface))
    {
        real_pointer->enter(grab, surface, sx, sy);
    } else
    {
        real_pointer->clear_focus(grab);
    }
}

void zirah_copyout::touch_enter(wlr_seat_touch_grab *grab, uint32_t time, wlr_touch_point *point)
{
    // (There's no clear_focus for a finger: it enters nothing instead)
    wlr_surface *surface = point->focus_surface;
    if (!one || !one->may_drop_on(surface))
    {
        point->focus_surface = nullptr;
    }

    real_touch->enter(grab, time, point);
    point->focus_surface = surface;
}
