#pragma once

// Wayfire's "wayfire/set-config-options" IPC method can change any option.
// Only Zirah's shell may call it (ipc-server.hpp), but the shell applies
// options from the person's ~/.config/zirah/session.json, which any app can
// write. Two options undo the rest of Zirah's protection: core/plugins (a
// path there loads any code into the compositor, where nothing is hidden
// from it) and core/xwayland (X11 lets programs read each other's windows
// and keys).
//
// The guard takes the method over from the ipc-rules plugin, with the same
// behaviour for every other option, and refuses those two. It also refuses
// "wayfire/create-headless-output": Zirah doesn't use it, and a screen
// nobody can see is a place to hide windows. Registered when the plugin
// starts and again once every plugin has started, so it wins whatever order
// the plugins load in.

#include <wayfire/plugins/common/shared-core-data.hpp>
#include <wayfire/plugins/ipc/ipc-method-repository.hpp>

#include <wayland-server-core.h>

namespace zirah_capture
{
class ipc_guard_t
{
  public:
    ipc_guard_t();
    ~ipc_guard_t();
    ipc_guard_t(const ipc_guard_t&) = delete;
    ipc_guard_t& operator =(const ipc_guard_t&) = delete;

  private:
    void install();
    static void idle_install(void *data);

    wf::shared_data::ref_ptr_t<wf::ipc::method_repository_t> ipc;
    wl_event_source *idle = nullptr;
    wf::ipc::method_callback set_config_options;
    wf::ipc::method_callback refuse_headless;
};

/** Whether an option may be changed over IPC. */
bool ipc_may_change(const std::string& option);
}
