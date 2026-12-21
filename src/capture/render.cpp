#include "render.hpp"

#include <wayfire/core.hpp>
#include <wayfire/plugins/common/cairo-util.hpp>
#include <wayfire/nonstd/wlroots-full.hpp>
#include <wayfire/output-layout.hpp>
#include <wayfire/output.hpp>
#include <wayfire/region.hpp>
#include <wayfire/scene-render.hpp>

#include <GLES2/gl2ext.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace zirah_capture
{
namespace
{
// True only while the plugin generates the render instances of a capture.
// Protect nodes make an instance then and never for the screen's own
// instances, which are generated at other times.
bool capturing = false;

class protect_instance_t : public wf::scene::render_instance_t
{
    std::shared_ptr<protect_node_t> self;

  public:
    explicit protect_instance_t(protect_node_t *node) :
        self(std::dynamic_pointer_cast<protect_node_t>(node->shared_from_this()))
    {}

    void schedule_instructions(std::vector<wf::scene::render_instruction_t>& instructions,
        const wf::render_target_t& target, wf::region_t& damage) override
    {
        wf::region_t ours = damage & self->get_bounding_box();
        if (ours.empty())
        {
            return;
        }

        instructions.push_back(wf::scene::render_instruction_t{
                    .instance = this,
                    .target   = target,
                    .damage   = ours,
                });
        // Whatever lies below is covered: it needn't be drawn at all.
        damage ^= ours;
    }

    void render(const wf::render_target_t& target, const wf::region_t& region) override
    {
        OpenGL::render_begin(target);
        for (const auto& box : region)
        {
            target.logic_scissor(wlr_box_from_pixman_box(box));
            OpenGL::clear({0, 0, 0, 1});
        }

        OpenGL::render_end();
    }
};

// While alive: excluded views are off and protect nodes draw.
class capture_instances_scope_t
{
    hide_excluded_t hide;

  public:
    capture_instances_scope_t()
    {
        capturing = true;
    }

    ~capture_instances_scope_t()
    {
        capturing = false;
    }
};

void noop_damage(const wf::region_t&)
{}
}

hide_excluded_t::hide_excluded_t()
{
    for (auto& view : wf::get_core().get_all_views())
    {
        if (!is_hidden_app_id(view->get_app_id()))
        {
            continue;
        }

        auto node = view->get_root_node();
        int steps = 0;
        while (node->is_enabled() && (steps < 64))
        {
            node->set_enabled(false);
            steps++;
        }

        if (steps > 0)
        {
            hidden.emplace_back(node, steps);
        }
    }
}

hide_excluded_t::~hide_excluded_t()
{
    for (auto& [node, steps] : hidden)
    {
        for (int i = 0; i < steps; i++)
        {
            node->set_enabled(true);
        }
    }
}

protect_node_t::protect_node_t() : node_t(false)
{}

std::string protect_node_t::stringify() const
{
    return "zirah-capture protect " + stringify_flags();
}

wf::geometry_t protect_node_t::get_bounding_box()
{
    // The window's surfaces and frame: everything else in the same tree.
    auto parent_node = parent();
    if (!parent_node)
    {
        return {0, 0, 0, 0};
    }

    wf::region_t all;
    for (const auto& child : parent_node->get_children())
    {
        if ((child.get() != this) && child->is_enabled())
        {
            all |= child->get_bounding_box();
        }
    }

    return all.empty() ? wf::geometry_t{0, 0, 0, 0} : wlr_box_from_pixman_box(all.get_extents());
}

void protect_node_t::gen_render_instances(std::vector<wf::scene::render_instance_uptr>& instances,
    wf::scene::damage_callback, wf::output_t*)
{
    if (capturing)
    {
        instances.push_back(std::make_unique<protect_instance_t>(this));
    }
}

renderer_t::~renderer_t()
{
    release();
}

void renderer_t::release()
{
    ring.release();
    ring_scale = 0;
    if (target.fb != (GLuint)-1)
    {
        OpenGL::render_begin();
        target.release();
        OpenGL::render_end();
    }
}

int renderer_t::max_size()
{
    if (max_texture == 0)
    {
        OpenGL::render_begin();
        GLint tex = 0, dims[2] = {0, 0};
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &tex);
        glGetIntegerv(GL_MAX_VIEWPORT_DIMS, dims);
        OpenGL::render_end();
        max_texture = std::max(1, std::min({tex, dims[0], dims[1]}));
    }

    return max_texture;
}

bool renderer_t::render(const capture_spec_t& spec, uint8_t *dst, uint32_t stride)
{
    using clock = std::chrono::steady_clock;
    const auto start = clock::now();
    OpenGL::render_begin();
    target.allocate(spec.width, spec.height);
    OpenGL::render_end();
    target.geometry = spec.area;
    target.scale    = spec.scale;

    // Screens start black (as the screen is where nothing is drawn),
    // windows transparent.
    OpenGL::render_begin(target);
    glDisable(GL_SCISSOR_TEST);
    OpenGL::clear(spec.view ? wf::color_t{0, 0, 0, 0} : wf::color_t{0, 0, 0, 1});
    OpenGL::render_end();

    if (spec.view)
    {
        render_view(spec);
    } else
    {
        render_screens(spec);
    }

    if (!spec.black.empty())
    {
        // Black boxes are in global coordinates; screens render in global
        // coordinates too (views never get any).
        OpenGL::render_begin(target);
        for (const auto& box : spec.black)
        {
            auto part = wf::geometry_intersection(box, spec.area);
            if ((part.width > 0) && (part.height > 0))
            {
                target.logic_scissor(part);
                OpenGL::clear({0, 0, 0, 1});
            }
        }

        OpenGL::render_end();
    }

    draw_clicks(spec);
    if (spec.cursor)
    {
        draw_cursor(spec);
    }

    const auto drawn = clock::now();
    const bool ok    = read_back(spec, dst, stride);
    last_timing.draw_ms = std::chrono::duration<double, std::milli>(drawn - start).count();
    last_timing.read_ms = std::chrono::duration<double, std::milli>(clock::now() - drawn).count();
    return ok;
}

void renderer_t::render_screens(const capture_spec_t& spec)
{
    // One pass per output the area touches: the scene shows each output's
    // windows only on that output, as the screen does.
    for (auto output : wf::get_core().output_layout->get_outputs())
    {
        auto part = wf::geometry_intersection(output->get_layout_geometry(), spec.area);
        if ((part.width <= 0) || (part.height <= 0))
        {
            continue;
        }

        std::vector<wf::scene::render_instance_uptr> instances;
        {
            capture_instances_scope_t scope;
            wf::get_core().scene()->gen_render_instances(instances, noop_damage, output);
        }

        wf::scene::render_pass_params_t params;
        params.instances = &instances;
        params.target    = target;
        params.damage    = part;
        params.background_color = background;
        params.reference_output = nullptr;   // no presentation feedback to clients
        wf::scene::run_render_pass(params, wf::scene::RPASS_CLEAR_BACKGROUND);
    }
}

void renderer_t::render_view(const capture_spec_t& spec)
{
    std::vector<wf::scene::render_instance_uptr> instances;
    {
        capture_instances_scope_t scope;
        spec.view->get_surface_root_node()->gen_render_instances(instances, noop_damage,
            spec.view->get_output());
    }

    wf::scene::render_pass_params_t params;
    params.instances = &instances;
    params.target    = target;
    params.damage    = spec.area;
    params.background_color = {0, 0, 0, 0};
    params.reference_output = nullptr;
    wf::scene::run_render_pass(params, 0);
}

void renderer_t::draw_clicks(const capture_spec_t& spec)
{
    if (spec.clicks.empty())
    {
        return;
    }

    // The ring from the recording board: Frosted's accent blue, 20 px radius,
    // 3 px stroke and a faint fill, in logical pixels. It is drawn once per
    // scale, at that scale, so it stays sharp on HiDPI outputs.
    constexpr double radius = 20, stroke = 3;
    constexpr int side = 48;   // logical size of the ring's square: 2 * (radius + stroke) + 2
    constexpr double r = 0x25 / 255.0, g = 0x63 / 255.0, b = 0xeb / 255.0;
    if ((ring.tex == (GLuint)-1) || (ring_scale != spec.scale))
    {
        const double s = spec.scale;
        const int px   = (int)std::ceil(side * s);
        cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, px, px);
        cairo_t *cr = cairo_create(surface);
        cairo_arc(cr, px / 2.0, px / 2.0, radius * s, 0, 2 * M_PI);
        cairo_set_source_rgba(cr, r, g, b, 0.22);
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, r, g, b, 0.95);
        cairo_set_line_width(cr, stroke * s);
        cairo_stroke(cr);
        cairo_destroy(cr);
        cairo_surface_flush(surface);
        OpenGL::render_begin();
        cairo_surface_upload_to_texture(surface, ring);
        OpenGL::render_end();
        cairo_surface_destroy(surface);
        ring_scale = spec.scale;
    }

    OpenGL::render_begin(target);
    glDisable(GL_SCISSOR_TEST);
    for (const auto& click : spec.clicks)
    {
        // Into the target's coordinates, as for the pointer.
        const double x = click.at.x + spec.area.x - spec.global_area.x;
        const double y = click.at.y + spec.area.y - spec.global_area.y;
        const wf::geometry_t box{(int)std::lround(x - side / 2.0), (int)std::lround(y - side / 2.0), side, side};
        // The texture is premultiplied, so fading scales every channel.
        const float a = std::clamp(click.strength, 0.0f, 1.0f);
        OpenGL::render_texture(wf::texture_t{ring.tex}, target, box, glm::vec4(a, a, a, a));
    }

    OpenGL::render_end();
}

void renderer_t::draw_cursor(const capture_spec_t& spec)
{
    const auto pos = wf::get_core().get_cursor_position();
    auto output    = wf::get_core().output_layout->get_output_at(pos.x, pos.y);
    if (!output)
    {
        return;
    }

    // wlroots keeps the pointer's image per output, at that output's scale.
    wlr_output_cursor *cursor = nullptr, *it;
    wl_list_for_each(it, &output->handle->cursors, link)
    {
        if (it->enabled && it->visible && it->texture)
        {
            cursor = it;
            break;
        }
    }

    if (!cursor)
    {
        return;
    }

    const float s = output->handle->scale > 0 ? output->handle->scale : 1;
    wf::geometry_t box{
        (int)std::floor(pos.x - cursor->hotspot_x / s),
        (int)std::floor(pos.y - cursor->hotspot_y / s),
        (int)std::ceil(cursor->width / s),
        (int)std::ceil(cursor->height / s),
    };
    // Into the target's coordinates (they differ from global ones for views).
    box.x += spec.area.x - spec.global_area.x;
    box.y += spec.area.y - spec.global_area.y;

    OpenGL::render_begin(target);
    glDisable(GL_SCISSOR_TEST);
    OpenGL::render_texture(wf::texture_t{cursor->texture}, target, box);
    OpenGL::render_end();
}

bool renderer_t::read_back(const capture_spec_t& spec, uint8_t *dst, uint32_t stride)
{
    const int w = spec.width, h = spec.height;
    OpenGL::render_begin();
    if (bgra_readback < 0)
    {
        auto ext = (const char*)glGetString(GL_EXTENSIONS);
        bgra_readback = ext && strstr(ext, "GL_EXT_read_format_bgra");
    }

    // Clear errors left by others. Bounded: a lost context reports
    // GL_CONTEXT_LOST forever, and the compositor must not spin on it.
    for (int i = 0; (i < 16) && (glGetError() != GL_NO_ERROR); i++)
    {}

    glBindFramebuffer(GL_READ_FRAMEBUFFER, target.fb);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    const GLenum format = bgra_readback ? GL_BGRA_EXT : GL_RGBA;
    std::vector<uint8_t> packed;
    if (stride == (uint32_t)w * 4)
    {
        glReadPixels(0, 0, w, h, format, GL_UNSIGNED_BYTE, dst);
    } else
    {
        // Rows with padding: read tightly packed, then spread out.
        packed.resize((size_t)w * h * 4);
        glReadPixels(0, 0, w, h, format, GL_UNSIGNED_BYTE, packed.data());
    }

    const bool ok = glGetError() == GL_NO_ERROR;
    OpenGL::render_end();
    if (!ok)
    {
        return false;
    }

    if (!packed.empty())
    {
        for (int y = 0; y < h; y++)
        {
            memcpy(dst + (size_t)y * stride, packed.data() + (size_t)y * w * 4, (size_t)w * 4);
        }
    }

    // GL's first row is the bottom one; wl_shm's is the top.
    std::vector<uint8_t> row(w * 4);
    for (int y = 0; y < h / 2; y++)
    {
        uint8_t *a = dst + (size_t)y * stride;
        uint8_t *b = dst + (size_t)(h - 1 - y) * stride;
        memcpy(row.data(), a, w * 4);
        memcpy(a, b, w * 4);
        memcpy(b, row.data(), w * 4);
    }

    // ARGB8888 is B, G, R, A in memory. Screens are opaque whatever the
    // blending left in the alpha channel.
    const bool swap = !bgra_readback, opaque = !spec.view;
    if (swap || opaque)
    {
        for (int y = 0; y < h; y++)
        {
            uint8_t *p = dst + (size_t)y * stride;
            for (int x = 0; x < w; x++, p += 4)
            {
                if (swap)
                {
                    std::swap(p[0], p[2]);
                }

                if (opaque)
                {
                    p[3] = 0xff;
                }
            }
        }
    }

    return true;
}
}
