#include "frozen.hpp"

#include <wayfire/opengl.hpp>
#include <wayfire/plugins/ipc/ipc-helpers.hpp>
#include <wayfire/scene-render.hpp>
#include <wayfire/seat.hpp>
#include <wayfire/toplevel-view.hpp>
#include <wayfire/view-transform.hpp>

#include <algorithm>

namespace
{
using namespace std::chrono_literals;

constexpr auto ASK_AFTER    = 1s;     // the question, after the click
constexpr auto FROZEN_AFTER = 8s;     // no answer by then: frozen
constexpr auto TYPING_REST  = 6s;     // between questions while typing
constexpr int TICK_MS = 500;
const char *const GREY = "zirah-grey";

const char *const vertex_source = R"(#version 100
attribute highp vec2 position;
attribute highp vec2 uvPosition;
uniform mat4 MVP;
varying highp vec2 uvpos;
void main()
{
    gl_Position = MVP * vec4(position.xy, 0.0, 1.0);
    uvpos = uvPosition;
}
)";

// Nearly without colour, and a little darker (the approved design's look)
const char *const fragment_source = R"(#version 100
@builtin_ext@
@builtin@
precision mediump float;
varying highp vec2 uvpos;
void main()
{
    vec4 c = get_pixel(uvpos);
    float light = dot(c.rgb, vec3(0.2126, 0.7152, 0.0722));
    gl_FragColor = vec4(mix(vec3(light), c.rgb, 0.1) * 0.82, c.a);
}
)";

OpenGL::program_t grey_program;

class grey_node_t : public wf::scene::transformer_base_node_t
{
  public:
    grey_node_t() : transformer_base_node_t(false)
    {}

    std::string stringify() const override
    {
        return GREY;
    }

    void gen_render_instances(std::vector<wf::scene::render_instance_uptr>& instances,
        wf::scene::damage_callback push_damage, wf::output_t *shown_on) override;
};

class grey_instance_t : public wf::scene::transformer_render_instance_t<grey_node_t>
{
  public:
    using transformer_render_instance_t::transformer_render_instance_t;

    void render(const wf::render_target_t& target, const wf::region_t& region) override
    {
        const wf::geometry_t g  = self->get_children_bounding_box();
        const wf::texture_t tex = get_texture(target.scale);
        const float x1 = g.x, y1 = g.y, x2 = g.x + g.width, y2 = g.y + g.height;
        const float corners[] = {x1, y2, x2, y2, x2, y1, x1, y1};
        static const float uv[] = {0, 0, 1, 0, 1, 1, 0, 1};

        OpenGL::render_begin(target);
        grey_program.use(tex.type);
        grey_program.set_active_texture(tex);
        grey_program.attrib_pointer("position", 2, 0, corners);
        grey_program.attrib_pointer("uvPosition", 2, 0, uv);
        grey_program.uniformMatrix4f("MVP", target.get_orthographic_projection());
        GL_CALL(glEnable(GL_BLEND));
        GL_CALL(glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA));
        for (const auto& rect : region)
        {
            target.logic_scissor(wlr_box_from_pixman_box(rect));
            GL_CALL(glDrawArrays(GL_TRIANGLE_FAN, 0, 4));
        }

        grey_program.deactivate();
        OpenGL::render_end();
    }
};

void grey_node_t::gen_render_instances(std::vector<wf::scene::render_instance_uptr>& instances,
    wf::scene::damage_callback push_damage, wf::output_t *shown_on)
{
    instances.push_back(std::make_unique<grey_instance_t>(this, push_damage, shown_on));
}

// A window's xdg-shell client: the one that answers pings. Windows without one
// (the shell's own layers, Xwayland's) are never asked.
wlr_xdg_surface *xdg_of(wayfire_view view)
{
    wlr_surface *surface = view ? view->get_wlr_surface() : nullptr;
    return surface ? wlr_xdg_surface_try_from_wlr_surface(surface) : nullptr;
}

pid_t pid_of(wl_client *client)
{
    pid_t pid = 0;
    if (client)
    {
        wl_client_get_credentials(client, &pid, nullptr, nullptr);
    }

    return pid;
}
}

void zirah_frozen::init()
{
    // A frozen app reads nothing, and libwayland keeps only 4 KB for a client
    // that doesn't (and the kernel a little more): a few seconds of moving the
    // pointer over it, and the compositor cut the app off, which then lost
    // everything instead of carrying on when it was done. 4 MB (reserved only
    // as it fills) is minutes of moving the pointer. For apps from now on; the
    // plugins load before any.
    wl_display_set_default_max_buffer_size(wf::get_core().display, 4 * 1024 * 1024);

    OpenGL::render_begin();
    grey_program.compile(vertex_source, fragment_source);
    OpenGL::render_end();

    on_key = [this] (wf::post_input_event_signal<wlr_keyboard_key_event> *ev)
    {
        if (ev->event->state == WL_KEYBOARD_KEY_STATE_PRESSED)
        {
            used(wf::get_core().seat->get_active_view(), "key");
        }
    };
    wf::get_core().connect(&on_button);
    wf::get_core().connect(&on_touch);
    wf::get_core().connect(&on_key);

    ipc_watch = [this] (nlohmann::json, wf::ipc::client_interface_t *client) -> nlohmann::json
    {
        if (client)
        {
            watchers.insert(client);
        }

        nlohmann::json now = nlohmann::json::array();
        for (const auto& app : apps)
        {
            if (app.frozen)
            {
                now.push_back(describe(app));
            }
        }

        return {{"result", "ok"}, {"frozen", now}};
    };
    ipc_asked = [this] (nlohmann::json data) -> nlohmann::json
    {
        if (!data.contains("id") || !data["id"].is_number_integer())
        {
            return wf::ipc::json_error("which window?");
        }

        used(wf::ipc::find_view_by_id(data["id"]), "close");
        return wf::ipc::json_ok();
    };
    ipc->register_method("zirah-desktop/watch", ipc_watch);
    ipc->register_method("zirah-desktop/asked", ipc_asked);
    ipc->connect(&on_client_disconnected);
}

void zirah_frozen::fini()
{
    ipc->unregister_method("zirah-desktop/watch");
    ipc->unregister_method("zirah-desktop/asked");
    on_button.disconnect();
    on_touch.disconnect();
    on_key.disconnect();
    timer.disconnect();
    for (const auto& app : apps)
    {
        if (app.frozen)
        {
            grey(app, false);
        }
    }

    apps.clear();
    OpenGL::render_begin();
    grey_program.free_resources();
    OpenGL::render_end();
}

// Someone clicked in a window, typed in it, or the shell asked it to close
void zirah_frozen::used(wayfire_view view, const std::string& why)
{
    const wlr_xdg_surface *xdg = xdg_of(view);
    if (!xdg || !xdg->client || !xdg->client->client)
    {
        return;
    }

    wl_client *client = xdg->client->client;
    for (const auto& app : apps)
    {
        if (app.client == client)
        {
            if (app.frozen && (why != "key"))
            {
                tell(app, "again");
            }

            return;
        }
    }

    const auto now = clock::now();
    if (why == "key")
    {
        if ((typed_in == client) && (now - typed_at < TYPING_REST))
        {
            return;
        }

        typed_in = client;
        typed_at = now;
    }

    // The window to speak of: the one used, or for a menu its app's window
    wayfire_view window = wf::toplevel_cast(view) ? view : nullptr;
    if (!window)
    {
        for (auto& v : wf::get_core().get_all_views())
        {
            if (v->is_mapped() && (v->get_client() == client) && wf::toplevel_cast(v))
            {
                window = v;
                break;
            }
        }
    }

    if (!window)
    {
        return;
    }

    app_t app;
    app.client  = client;
    app.pid     = pid_of(client);
    app.view_id = window->get_id();
    app.why     = why;
    app.since   = now;
    apps.push_back(app);
    if (!timer.is_connected())
    {
        timer.set_timeout(TICK_MS, [this] { return tick(); });
    }
}

// The window an app is spoken of by, or another one of it if that has closed
wayfire_view zirah_frozen::window_of(const app_t& app) const
{
    wayfire_view other = nullptr;
    for (auto& v : wf::get_core().get_all_views())
    {
        if (!v->is_mapped() || (v->get_client() != app.client) || (pid_of(app.client) != app.pid))
        {
            continue;
        }

        if (v->get_id() == app.view_id)
        {
            return v;
        }

        if (!other && xdg_of(v))
        {
            other = v;
        }
    }

    return other;
}

bool zirah_frozen::tick()
{
    const auto now = clock::now();
    for (size_t i = 0; i < apps.size();)
    {
        app_t& app = apps[i];
        wlr_xdg_surface *xdg = xdg_of(window_of(app));
        if (!xdg)
        {
            // Closed, or ended: the shell sees its windows go by itself
            apps.erase(apps.begin() + i);
            continue;
        }

        if (!app.asked)
        {
            if (now - app.since >= ASK_AFTER)
            {
                app.asked = true;
                wlr_xdg_surface_ping(xdg);
                // wlroots forgets the question after 10 seconds, and then can't
                // tell an answer: it stays asked until the app gets to it
                wl_event_source_timer_update(xdg->client->ping_timer, 0);
            }
        } else if (xdg->client->ping_serial == 0)
        {
            const app_t answered = app;
            apps.erase(apps.begin() + i);
            if (answered.frozen)
            {
                grey(answered, false);
                tell(answered, "answers");
            }

            continue;
        } else if (!app.frozen && (now - app.since >= FROZEN_AFTER))
        {
            app.frozen = true;
            grey(app, true);
            tell(app, "frozen");
        }

        ++i;
    }

    return !apps.empty();
}

void zirah_frozen::grey(const app_t& app, bool on)
{
    for (auto& v : wf::get_core().get_all_views())
    {
        if (v->get_client() != app.client)
        {
            continue;
        }

        auto node = v->get_transformed_node();
        const bool is = node->get_transformer<grey_node_t>(GREY) != nullptr;
        if (on && !is && v->is_mapped())
        {
            node->add_transformer(std::make_shared<grey_node_t>(), wf::TRANSFORMER_HIGHLEVEL - 1, GREY);
        } else if (!on && is)
        {
            node->rem_transformer<grey_node_t>(GREY);
        }
    }
}

nlohmann::json zirah_frozen::describe(const app_t& app) const
{
    wayfire_view v = window_of(app);
    return {
        {"event", "zirah-desktop"},
        {"id", v ? v->get_id() : app.view_id},
        {"pid", (int64_t)app.pid},
        {"app-id", v ? v->get_app_id() : ""},
        {"why", app.why},
        {"seconds", std::chrono::duration_cast<std::chrono::seconds>(clock::now() - app.since).count()},
    };
}

void zirah_frozen::tell(const app_t& app, const std::string& kind)
{
    nlohmann::json ev = describe(app);
    ev["kind"] = kind;
    tell_watchers(ev);
}

void zirah_frozen::tell_watchers(const nlohmann::json& ev)
{
    for (auto client : watchers)
    {
        client->send_json(ev);
    }
}
