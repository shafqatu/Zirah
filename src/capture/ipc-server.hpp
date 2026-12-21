#pragma once

// Wayfire's IPC socket ($WAYFIRE_SOCKET), served by Zirah instead of
// Wayfire's own ipc plugin, which answers every program in the session. Over
// it a program can list and watch every window's title, focus, move or close
// any window, change input devices and options, bind keys and switch off the
// capture protection of Zirah's own windows.
//
// This server answers only Zirah's own programs, recognised the way the gate
// recognises them (gate.hpp), from the credentials the kernel recorded when
// they connected (SO_PEERCRED): the shell by the inode of /proc/<pid>/exe
// and none of distrust()'s signs (another mount namespace, being traced,
// loader variables, code from outside /usr); Screenshot and the portal by
// the group zirah-capture they are installed setgid to (they connect once,
// at start, while they hold it). Each may call only what it uses:
//   /usr/bin/zirah-shell                   every method: it is the desktop
//                                           (dock, window list, theme and
//                                           effects, shortcuts, the red light)
//   /usr/bin/zirah-screenshot              the window list, the focused window
//                                           and screen, Scroll for me
//   /usr/libexec/xdg-desktop-portal-zirah  the window list (sharing a window)
// Any other program gets one error message and the connection is closed.
// Control Panel and the other apps change the desktop through the shell.
//
// The methods are Wayfire's and its plugins' own, registered in the shared
// method repository as for Wayfire's server, and the messages are the same (a
// 32-bit little-endian length, then JSON). Unlike Wayfire's server, a message
// that isn't what a method expects gets an error instead of taking the
// compositor down, and replies a client hasn't read yet wait for it instead
// of being cut off mid-message.
//
// The socket is in the person's private runtime folder
// ($XDG_RUNTIME_DIR/wayfire-<display>.socket), not in /tmp, where another
// account could take the name first. Like the gate's, the check is a snapshot
// taken when a program connects.

#include <wayfire/plugins/common/shared-core-data.hpp>
#include <wayfire/plugins/ipc/ipc-method-repository.hpp>

#include <wayland-server-core.h>

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace zirah_capture
{
class ipc_server_t
{
  public:
    /** Makes the socket and sets WAYFIRE_SOCKET for what the compositor starts. */
    ipc_server_t();
    ~ipc_server_t();
    ipc_server_t(const ipc_server_t&) = delete;
    ipc_server_t& operator =(const ipc_server_t&) = delete;

  private:
    struct client_t;
    wf::shared_data::ref_ptr_t<wf::ipc::method_repository_t> repo;
    int fd = -1;
    std::string path;
    wl_event_source *source = nullptr;
    wl_event_source *reaper = nullptr;
    std::vector<std::unique_ptr<client_t>> clients;
    std::map<std::string, int64_t> logged;   // when each refusal was last logged

    void accept_clients();
    void admit(int cfd);
    void remove(client_t *client);
    void reap_later();
    bool should_log(const std::string& what);

    static int on_listening(int fd, uint32_t mask, void *data);
    static int on_client(int fd, uint32_t mask, void *data);
    static void on_reap(void *data);
};
}
