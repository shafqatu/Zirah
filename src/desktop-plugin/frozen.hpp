#pragma once

// Apps that stop answering (the helper's "Paint isn't answering", 12 Dec 2026).
//
// A second after a click, a tap or a key in a window, its app is asked whether
// it still reads what it's sent (xdg-shell's ping; asked right away it would
// often answer before the click itself hung it). An app that hasn't answered
// eight seconds after the click is frozen: all its windows turn grey, and the
// shell is told (IPC event "zirah-desktop"), which brings the card. As soon as
// it answers, the colours come back and the shell hears that too.
//
// Nothing is asked of an app nobody is using, so this costs nothing at rest: a
// question and two or three timer ticks for a click, at most one every few
// seconds while typing.
//
//   zirah-desktop/watch         events from now on; answers with the frozen ones
//   zirah-desktop/asked {id}    the shell asked this window to close
//
//   {event: "zirah-desktop", kind: "frozen", id, pid, app-id, why: click|key|close, seconds}
//   {event: "zirah-desktop", kind: "again",  id}      clicked again while frozen
//   {event: "zirah-desktop", kind: "answers", id}     it answers again
//
// Whoever watches also hears of the chip of a window opened just this once
// (desktop.cpp, src/once/CONTRACT.md):
//   {event: "zirah-once", kind: "chip", once, output, x, y, width, height}
// and of a window's menu asked for (its frame's Window word or a right click
// on its row, src/decoration; or the app's own xdg show_window_menu), at x, y
// on the whole desktop:
//   {event: "zirah-window", kind: "menu", view, output, x, y}
// and of the Arrange card asked for under a window's maximize button, and the
// pointer while it's open (arrange.hpp):
//   {event: "zirah-window", kind: "arrange", view, output, x, y, width, height, how}
//   {event: "zirah-window", kind: "arrange-pointer", inside, pressed}
//   {event: "zirah-window", kind: "arrange-esc"}

#include <wayfire/core.hpp>
#include <wayfire/plugins/common/shared-core-data.hpp>
#include <wayfire/plugins/ipc/ipc-method-repository.hpp>
#include <wayfire/signal-definitions.hpp>
#include <wayfire/util.hpp>
#include <wayfire/view.hpp>

#include <wayfire/nonstd/wlroots-full.hpp>

#include <chrono>
#include <set>
#include <string>
#include <vector>

class zirah_frozen
{
  public:
    void init();
    void fini();
    /** An event for everyone who called zirah-desktop/watch. */
    void tell_watchers(const nlohmann::json& ev);

  private:
    using clock = std::chrono::steady_clock;

    struct app_t
    {
        wl_client *client = nullptr;
        pid_t pid = 0;
        uint32_t view_id = 0;       // the window that was clicked
        std::string why;
        clock::time_point since;    // the click it hasn't answered
        bool asked  = false;
        bool frozen = false;
    };

    std::vector<app_t> apps;        // only the ones being asked, and the frozen ones
    wl_client *typed_in = nullptr;  // the app the keys went to when it was last asked…
    clock::time_point typed_at;     // …and when: not asked again at every key
    wf::wl_timer<true> timer;

    wf::shared_data::ref_ptr_t<wf::ipc::method_repository_t> ipc;
    std::set<wf::ipc::client_interface_t*> watchers;

    void used(wayfire_view view, const std::string& why);
    bool tick();
    wayfire_view window_of(const app_t& app) const;
    void grey(const app_t& app, bool on);
    void tell(const app_t& app, const std::string& kind);
    nlohmann::json describe(const app_t& app) const;

    wf::signal::connection_t<wf::post_input_event_signal<wlr_pointer_button_event>> on_button =
        [this] (wf::post_input_event_signal<wlr_pointer_button_event> *ev)
    {
        if (ev->event->state == WL_POINTER_BUTTON_STATE_PRESSED)
        {
            used(wf::get_core().get_cursor_focus_view(), "click");
        }
    };

    wf::signal::connection_t<wf::post_input_event_signal<wlr_touch_down_event>> on_touch =
        [this] (wf::post_input_event_signal<wlr_touch_down_event>*)
    {
        used(wf::get_core().get_touch_focus_view(), "click");
    };

    wf::signal::connection_t<wf::post_input_event_signal<wlr_keyboard_key_event>> on_key;

    wf::ipc::method_callback_full ipc_watch;
    wf::ipc::method_callback ipc_asked;
    wf::signal::connection_t<wf::ipc::client_disconnected_signal> on_client_disconnected =
        [this] (wf::ipc::client_disconnected_signal *ev) { watchers.erase(ev->client); };
};
