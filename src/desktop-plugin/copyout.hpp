#pragma once

// What a program in a once-locker may hand to the others ("Open it just this
// once", src/once/CONTRACT.md): nothing, unless the person allowed it
// (zirah-desktop/once_copy_out). It can't set the clipboard or the
// middle-click selection, and what's dragged out of its window lands nowhere
// but in the same locker. Pasting and dropping into it work as ever.
//
// wlroots asks with a request_… signal and Wayfire says yes to each. These
// listeners stand before Wayfire's, so what's refused never becomes the seat's
// selection, and the shell's clipboard history (data-control) never hears of
// it. The app isn't told: it goes on offering what was copied to itself, so
// moving a paragraph inside a document works (and text stays selected: some
// apps drop the marking when their offer is cancelled). Nobody else is offered
// it. Once something is copied outside, the app's own offer is cancelled: the
// latest copy is what pastes, as anywhere. (18 Dec 2026)

#include "../decoration/once.hpp"

#include <functional>
#include <list>
#include <string>

class zirah_copyout
{
  public:
    void init(wlr_seat *seat, zirah_once::clients_t *clients, std::function<bool()> allowed);
    void fini();

  private:
    struct listener_t
    {
        wl_listener link;
        zirah_copyout *self;
    } selection, primary, drag, selected, primary_selected;

    // What a once-locker's program copied, known to it alone
    struct held_t
    {
        wl_listener gone;               // (the first thing in it)
        zirah_copyout *self;
        void *source;
        wl_client *client;
        bool middle;                    // the middle-click selection, not the clipboard
    };
    std::list<held_t> held;

    wlr_seat *seat = nullptr;
    zirah_once::clients_t *clients = nullptr;
    std::function<bool()> allowed;
    wl_client *dragging = nullptr;      // the once-locker's program whose drag goes on

    void listen(listener_t& to, wl_signal& signal, wl_notify_func_t call);
    bool refuse(void *source, const char *kind, uint32_t serial, wl_client **who);
    void hold(void *source, wl_signal& destroyed, wl_client *client, bool middle);
    void let_go(bool middle, const std::function<bool(const held_t&)>& which);
    void on_selection(wlr_seat_request_set_selection_event *ev);
    void on_primary(wlr_seat_request_set_primary_selection_event *ev);
    void on_drag(wlr_seat_request_start_drag_event *ev);
    bool may_drop_on(wlr_surface *surface) const;

    static zirah_copyout *one;         // for the grabs below, which carry no data of ours
    static void pointer_enter(wlr_seat_pointer_grab *grab, wlr_surface *surface, double sx, double sy);
    static void touch_enter(wlr_seat_touch_grab *grab, uint32_t time, wlr_touch_point *point);
};
