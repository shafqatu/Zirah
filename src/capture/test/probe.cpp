// zirah-capture-probe: lists the Wayland globals this program is offered and
// fails if it sees one that only certain programs may have (reading the
// screen, typing or clicking for others, the clipboard in the background,
// locking, other windows' list, screens and colours). Run as an ordinary
// (not allowlisted) program it checks the plugin's global filter. Not
// installed.
#include <wayland-client.h>

#include <cstdio>
#include <cstring>

namespace {
int forbidden = 0;

void global(void *, wl_registry *, uint32_t, const char *interface, uint32_t version)
{
    static const char *const restricted[] = {
        "zirah_capture_manager_v1",
        "zwlr_screencopy_manager_v1",
        "zwlr_export_dmabuf_manager_v1",
        "zwp_virtual_keyboard_manager_v1",
        "zwlr_virtual_pointer_manager_v1",
        "zwlr_data_control_manager_v1",
        "ext_data_control_manager_v1",
        "zwp_input_method_manager_v2",
        // Wayfire's input-method-v1 plugin (Fcitx 5 only)
        "zwp_input_method_v1",
        "zwp_input_panel_v1",
        "ext_session_lock_manager_v1",
        "zwlr_gamma_control_manager_v1",
        "zwlr_output_power_manager_v1",
        "zwlr_output_manager_v1",
        "zwlr_foreign_toplevel_manager_v1",
        "ext_foreign_toplevel_list_v1",
        "ext_image_copy_capture_manager_v1",
        "ext_output_image_capture_source_manager_v1",
        "ext_foreign_toplevel_image_capture_source_manager_v1",
    };
    bool reads = false;
    for (const char *name : restricted) reads = reads || !strcmp(interface, name);
    printf("%s %s v%u\n", reads ? "SEEN " : "     ", interface, version);
    forbidden += reads;
}
void globalRemove(void *, wl_registry *, uint32_t) {}
const wl_registry_listener listener = {global, globalRemove};
} // namespace

int main()
{
    wl_display *display = wl_display_connect(nullptr);
    if (!display) {
        fprintf(stderr, "no Wayland display\n");
        return 2;
    }
    wl_registry *registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &listener, nullptr);
    wl_display_roundtrip(display);
    wl_registry_destroy(registry);
    wl_display_disconnect(display);
    printf(forbidden ? "FAIL: %d restricted globals offered\n" : "ok: no restricted globals offered\n",
           forbidden);
    return forbidden ? 1 : 0;
}
