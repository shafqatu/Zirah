// Zirah's desktop plugin for Wayfire: zoom and inverted colours (Control
// Panel › Accessibility) and hot corners (› Desktop & Dock), each switched on
// and off by the shell over IPC (wayfire/set-config-options, zirah-desktop/…).
//
// Zoom: hold the modifier (Super) and turn the mouse wheel, anywhere; the
// screen magnifies around the pointer. Inverted colours: the whole screen,
// light becomes dark. Both are Wayfire's own zoom and invert plugins (MIT, see
// LICENSE.wayfire) with an on/off switch, since Wayfire's own invert can only
// be toggled by a key and its zoom can't be turned off at all.
//
// Hot corners: Wayfire's own hotspots follow only relative pointer motion, so
// a pointer that reports where it is instead (a virtual machine's, a tablet, a
// touchpad in absolute mode) never reaches them. These follow both, and run
// "zirah-shell --corner tl|bl|br --corner-screen ID" once each time the
// pointer rests in a corner; the shell does what that corner was set to, on
// that screen (Wayfire's output ID).
//
// Apps that stop answering turn grey, and the shell hears of it: frozen.hpp.
//
// Apps that draw only at whole sizes (1x, 2x) get the next one up on a screen
// at 125-175 %, as in sway, not the one below: wholescale.hpp.
//
// When a screen's size changes, the windows on it are told, so they draw at
// the new one instead of being stretched to it, and the ones that no longer fit
// are brought back onto it; maximized ones and the ones Arrange put in a part
// fill the same part of the new free area. A window that grows by itself, or
// opens too big, is kept on the screen too, and one that opens over the dock
// but fits beside it is put there.
//
// Windows keep the sizes their apps allow, whoever resizes them: sizes.hpp.
//
// While the person drags a window bigger or smaller, the app is told so
// (xdg-shell's resizing state), which Windows programs need to follow the
// drag: resizing.hpp.
//
// A window opened just this once can't put anything on the clipboard
// (copyout.hpp), and the shell hears of a click on its chip.
//
// The Arrange card under a window's maximize button: asked for by a frame
// Zirah draws or by an app's own title bar, placed by the shell (arrange.hpp).
#include "arrange.hpp"
#include "copyout.hpp"
#include "frozen.hpp"
#include "resizing.hpp"
#include "sizes.hpp"
#include "wholescale.hpp"

#include <wayfire/per-output-plugin.hpp>
#include <wayfire/output.hpp>
#include <wayfire/opengl.hpp>
#include <wayfire/render-manager.hpp>
#include <wayfire/option-wrapper.hpp>
#include <wayfire/util/duration.hpp>
#include <wayfire/core.hpp>
#include <wayfire/output-layout.hpp>
#include <wayfire/signal-definitions.hpp>
#include <wayfire/toplevel.hpp>
#include <wayfire/toplevel-view.hpp>
#include <wayfire/workarea.hpp>
#include <wayfire/workspace-set.hpp>
#include <wayfire/scene.hpp>
#include <wayfire/txn/transaction-manager.hpp>
#include <wayfire/unstable/wlr-surface-node.hpp>
#include <wayfire/util.hpp>
#include <wayfire/nonstd/wlroots-full.hpp>
extern "C" {
#include <wlr/interfaces/wlr_output.h>
}
#include <drm_fourcc.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

static const char *vertex_shader = R"(
#version 100
attribute mediump vec2 position;
attribute highp vec2 uvPosition;
varying highp vec2 uvpos;
void main() {
    gl_Position = vec4(position.xy, 0.0, 1.0);
    uvpos = uvPosition;
}
)";

static const char *fragment_shader = R"(
#version 100
varying highp vec2 uvpos;
uniform sampler2D smp;
void main()
{
    mediump vec4 tex = texture2D(smp, uvpos);
    gl_FragColor = vec4(1.0 - tex.r, 1.0 - tex.g, 1.0 - tex.b, 1.0);
}
)";

// The graphics' own pointer (a cursor plane) when Wayfire draws in software.
//
// Without a usable GPU (a virtual machine's virtio-gpu, a card Mesa can't
// drive) Wayfire renders with llvmpipe, and every buffer it gets is a plain
// "dumb" one, laid out line by line. wlroots 0.18 asks for such a (linear)
// buffer for the pointer, but Mesa then reports its layout as the driver's
// implicit one (DRM_FORMAT_MOD_INVALID), and wlroots takes only linear buffers
// on a cursor plane ("cannot be scanned out"). So it drew the pointer into the
// screen itself, and every movement redrew that part of the screen in
// software: ~90 frames a second while the mouse moves, a fifth of a core in
// QEMU (9 Dec 2026). A dumb buffer's implicit layout is linear, so with
// software rendering the cursor plane is told it takes those too, as wlroots
// already tells every other plane. Not where the pointer plane is known to go
// missing: zirah-session sets WLR_NO_HARDWARE_CURSORS there, and wlroots then
// never offers it a buffer.
static bool rendering_in_software()
{
    OpenGL::render_begin();
    const char *renderer = (const char*)glGetString(GL_RENDERER);
    const bool software  = renderer &&
        (std::strstr(renderer, "llvmpipe") || std::strstr(renderer, "softpipe"));
    OpenGL::render_end();
    return software;
}

static void accept_implicit_pointer_buffers(wlr_output *handle)
{
    if (!wlr_output_is_drm(handle) || !handle->impl->get_cursor_formats)
    {
        return;
    }

    // The cursor plane's own list, the one wlroots checks a pointer buffer against
    auto *formats = const_cast<wlr_drm_format_set*>(
        handle->impl->get_cursor_formats(handle, WLR_BUFFER_CAP_DMABUF));
    if (!formats)
    {
        return;
    }

    std::vector<uint32_t> linear_only;
    for (size_t i = 0; i < formats->len; i++)
    {
        const uint32_t f = formats->formats[i].format;
        if (wlr_drm_format_set_has(formats, f, DRM_FORMAT_MOD_LINEAR) &&
            !wlr_drm_format_set_has(formats, f, DRM_FORMAT_MOD_INVALID))
        {
            linear_only.push_back(f);
        }
    }

    // (Adding can move the list, so after looking through it)
    for (uint32_t f : linear_only)
    {
        wlr_drm_format_set_add(formats, f, DRM_FORMAT_MOD_INVALID);
    }

    if (!linear_only.empty())
    {
        LOGI("zirah-desktop: the pointer on ", handle->name,
            " can use the cursor plane (software rendering)");
    }
}

// A pointer drawn larger than the cursor plane, at any display size (12 Dec 2026).
//
// wlroots 0.18 picks the plane's size by the pointer picture's own pixels, then
// draws the picture into it at its size on the screen (render_cursor_buffer). A
// picture with fewer pixels than it is shown with fits the first test and not
// the second, and only its top-left part shows: an X app's 48-pixel pointer
// (Xcursor sizes it from Xft.dpi, 216 at 2.25) is drawn 108 pixels wide into
// QEMU's 64 × 64 plane. Any app whose pointer picture is made for a smaller
// scale than the screen's can do it, at any fractional or whole scale: X apps
// (Xwayland's pointers are always at scale 1), Wine's, Zirah's larger pointer
// sizes. True when the plane wlroots would pick can't hold the drawn pointer.
static bool pointer_cut_off(wlr_output *handle, const wlr_output_cursor *cursor)
{
    if (!cursor->enabled || !cursor->texture)
    {
        return false;
    }

    size_t count = 0;
    const wlr_output_cursor_size *sizes = handle->impl->get_cursor_sizes(handle, &count);
    // As drawn into the plane's buffer (turned with a turned screen)
    int width  = cursor->width;
    int height = cursor->height;
    if (handle->transform & WL_OUTPUT_TRANSFORM_90)
    {
        std::swap(width, height);
    }

    for (size_t i = 0; i < count; i++)
    {
        // wlroots' own choice: the first size the picture's pixels fit
        if (((int)cursor->texture->width <= sizes[i].width) &&
            ((int)cursor->texture->height <= sizes[i].height))
        {
            return width > sizes[i].width || height > sizes[i].height;
        }
    }

    // Too large for every size: wlroots draws it with the screen itself
    return false;
}

// The least a window's app allows (its surface's, 0 for none), with a Windows
// program's floor when it says none (sizes.hpp's least_for)
static wf::dimensions_t least_of(wayfire_toplevel_view view)
{
    wf::dimensions_t least = view->toplevel()->get_min_size();
    const wf::dimensions_t most = view->toplevel()->get_max_size();
    zirah_sizes::least_for(view->get_app_id(), least.width, least.height, most.width, most.height);
    return least;
}

class zirah_desktop_screen : public wf::per_output_plugin_instance_t
{
    // Such a pointer is drawn with the screen instead (software), that picture only:
    // locking and unlocking at once takes it off the plane, and wlroots tries the
    // plane again with the next picture (a lock held until a fitting one came
    // would leave even that one off the plane, which costs CPU in a VM). Checked
    // before each frame is drawn, so the pointer is drawn into that frame and the
    // cut-off one isn't shown; and at the frame wlroots asks for when it puts a
    // picture on the plane, in case Wayfire commits that one without drawing.
    wf::effect_hook_t pointer_check = [this] { take_cut_off_pointer_off_plane(); };
    wf::wl_listener_wrapper on_frame;
    bool watching_pointer = false;

    void take_cut_off_pointer_off_plane()
    {
        wlr_output *handle = output->handle;
        if (handle->hardware_cursor && pointer_cut_off(handle, handle->hardware_cursor))
        {
            wlr_output_lock_software_cursors(handle, true);
            wlr_output_lock_software_cursors(handle, false);
        }
    }

    void watch_pointer_size()
    {
        wlr_output *handle = output->handle;
        if (!wlr_output_is_drm(handle) || !handle->impl->get_cursor_sizes)
        {
            return;
        }

        watching_pointer = true;
        output->render->add_effect(&pointer_check, wf::OUTPUT_EFFECT_PRE);
        on_frame.set_callback([this] (void*) { take_cut_off_pointer_off_plane(); });
        on_frame.connect(&handle->events.frame);
    }

    // ---- the strip past the last whole point ------------------------------
    //
    // wlroots 0.18 makes a screen's size in points by dropping the fraction
    // (wlr_output_effective_resolution: 2146 pixels at 2.25 are 953 points, not
    // 953.78), and Wayfire draws nothing past the last whole point: a row or two
    // at the bottom, or columns at the right, stay black at a fractional scale
    // (2146 rows at 2.25, 1504 at 1.5). Each frame the last drawn row and column
    // are stretched over that strip, and when they changed the strip is marked
    // changed with them, so the screen (or a VM's window) is sent it too (12 Dec
    // 2026). The hooks are there only while a screen has such a strip: an
    // overlay hook keeps Wayfire from scanning a full-screen app out directly.
    wf::effect_hook_t edge_damage = [this] { damage_edge_strip(); };
    wf::effect_hook_t edge_fill   = [this] { fill_edge_strip(); };
    bool edge_hooks_set = false;

    struct edge_t
    {
        wlr_box points;   // the screen in points
        int width, height, drawn_width, drawn_height;   // the buffer, and what Wayfire draws of it
    };

    bool edge_strip(edge_t& e) const
    {
        wlr_output *handle = output->handle;
        if (handle->transform != WL_OUTPUT_TRANSFORM_NORMAL)
        {
            return false;
        }

        e.points = output->get_relative_geometry();
        e.width  = handle->width;
        e.height = handle->height;
        e.drawn_width  = std::min(e.width, (int)std::floor(e.points.width * handle->scale));
        e.drawn_height = std::min(e.height, (int)std::floor(e.points.height * handle->scale));
        return e.drawn_width > 0 && e.drawn_height > 0 &&
               (e.drawn_width < e.width || e.drawn_height < e.height);
    }

    void update_edge_hooks()
    {
        edge_t e;
        const bool want = edge_strip(e);
        if (want == edge_hooks_set)
        {
            return;
        }

        if (want)
        {
            output->render->add_effect(&edge_damage, wf::OUTPUT_EFFECT_DAMAGE);
            output->render->add_effect(&edge_fill, wf::OUTPUT_EFFECT_OVERLAY);
            LOGI("zirah-desktop: ", output->handle->name, " draws ", e.drawn_width, "x", e.drawn_height,
                " of ", e.width, "x", e.height, "; the rest is filled from the edge");
        } else
        {
            output->render->rem_effect(&edge_damage);
            output->render->rem_effect(&edge_fill);
        }

        edge_hooks_set = want;
        output->render->damage_whole();
    }

    // Before the frame: the last row or column of points is to be redrawn,
    // so the strip beyond it is sent with it
    void damage_edge_strip()
    {
        edge_t e;
        if (!edge_strip(e))
        {
            return;
        }

        const wf::region_t scheduled = output->render->get_scheduled_damage();
        const int pw = e.points.width, ph = e.points.height;
        if ((e.drawn_height < e.height) && !(scheduled & wlr_box{0, ph - 1, pw, 1}).empty())
        {
            output->render->damage(wlr_box{0, ph, pw + 1, 1}, false);
        }

        if ((e.drawn_width < e.width) && !(scheduled & wlr_box{pw - 1, 0, 1, ph}).empty())
        {
            output->render->damage(wlr_box{pw, 0, 1, ph + 1}, false);
        }
    }

    // After the scene is drawn: the strip copies the pixels next to it. GLES
    // can't copy within one buffer, so the edge goes out to a buffer of its
    // own and comes back stretched.
    wf::framebuffer_t edge_column, edge_row;

    void copy_out_and_back(const wf::framebuffer_t& fb, wf::framebuffer_t& edge,
        wlr_box from, wlr_box to)
    {
        edge.allocate(from.width, from.height);
        GL_CALL(glBindFramebuffer(GL_READ_FRAMEBUFFER, fb.fb));
        GL_CALL(glBindFramebuffer(GL_DRAW_FRAMEBUFFER, edge.fb));
        GL_CALL(glBlitFramebuffer(from.x, from.y, from.x + from.width, from.y + from.height,
            0, 0, from.width, from.height, GL_COLOR_BUFFER_BIT, GL_NEAREST));
        GL_CALL(glBindFramebuffer(GL_READ_FRAMEBUFFER, edge.fb));
        GL_CALL(glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fb.fb));
        GL_CALL(glBlitFramebuffer(0, 0, from.width, from.height,
            to.x, to.y, to.x + to.width, to.y + to.height, GL_COLOR_BUFFER_BIT, GL_NEAREST));
    }

    void fill_edge_strip()
    {
        edge_t e;
        if (!edge_strip(e))
        {
            return;
        }

        const wf::render_target_t fb = output->render->get_target_framebuffer();
        // (Wayfire's buffers hold the screen top row first: GL's row 0 is the
        // screen's top, as read back from them)
        OpenGL::render_begin(fb);
        GL_CALL(glDisable(GL_SCISSOR_TEST));
        if (e.drawn_width < e.width)
        {
            copy_out_and_back(fb, edge_column, {e.drawn_width - 1, 0, 1, e.drawn_height},
                {e.drawn_width, 0, e.width - e.drawn_width, e.drawn_height});
        }

        if (e.drawn_height < e.height)
        {
            copy_out_and_back(fb, edge_row, {0, e.drawn_height - 1, e.width, 1},
                {0, e.drawn_height, e.width, e.height - e.drawn_height});
        }

        OpenGL::render_end();
    }

    // ---- windows learn the screen's new size ------------------------------
    //
    // Wayfire 0.9 tells a window how big to draw (fractional-scale-v1) only when
    // it comes onto a screen (wlr_surface_node_t::update_pending_outputs), not
    // when the size of the screen it's on changes. Whatever was open kept drawing
    // at the old size and was stretched to the new one: soft text and icons. The
    // desktop itself always was, on a screen that isn't at 100%, since it sets
    // the size after it has started (applyDisplays in the shell; 19 Dec 2026).
    // The same two messages as Wayfire's, for the largest screen a window is on.
    static void tell_scale(wf::scene::node_t *node)
    {
        if (auto surface_node = dynamic_cast<wf::scene::wlr_surface_node_t*>(node))
        {
            if (wlr_surface *surface = surface_node->get_surface())
            {
                float scale = 0;
                wlr_surface_output *on;
                wl_list_for_each(on, &surface->current_outputs, link)
                {
                    scale = std::max(scale, on->output->scale);
                }

                if (scale > 0)
                {
                    scale = std::max(scale, 1.0f);
                    wlr_fractional_scale_v1_notify_scale(surface, scale);
                    // (the next whole size up, as wholescale.hpp has Wayfire's own
                    // call do; LibreOffice's windows keep the size they opened with)
                    wlr_surface_set_preferred_buffer_scale(surface,
                        zirah_whole_scale::for_surface(surface, zirah_whole_scale::whole(scale)));
                }
            }
        }

        for (auto& child : node->get_children())
        {
            tell_scale(child.get());
        }
    }

    // ---- windows stay on the screen ---------------------------------------
    //
    // Wayfire keeps a window's place in proportion when the screen's size in
    // points changes (change_output_geometry), but not its size: at 125% a window
    // that fitted at 100% ran off the bottom edge (19 Dec 2026). The ones that no
    // longer fit between the bar and the dock are moved and, only when that isn't
    // enough, made smaller, never below what the app allows. What they had before
    // is kept, so going back (or not keeping the new size in Control Panel) puts
    // them back where they were, unless they were moved or resized meanwhile.
    // Full-screen windows and snapped ones follow by themselves (Wayfire, grid).
    struct fitted_t : public wf::custom_data_t
    {
        double x, y;               // the place it had, as a part of the screen
        wf::dimensions_t size;     // and its size
        wf::geometry_t given;      // what it got instead
        wf::dimensions_t screen;   // on a screen this large
    };

    wf::dimensions_t screen_size{0, 0};
    wf::wl_idle_call fit_idle;

    void fit_windows()
    {
        const wf::dimensions_t old = screen_size;
        screen_size = wf::dimensions(output->get_relative_geometry());
        if ((old == screen_size) || (old.width <= 0) || (old.height <= 0) ||
            (screen_size.width <= 0) || (screen_size.height <= 0))
        {
            return;
        }

        const wf::geometry_t area = output->workarea->get_workarea();
        for (auto& view : output->wset()->get_views(wf::WSET_MAPPED_ONLY))
        {
            if (view->pending_tiled_edges() || view->pending_fullscreen())
            {
                continue;
            }

            const wf::geometry_t now = view->get_pending_geometry();
            // The desktop it's on (they lie side by side), by its middle before the change
            const double left = 1.0 * now.x * old.width / screen_size.width;
            const double top  = 1.0 * now.y * old.height / screen_size.height;
            const int page_x  = std::floor((left + now.width / 2.0) / old.width) * screen_size.width;
            const int page_y  = std::floor((top + now.height / 2.0) / old.height) * screen_size.height;

            double x = now.x - page_x;
            double y = now.y - page_y;
            wf::dimensions_t size = wf::dimensions(now);
            if (auto had = view->get_data<fitted_t>())
            {
                // Still the size it was given (an app may round it, or stop at its smallest)?
                const auto ours = [] (int is, int given, int wanted) { return is >= given - 24 && is <= wanted; };
                if (ours(now.width, had->given.width, had->size.width) &&
                    ours(now.height, had->given.height, had->size.height))
                {
                    size = had->size;
                    const double put_x = 1.0 * had->given.x * screen_size.width / had->screen.width;
                    const double put_y = 1.0 * had->given.y * screen_size.height / had->screen.height;
                    if ((std::abs(put_x - x) <= 2) && (std::abs(put_y - y) <= 2))
                    {
                        x = had->x * screen_size.width;
                        y = had->y * screen_size.height;
                    }
                }
            }

            wf::geometry_t fit{int(std::round(x)), int(std::round(y)), now.width, now.height};
            if (view->get_allowed_actions() & wf::VIEW_ALLOW_RESIZE)
            {
                const wf::dimensions_t least = least_of(view);
                const auto frame = view->toplevel()->pending().margins;
                fit.width  = std::min(size.width, std::max(area.width, least.width + frame.left + frame.right));
                fit.height = std::min(size.height, std::max(area.height, least.height + frame.top + frame.bottom));
            }

            // (One that can't be small enough keeps its title bar on the screen)
            fit.x = std::max(area.x, std::min(fit.x, area.x + area.width - fit.width));
            fit.y = std::max(area.y, std::min(fit.y, area.y + area.height - fit.height));

            if ((wf::dimensions(fit) == size) && (std::abs(fit.x - x) <= 1) && (std::abs(fit.y - y) <= 1))
            {
                view->erase_data<fitted_t>();
            } else
            {
                auto keep = std::make_unique<fitted_t>();
                keep->x = x / screen_size.width;
                keep->y = y / screen_size.height;
                keep->size   = size;
                keep->given  = fit;
                keep->screen = screen_size;
                view->store_data(std::move(keep));
            }

            fit.x += page_x;
            fit.y += page_y;
            if (fit != now)
            {
                view->set_geometry(fit);
            }
        }
    }

    // ---- a window that grows by itself stays on the screen ------------------
    //
    // On Wayland an app can't move its own window, so one that makes itself
    // bigger grows from its top-left corner: the Calculator's bigger view ran
    // past the screen's right and bottom edges (24 Dec 2026). A window that
    // grows past the bar or the screen's edges, while nobody is moving or
    // resizing a window, is moved left and up, and only when that isn't enough
    // made smaller, never below what the app allows: it stays in the room a
    // maximized window gets, or no further past an edge than it already was.
    // When the app gives it its old size back, it goes back where it was, unless
    // it was moved meanwhile. One that opens bigger than that room (Wayfire's
    // place then puts it off both edges) is fitted the same way.
    struct grown_t : public wf::custom_data_t
    {
        wf::geometry_t before;     // its place and size before it grew
        wf::point_t given;         // the place it was given
    };

    static bool inside(wf::geometry_t g, wf::geometry_t area)
    {
        return (g.x >= area.x) && (g.y >= area.y) &&
               (g.x + g.width <= area.x + area.width) && (g.y + g.height <= area.y + area.height);
    }

    // The room between the bar and the edges of the desktop a window is on (they
    // lie side by side), by the window's middle
    wf::geometry_t room_for(wf::geometry_t g) const
    {
        wf::geometry_t area = output->workarea->get_workarea();
        const wf::dimensions_t s = wf::dimensions(output->get_relative_geometry());
        if ((s.width > 0) && (s.height > 0))
        {
            area.x += int(std::floor((g.x + g.width / 2.0) / s.width)) * s.width;
            area.y += int(std::floor((g.y + g.height / 2.0) / s.height)) * s.height;
        }

        return area;
    }

    static wf::geometry_t fitted(wayfire_toplevel_view view, wf::geometry_t g, wf::geometry_t area,
        bool smaller = true)
    {
        if (smaller && (view->get_allowed_actions() & wf::VIEW_ALLOW_RESIZE))
        {
            const wf::dimensions_t least = least_of(view);
            const auto frame = view->toplevel()->pending().margins;
            g.width  = std::min(g.width, std::max(area.width, least.width + frame.left + frame.right));
            g.height = std::min(g.height, std::max(area.height, least.height + frame.top + frame.bottom));
        }

        // (One that can't be small enough keeps its title bar on the screen)
        g.x = std::max(area.x, std::min(g.x, area.x + area.width - g.width));
        g.y = std::max(area.y, std::min(g.y, area.y + area.height - g.height));
        return g;
    }

    // A window that won't take the size it's given (an X11 or Windows program,
    // an app whose real smallest size is bigger than it says) would grow back,
    // be made smaller again, and so on at every frame: about 30 times a second
    // with a test window that puts its size back (25 Dec 2026). So the times it
    // comes back bigger than it was made are counted; after the third within
    // 2 s it is only moved, with its title bar on the screen, and then left
    // alone until the person moves or resizes it.
    struct refused_t : public wf::custom_data_t
    {
        wf::dimensions_t made{0, 0};   // the size it was last made
        int64_t first = 0;             // when it first came back bigger than that (ms)
        int times     = 0;             // and how often since
        bool alone    = false;         // given up on
    };

    // Where to put it: fitted, or only moved once it keeps refusing to be smaller
    static wf::geometry_t fit_or_move(wayfire_toplevel_view view, wf::geometry_t now, wf::geometry_t room)
    {
        wf::geometry_t fit = fitted(view, now, room);
        if (wf::dimensions(fit) == wf::dimensions(now))
        {
            return fit;
        }

        auto refused = view->get_data_safe<refused_t>();
        if ((refused->made.width > 0) &&
            ((now.width > refused->made.width) || (now.height > refused->made.height)))
        {
            const int64_t t = wf::get_current_time();
            if ((refused->times == 0) || (t - refused->first > 2000))
            {
                refused->times = 0;
                refused->first = t;
            }

            if (++refused->times > 2)
            {
                refused->alone = true;
                return fitted(view, now, room, false);
            }
        }

        refused->made = wf::dimensions(fit);
        return fit;
    }

    static void put(wayfire_toplevel_view view, wf::geometry_t now, wf::geometry_t g)
    {
        if (wf::dimensions(g) == wf::dimensions(now))
        {
            view->move(g.x, g.y);
        } else
        {
            view->set_geometry(g);
        }
    }

    bool left_alone(wayfire_toplevel_view view) const
    {
        return view && view->is_mapped() && (view->get_output() == output) &&
               !view->pending_tiled_edges() && !view->pending_fullscreen() &&
               !output->is_plugin_active("move") && !output->is_plugin_active("resize");
    }

    wf::signal::connection_t<wf::view_geometry_changed_signal> on_geometry_changed =
        [this] (wf::view_geometry_changed_signal *ev)
    {
        const wayfire_toplevel_view view = ev->view;
        if (!view)
        {
            return;
        }

        if (auto refused = view->get_data<refused_t>(); refused && refused->alone)
        {
            // Given up on, until the person moves or resizes it
            if (output->is_plugin_active("move") || output->is_plugin_active("resize"))
            {
                view->erase_data<refused_t>();
            }

            return;
        }

        if (!left_alone(view))
        {
            return;
        }

        const wf::geometry_t old = ev->old_geometry;
        const wf::geometry_t now = view->get_pending_geometry();
        if (auto had = view->get_data<grown_t>())
        {
            if ((std::abs(now.x - had->given.x) > 2) || (std::abs(now.y - had->given.y) > 2))
            {
                view->erase_data<grown_t>();             // moved since: it stays where it is
            } else if (wf::dimensions(now) == wf::dimensions(had->before))
            {
                const wf::geometry_t back = had->before;  // its old size again, so its old place
                view->erase_data<grown_t>();
                view->move(back.x, back.y);
                return;
            }
        }

        if ((now.width <= old.width) && (now.height <= old.height))
        {
            return;
        }

        // Growing never takes it further past an edge than it was (one put
        // partly off the screen by hand stays as far off as it was)
        wf::geometry_t room = room_for(old);
        const int left   = std::max(0, room.x - old.x);
        const int top    = std::max(0, room.y - old.y);
        const int right  = std::max(0, old.x + old.width - (room.x + room.width));
        const int bottom = std::max(0, old.y + old.height - (room.y + room.height));
        room = {room.x - left, room.y - top, room.width + left + right, room.height + top + bottom};
        if (inside(now, room))
        {
            return;
        }

        const wf::geometry_t fit = fit_or_move(view, now, room);
        if (fit == now)
        {
            return;
        }

        if (!view->get_data<grown_t>())
        {
            auto keep = std::make_unique<grown_t>();
            keep->before = old;
            view->store_data(std::move(keep));
        }

        // (Before it's put, so the change this makes is known as ours)
        view->get_data<grown_t>()->given = {fit.x, fit.y};
        put(view, now, fit);
    };

    // ---- a window opens clear of the dock ------------------------------------
    //
    // The dock keeps no room of its own: it slides away when a window covers it,
    // so a maximized window gets the whole height. Wayfire's place puts a new
    // window in the middle of the room under the bar, so one a little taller
    // than the room above the dock ran under it: Weather, 760 high at 1440 × 900,
    // covered its last 18 points, and the dock, when the pointer brought it up,
    // sat over Weather's last row of cards (25 Dec 2026). A window that fits
    // between the bar and the dock (or beside a dock on the left or right) opens
    // in the middle of that room instead; a bigger one stays where it was put.
    // Only a window Wayfire itself put in the middle is moved: never one the app
    // or a rule put somewhere (it isn't in the middle then), a dialog over its
    // window, or a maximized or full-screen one. The shell says where the dock
    // is: zirah-desktop/dock_room, "<screen> <x> <y> <width> <height>" as the
    // dock reports it, nothing when it always hides; a window that opens on
    // another screen isn't moved.
    wf::option_wrapper_t<std::string> dock_room{"zirah-desktop/dock_room"};

    // Where place's "center" (wayfire.ini) puts a window: the middle of the room
    // under the bar, worked out as Wayfire 0.9 does it
    static bool centred(wf::geometry_t g, wf::geometry_t area)
    {
        return (std::abs(g.x - (area.x + area.width / 2 - g.width / 2)) <= 1) &&
               (std::abs(g.y - (area.y + area.height / 2 - g.height / 2)) <= 1);
    }

    wf::geometry_t clear_of_dock(wf::geometry_t g, wf::geometry_t area)
    {
        std::istringstream in{std::string(dock_room)};
        std::string screen;
        wf::geometry_t dock{0, 0, 0, 0};
        if (!(in >> screen >> dock.x >> dock.y >> dock.width >> dock.height) || (screen != output->handle->name) ||
            (dock.width <= 0) || (dock.height <= 0))
        {
            return g;
        }

        // Which edge it's on (a long dock may come near two), then where it is on
        // the window's desktop
        const wf::dimensions_t s = wf::dimensions(output->get_relative_geometry());
        const bool bottom = dock.width >= dock.height;
        const bool left   = !bottom && (dock.x + dock.width / 2 < s.width / 2);
        const wf::geometry_t here = output->workarea->get_workarea();
        dock.x += area.x - here.x;
        dock.y += area.y - here.y;
        const bool covers = (g.x < dock.x + dock.width) && (dock.x < g.x + g.width) &&
            (g.y < dock.y + dock.height) && (dock.y < g.y + g.height);
        if (!covers)
        {
            return g;
        }

        wf::geometry_t room = area;
        if (bottom)
        {
            room.height = dock.y - area.y;
        } else if (left)
        {
            room.x     = dock.x + dock.width;
            room.width = area.x + area.width - room.x;
        } else
        {
            room.width = dock.x - area.x;
        }

        if ((g.width > room.width) || (g.height > room.height))
        {
            return g;
        }

        // In the middle across the dock, as place would have put it; along it,
        // where it was, inside the room
        if (bottom)
        {
            g.y = room.y + (room.height - g.height) / 2;
        } else
        {
            g.x = room.x + (room.width - g.width) / 2;
        }

        g.x = std::max(room.x, std::min(g.x, room.x + room.width - g.width));
        g.y = std::max(room.y, std::min(g.y, room.y + room.height - g.height));
        return g;
    }

    wf::signal::connection_t<wf::view_mapped_signal> on_mapped = [this] (wf::view_mapped_signal *ev)
    {
        const wayfire_toplevel_view view = wf::toplevel_cast(ev->view);
        if (!left_alone(view))
        {
            return;
        }

        const wf::geometry_t now  = view->get_pending_geometry();
        const wf::geometry_t area = room_for(now);
        if ((now.width > area.width) || (now.height > area.height))
        {
            const wf::geometry_t fit = fit_or_move(view, now, area);
            if (fit != now)
            {
                put(view, now, fit);
            }
        } else if (!view->parent && centred(now, area) && !view->get_data<refused_t>())
        {
            // (A dialog stays over the window it belongs to; left_alone() has
            // left out maximized and full-screen ones)
            const wf::geometry_t clear = clear_of_dock(now, area);
            if (clear != now)
            {
                view->move(clear.x, clear.y);
            }
        }
    };

    // ---- snapped windows follow the free area ------------------------------
    //
    // When the screen's free area changes (another scale or size, the bar's
    // room), Wayfire's grid puts the windows in its own halves and quarters
    // again, and fit_windows() the ones that float. A maximized window and one
    // Arrange put in a part itself (a third, beside a neighbour that needed
    // room: arrange.hpp's placed_t) were left as they were: at 150 % Zirah
    // Office (LibreOffice maximizes itself) and a window in a third ran past
    // the screen's edges (31 Dec 2026). Maximized ones fill the new area;
    // Arrange's go to the same part of it, beside their neighbours as Arrange
    // puts them (sizes.hpp, make_room), the ones put there first first. A
    // window that was resized or snapped elsewhere since is grid's or the
    // person's, and left alone.
    void refit_snapped()
    {
        if (!output->wset())
        {
            return;
        }

        const wf::geometry_t area = output->workarea->get_workarea();
        const wf::dimensions_t s  = wf::dimensions(output->get_relative_geometry());
        if ((s.width <= 0) || (s.height <= 0))
        {
            return;
        }

        const wf::point_t here = output->wset()->get_current_workspace();
        std::vector<std::pair<uint64_t, wayfire_toplevel_view>> placed;
        for (auto& view : output->wset()->get_views(wf::WSET_MAPPED_ONLY))
        {
            const uint32_t edges = view->pending_tiled_edges();
            if (!edges || view->pending_fullscreen())
            {
                continue;
            }

            if (edges == wf::TILED_EDGES_ALL)
            {
                // The desktop it's on, by where it starts (Wayfire keeps that in proportion)
                const wf::geometry_t now = view->get_pending_geometry();
                wf::geometry_t fill = area;
                fill.x += (int)std::lround((now.x - area.x) / (double)s.width) * s.width;
                fill.y += (int)std::lround((now.y - area.y) / (double)s.height) * s.height;
                if ((fill != now) || (fill != view->get_geometry()))
                {
                    view->set_geometry(fill);
                }

                continue;
            }

            auto p = view->get_data<zirah_arrange::placed_t>();
            if (!p)
            {
                continue;
            }

            if (!zirah_arrange::still_placed(view, *p))
            {
                view->erase_data<zirah_arrange::placed_t>();
                continue;
            }

            placed.push_back({p->order, view});
        }

        std::sort(placed.begin(), placed.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });
        // (each beside the ones put back before it: the ones after it still lie where the old
        // area had them, and go to their own parts next)
        std::vector<wayfire_toplevel_view> later;
        for (auto& [order, view] : placed)
        {
            later.push_back(view);
        }

        for (auto& [order, view] : placed)
        {
            later.erase(later.begin());
            auto p = view->get_data<zirah_arrange::placed_t>();
            if (!p || (p->desktop != here))
            {
                // (on another desktop: Arrange's room-making looks at the one in front; a plain refit there)
                if (p && zirah_arrange::still_placed(view, *p))
                {
                    const int dx = (p->desktop.x - here.x) * s.width, dy = (p->desktop.y - here.y) * s.height;
                    const int x0 = (int)std::lround(p->x * area.width), y0 = (int)std::lround(p->y * area.height);
                    const int x1 = (int)std::lround(std::min(1.0, p->x + p->width) * area.width);
                    const int y1 = (int)std::lround(std::min(1.0, p->y + p->height) * area.height);
                    view->set_geometry({area.x + x0 + dx, area.y + y0 + dy, x1 - x0, y1 - y0});
                    p->given = wf::dimensions(view->get_pending_geometry());
                    p->area  = wf::dimensions(area);
                }

                continue;
            }

            const double x = p->x, y = p->y, w = p->width, h = p->height;
            zirah_arrange::put_in_part(view, x, y, w, h, "", false, later);
        }

        // Grid's own halves and quarters: grid put them in its parts of the new area again,
        // and one that can't be as small as its part (Firefox at 150 %) lies over its
        // neighbour. The neighbour gets the rest of its own part, as Arrange puts it beside
        // one that reaches in (sizes.hpp, rule 1); the one that reaches over stays grid's.
        struct grid_part
        {
            uint32_t edges;
            double x, y, w, h;
            const char *slot;
        };
        static const grid_part grid_parts[] = {
            {WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT, 0, 0, 0.5, 1, "l"},
            {WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_RIGHT, 0.5, 0, 0.5, 1, "r"},
            {WLR_EDGE_TOP | WLR_EDGE_LEFT, 0, 0, 0.5, 0.5, "tl"},
            {WLR_EDGE_TOP | WLR_EDGE_RIGHT, 0.5, 0, 0.5, 0.5, "tr"},
            {WLR_EDGE_BOTTOM | WLR_EDGE_LEFT, 0, 0.5, 0.5, 0.5, "bl"},
            {WLR_EDGE_BOTTOM | WLR_EDGE_RIGHT, 0.5, 0.5, 0.5, 0.5, "br"},
        };
        auto snapped_here = [&] ()
        {
            std::vector<wayfire_toplevel_view> here_views;
            for (auto& v : output->wset()->get_views(
                wf::WSET_MAPPED_ONLY | wf::WSET_EXCLUDE_MINIMIZED | wf::WSET_CURRENT_WORKSPACE))
            {
                const uint32_t e = v->pending_tiled_edges();
                if (e && (e != wf::TILED_EDGES_ALL) && !v->pending_fullscreen())
                {
                    here_views.push_back(v);
                }
            }

            return here_views;
        };
        for (auto& view : snapped_here())
        {
            if (view->has_data<zirah_arrange::placed_t>())
            {
                continue;
            }

            const grid_part *gp = nullptr;
            for (const auto& g : grid_parts)
            {
                if (g.edges == view->pending_tiled_edges())
                {
                    gp = &g;
                }
            }

            if (!gp)
            {
                continue;
            }

            const wf::geometry_t now = view->get_pending_geometry();
            const int pw = (int)std::lround(gp->w * area.width), ph = (int)std::lround(gp->h * area.height);
            if ((now.width > pw + zirah_sizes::NEAR) || (now.height > ph + zirah_sizes::NEAR))
            {
                continue;     // (the one that reaches over)
            }

            bool covered = false;
            for (auto& other : snapped_here())
            {
                if (other == view)
                {
                    continue;
                }

                const wf::geometry_t o = other->get_pending_geometry();
                const int ox = std::min(now.x + now.width, o.x + o.width) - std::max(now.x, o.x);
                const int oy = std::min(now.y + now.height, o.y + o.height) - std::max(now.y, o.y);
                covered = covered || ((ox > zirah_sizes::NEAR) && (oy > zirah_sizes::NEAR));
            }

            if (covered)
            {
                zirah_arrange::put_in_part(view, gp->x, gp->y, gp->w, gp->h, gp->slot, false);
            }
        }
    }

    void fit_all()
    {
        fit_windows();
        refit_snapped();
    }

    wf::signal::connection_t<wf::output_configuration_changed_signal> on_config_changed =
        [this] (wf::output_configuration_changed_signal *ev)
    {
        update_edge_hooks();
        // After Wayfire has put the windows in proportion and the bar and dock have their room
        fit_idle.run_once([this] { fit_all(); });
        if (ev->changed_fields & wf::OUTPUT_SCALE_CHANGE)
        {
            tell_scale(wf::get_core().scene().get());
        }
    };

    // The free area alone can change too (the bar's room), after grid has put its own back
    wf::signal::connection_t<wf::workarea_changed_signal> on_workarea_changed =
        [this] (wf::workarea_changed_signal*)
    {
        fit_idle.run_once([this] { fit_all(); });
    };

    wf::option_wrapper_t<bool> zoom_on{"zirah-desktop/zoom"};
    wf::option_wrapper_t<wf::keybinding_t> modifier{"zirah-desktop/zoom_modifier"};
    wf::option_wrapper_t<double> speed{"zirah-desktop/zoom_speed"};
    wf::option_wrapper_t<wf::animation_description_t> smoothing_duration{"zirah-desktop/zoom_smoothing"};
    wf::option_wrapper_t<bool> invert_on{"zirah-desktop/invert"};
    wf::animation::simple_animation_t progression{smoothing_duration};
    bool zoom_hook_set = false;
    bool invert_hook_set = false;
    OpenGL::program_t program;

    wf::plugin_activation_data_t grab_interface = {
        .name = "zirah-desktop",
        .capabilities = 0,
    };

  public:
    void init() override
    {
        progression.set(1, 1);
        output->add_axis(modifier, &axis);

        // Before the first pointer image is set on this screen (plugins load first;
        // a screen plugged in later gets this as it appears)
        static const bool software = rendering_in_software();
        if (software)
        {
            accept_implicit_pointer_buffers(output->handle);
        }

        watch_pointer_size();
        output->connect(&on_config_changed);
        output->connect(&on_workarea_changed);
        output->connect(&on_geometry_changed);
        output->connect(&on_mapped);
        screen_size = wf::dimensions(output->get_relative_geometry());
        update_edge_hooks();

        OpenGL::render_begin();
        program.set_simple(OpenGL::compile_program(vertex_shader, fragment_shader));
        OpenGL::render_end();

        zoom_on.set_callback([this] { if (!zoom_on) reset_zoom(); });
        invert_on.set_callback([this] { update_invert(); });
        update_invert();
    }

    // ---- zoom -------------------------------------------------------------

    void update_zoom_target(float delta)
    {
        float target = progression.end;
        target -= target * delta * speed;
        target  = wf::clamp(target, 1.0f, 50.0f);
        if (target == progression.end) return;
        progression.animate(target);
        if (!zoom_hook_set)
        {
            zoom_hook_set = true;
            output->render->add_post(&zoom_hook);
            output->render->set_redraw_always();
        }
    }

    void reset_zoom()
    {
        progression.set(1, 1);
        if (zoom_hook_set) unset_zoom_hook();
        output->render->damage_whole();
    }

    wf::axis_callback axis = [=] (wlr_pointer_axis_event *ev)
    {
        // Off: the wheel scrolls as usual, even with Super held
        if (!zoom_on) return false;
        if (!output->can_activate_plugin(&grab_interface)) return false;
        if (ev->orientation != WL_POINTER_AXIS_VERTICAL_SCROLL) return false;
        update_zoom_target(ev->delta);
        return true;
    };

    wf::post_hook_t zoom_hook = [=] (const wf::framebuffer_t& source, const wf::framebuffer_t& destination)
    {
        auto w = destination.viewport_width;
        auto h = destination.viewport_height;
        auto oc = output->get_cursor_position();
        double x, y;
        wlr_box b = output->get_relative_geometry();
        wlr_box_closest_point(&b, oc.x, oc.y, &x, &y);

        wlr_box box = {int(x), int(y), 1, 1};
        box = output->render->get_target_framebuffer().framebuffer_box_from_geometry_box(box);
        x = box.x;
        y = h - box.y;

        const float scale = (progression - 1) / progression;
        const GLint tw = w / progression, th = h / progression;
        const float x1 = x * scale;
        const float y1 = y * scale;

        OpenGL::render_begin(source);
        GL_CALL(glBindFramebuffer(GL_READ_FRAMEBUFFER, source.fb));
        GL_CALL(glBindFramebuffer(GL_DRAW_FRAMEBUFFER, destination.fb));
        GL_CALL(glBlitFramebuffer(x1, y1, x1 + tw, y1 + th, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_LINEAR));
        OpenGL::render_end();

        if (!progression.running() && (progression - 1 <= 0.01)) unset_zoom_hook();
    };

    void unset_zoom_hook()
    {
        output->render->set_redraw_always(false);
        output->render->rem_post(&zoom_hook);
        zoom_hook_set = false;
    }

    // ---- inverted colours -------------------------------------------------

    void update_invert()
    {
        const bool want = invert_on;
        if (want == invert_hook_set) return;
        if (want) output->render->add_post(&invert_hook);
        else output->render->rem_post(&invert_hook);
        invert_hook_set = want;
        output->render->damage_whole();
    }

    wf::post_hook_t invert_hook = [=] (const wf::framebuffer_t& source, const wf::framebuffer_t& destination)
    {
        static const float vertexData[] = {-1.0f, -1.0f, 1.0f, -1.0f, 1.0f, 1.0f, -1.0f, 1.0f};
        static const float coordData[] = {0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f};

        OpenGL::render_begin(destination);
        program.use(wf::TEXTURE_TYPE_RGBA);
        GL_CALL(glBindTexture(GL_TEXTURE_2D, source.tex));
        GL_CALL(glActiveTexture(GL_TEXTURE0));
        program.attrib_pointer("position", 2, 0, vertexData);
        program.attrib_pointer("uvPosition", 2, 0, coordData);
        GL_CALL(glDisable(GL_BLEND));
        GL_CALL(glDrawArrays(GL_TRIANGLE_FAN, 0, 4));
        GL_CALL(glEnable(GL_BLEND));
        GL_CALL(glBindTexture(GL_TEXTURE_2D, 0));
        program.deactivate();
        OpenGL::render_end();
    };

    void fini() override
    {
        if (watching_pointer)
        {
            output->render->rem_effect(&pointer_check);
            on_frame.disconnect();
        }

        if (edge_hooks_set)
        {
            output->render->rem_effect(&edge_damage);
            output->render->rem_effect(&edge_fill);
        }

        if (zoom_hook_set) unset_zoom_hook();
        if (invert_hook_set) output->render->rem_post(&invert_hook);
        output->rem_binding(&axis);
        OpenGL::render_begin();
        program.free_resources();
        edge_column.release();
        edge_row.release();
        OpenGL::render_end();
    }
};

// ---- hot corners --------------------------------------------------------------

class zirah_corners
{
    wf::option_wrapper_t<bool> tl{"zirah-desktop/corner_tl"};
    wf::option_wrapper_t<bool> bl{"zirah-desktop/corner_bl"};
    wf::option_wrapper_t<bool> br{"zirah-desktop/corner_br"};
    wf::option_wrapper_t<int> delay{"zirah-desktop/corner_delay"};
    wf::option_wrapper_t<int> size{"zirah-desktop/corner_size"};
    wf::wl_timer<false> timer;
    std::string current;     // the corner the pointer is in now: tl, bl, br or ""
    bool armed = true;       // fires once per visit: again only after leaving

    void check()
    {
        const wf::pointf_t p = wf::get_core().get_cursor_position();
        wf::output_t *out = wf::get_core().output_layout->get_output_at(p.x, p.y);
        std::string corner;
        // (its screen's own: the shell acts on that screen, not the one in front, 31 Dec 2026)
        const std::string screen = out ? std::to_string(out->get_id()) : "";
        if (out)
        {
            const wf::geometry_t g = out->get_layout_geometry();
            const double s = std::max(1, (int)size);
            const bool left = p.x < g.x + s, right = p.x >= g.x + g.width - s;
            const bool top = p.y < g.y + s, bottom = p.y >= g.y + g.height - s;
            if (top && left && tl) corner = "tl";
            else if (bottom && left && bl) corner = "bl";
            else if (bottom && right && br) corner = "br";
        }

        if (!corner.empty())
        {
            corner += " --corner-screen " + screen;
        }

        if (corner == current) return;
        current = corner;
        timer.disconnect();
        if (corner.empty())
        {
            armed = true;
            return;
        }

        if (!armed) return;
        // A short rest in the corner, so passing through doesn't set it off
        timer.set_timeout(std::max(0, (int)delay), [this, corner] ()
        {
            if (current != corner) return;
            armed = false;
            wf::get_core().run("zirah-shell --corner " + corner);
        });
    }

    wf::signal::connection_t<wf::post_input_event_signal<wlr_pointer_motion_event>> on_motion =
        [=] (wf::post_input_event_signal<wlr_pointer_motion_event>*) { check(); };
    wf::signal::connection_t<wf::post_input_event_signal<wlr_pointer_motion_absolute_event>> on_motion_absolute =
        [=] (wf::post_input_event_signal<wlr_pointer_motion_absolute_event>*) { check(); };

  public:
    void init()
    {
        wf::get_core().connect(&on_motion);
        wf::get_core().connect(&on_motion_absolute);
    }

    void fini()
    {
        on_motion.disconnect();
        on_motion_absolute.disconnect();
        timer.disconnect();
    }
};

// ---- windows keep the sizes their apps allow (sizes.hpp) ----------------------
//
// Each change Wayfire starts on a window (each step of a drag, a snap, Arrange,
// a screen that changed size) passes here before it goes to the app, after the
// frames have set their margins for it: zirah-decoration comes before
// zirah-desktop in wayfire.ini, and the first connected hears it first. The
// least and most are the app's own (xdg_toplevel's, in points like the
// window's place, so the same at every scale) with the frame around them.
static void keep_sizes(const std::shared_ptr<wf::toplevel_t>& toplevel)
{
    wf::toplevel_state_t& pending = toplevel->pending();
    // Only a window that's on the screen and stays there, out of full screen: one
    // that's appearing comes at the size its app picked
    if (!pending.mapped || !toplevel->current().mapped || pending.fullscreen)
    {
        return;
    }

    wf::dimensions_t least = toplevel->get_min_size();
    const wf::dimensions_t most = toplevel->get_max_size();
    if ((least.width <= 0) && (least.height <= 0))
    {
        // (A Windows program's window says none: sizes.hpp's least_for)
        auto view = wf::find_view_for_toplevel(toplevel);
        if (view)
        {
            zirah_sizes::least_for(view->get_app_id(), least.width, least.height, most.width, most.height);
        }
    }

    if ((least.width <= 0) && (least.height <= 0) && (most.width <= 0) && (most.height <= 0))
    {
        return;
    }

    const wf::decoration_margins_t& m = pending.margins;
    const auto limits = zirah_sizes::with_frame(least.width, least.height, most.width, most.height,
        m.left + m.right, m.top + m.bottom);
    const wf::geometry_t g = pending.geometry;
    // A snapped one stays in the free area of the desktop it's on (they lie side by side)
    zirah_sizes::box_t area;
    if (pending.tiled_edges)
    {
        auto view = wf::find_view_for_toplevel(toplevel);
        if (view && view->get_output())
        {
            wf::geometry_t wa = view->get_output()->workarea->get_workarea();
            const wf::dimensions_t s = wf::dimensions(view->get_output()->get_relative_geometry());
            if ((s.width > 0) && (s.height > 0))
            {
                wa.x += int(std::floor((g.x + g.width / 2.0) / s.width)) * s.width;
                wa.y += int(std::floor((g.y + g.height / 2.0) / s.height)) * s.height;
            }

            area = {wa.x, wa.y, wa.width, wa.height};
        }
    }

    const zirah_sizes::box_t asked{g.x, g.y, g.width, g.height};
    const zirah_sizes::box_t b = zirah_sizes::clamp(asked, limits, pending.gravity, pending.tiled_edges, area);
    if (!(b == asked))
    {
        pending.geometry = {b.x, b.y, b.width, b.height};
    }
}

// Zoom and inverted colours on each screen; one set of hot corners, one watch
// for apps that stop answering, and one for the once-lockers' windows, for
// them all
class zirah_desktop_plugin : public wf::per_output_plugin_t<zirah_desktop_screen>
{
    wf::signal::connection_t<wf::txn::new_transaction_signal> on_new_tx =
        [] (wf::txn::new_transaction_signal *ev)
    {
        for (const auto& object : ev->tx->get_objects())
        {
            if (auto toplevel = std::dynamic_pointer_cast<wf::toplevel_t>(object))
            {
                keep_sizes(toplevel);
            }
        }
    };

    zirah_corners corners;
    zirah_frozen frozen;
    zirah_copyout copyout;
    zirah_whole_scale whole_scale;
    zirah_arranger arrange;
    zirah_resizing resizing;
    wf::shared_data::ref_ptr_t<zirah_once::clients_t> once_clients;
    wf::option_wrapper_t<bool> once_copy_out{"zirah-desktop/once_copy_out"};
    // From the window's frame (src/decoration)
    wf::signal::connection_t<zirah_once::chip_signal> on_once_chip = [this] (zirah_once::chip_signal *ev)
    {
        frozen.tell_watchers({
            {"event", "zirah-once"}, {"kind", "chip"}, {"once", ev->once}, {"output", ev->output},
            {"x", ev->box.x}, {"y", ev->box.y}, {"width", ev->box.width}, {"height", ev->box.height},
        });
    };

    // The window's menu, asked for by a frame Zirah draws (its Window word, a
    // right click on its row: src/decoration) or by an app that draws its own
    // title bar (xdg_toplevel.show_window_menu, as GTK and Chrome ask on a
    // right click): the shell shows its Window card there (AppMenu.qml)
    wf::signal::connection_t<wf::view_show_window_menu_signal> on_window_menu =
        [this] (wf::view_show_window_menu_signal *ev)
    {
        auto view = ev->view;
        if (!view || !view->get_output() || !view->is_mapped())
        {
            return;
        }

        const auto at = view->get_surface_root_node()->to_global(
            wf::pointf_t{(double)ev->relative_position.x, (double)ev->relative_position.y});
        frozen.tell_watchers({
            {"event", "zirah-window"}, {"kind", "menu"}, {"view", view->get_id()},
            {"output", view->get_output()->handle->name}, {"x", (int)std::lround(at.x)}, {"y", (int)std::lround(at.y)},
        });
    };

  public:
    void init() override
    {
        // First, before any window has been told a size
        whole_scale.init();
        wf::per_output_plugin_t<zirah_desktop_screen>::init();
        corners.init();
        frozen.init();
        copyout.init(wf::get_core().get_current_seat(), once_clients.get(), [this] { return (bool)once_copy_out; });
        wf::get_core().connect(&on_once_chip);
        wf::get_core().connect(&on_window_menu);
        wf::get_core().tx_manager->connect(&on_new_tx);
        arrange.init([this] (const nlohmann::json& ev) { frozen.tell_watchers(ev); });
        resizing.init();
    }

    void fini() override
    {
        on_once_chip.disconnect();
        on_new_tx.disconnect();
        resizing.fini();
        arrange.fini();
        copyout.fini();
        frozen.fini();
        corners.fini();
        wf::per_output_plugin_t<zirah_desktop_screen>::fini();
        whole_scale.fini();
    }
};

DECLARE_WAYFIRE_PLUGIN(zirah_desktop_plugin);
