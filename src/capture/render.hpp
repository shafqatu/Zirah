#pragma once

// Drawing a capture: a Wayfire render pass into the plugin's own framebuffer,
// read back into the client's shared memory. Nothing here touches what is on
// screen: protected windows get a node that only draws (black) while capture
// instances are being made, and excluded overlays are switched off only while
// those instances are made.

#include <wayfire/geometry.hpp>
#include <wayfire/opengl.hpp>
#include <wayfire/option-wrapper.hpp>
#include <wayfire/plugins/common/simple-texture.hpp>
#include <wayfire/scene.hpp>
#include <wayfire/view.hpp>

#include <cstdint>
#include <vector>

namespace zirah_capture
{
/** Layer surfaces (their namespace is Wayfire's app id) with this prefix never appear in captures. */
inline bool is_hidden_app_id(const std::string& app_id)
{
    return app_id.rfind("zirah-capture-hidden", 0) == 0;
}

/**
 * While alive, the views that never appear in captures are switched off. It
 * changes the nodes' enabled counter directly, without telling the scene, so
 * the screen's render instances and input stay as they are; it must only
 * last while capture instances are generated or a point is looked up.
 *
 * The counter can be above one: Wayfire's animate plugin enables a view's
 * root node once more for each open or close animation (overlay-layer
 * surfaces such as the portal's card fade in on every show). So the counter
 * is taken down as far as it takes, and back up by as much.
 */
class hide_excluded_t
{
    std::vector<std::pair<wf::scene::node_ptr, int>> hidden;   // node, steps taken down

  public:
    hide_excluded_t();
    ~hide_excluded_t();
    hide_excluded_t(const hide_excluded_t&) = delete;
    hide_excluded_t& operator =(const hide_excluded_t&) = delete;
};

/**
 * Put into a protected view's surface tree, in front of its surfaces and
 * frame. On screen it has no render instance at all; in a capture it paints
 * the window black, in the window's place among the other windows.
 */
class protect_node_t : public wf::scene::node_t
{
  public:
    protect_node_t();
    std::string stringify() const override;
    wf::geometry_t get_bounding_box() override;
    void gen_render_instances(std::vector<wf::scene::render_instance_uptr>& instances,
        wf::scene::damage_callback push_damage, wf::output_t *output) override;
};

struct capture_spec_t
{
    // Screens (one output or a region): the area in global layout coordinates,
    // rendered from the whole scene, opaque.
    // A view: the area in the coordinate system of the view's surface tree,
    // rendered from that tree alone, transparent around it.
    wayfire_view view = nullptr;
    wf::geometry_t area;
    wf::geometry_t global_area;   // the same area in global coordinates (cursor, black boxes)
    float scale = 1;
    int width = 0, height = 0;    // buffer pixels
    bool cursor = false;
    // Global boxes to paint black after the pass (protected windows that just
    // closed: the closing animation shows a snapshot this plugin can't reach).
    std::vector<wf::geometry_t> black;

    // Show clicks: pointer presses to ring, at their global position, with
    // how much is left of the ring (1 just pressed, fading to 0).
    struct click_t
    {
        wf::pointf_t at;
        float strength;
    };
    std::vector<click_t> clicks;
};

class renderer_t
{
  public:
    ~renderer_t();

    /** Render into dst (ARGB8888, top row first). False if GL failed. */
    bool render(const capture_spec_t& spec, uint8_t *dst, uint32_t stride);

    /** Where the last render's time went, for the slow-capture log. */
    struct timing_t
    {
        double draw_ms = 0;   // render instances and draw calls (shader compiles happen here)
        double read_ms = 0;   // glReadPixels (a software renderer rasterises here) and the copy
    } last_timing;

    /** The largest buffer side this GL can render. */
    int max_size();

    /** Drop the framebuffer (it is kept between captures for recordings). */
    void release();

  private:
    wf::render_target_t target;   // kept between captures: a recording reuses it
    wf::simple_texture_t ring;    // the Show clicks ring, drawn for ring_scale
    float ring_scale = 0;
    wf::option_wrapper_t<wf::color_t> background{"core/background_color"};
    int max_texture = 0;
    int bgra_readback = -1;   // GL_EXT_read_format_bgra: -1 not checked yet

    void render_screens(const capture_spec_t& spec);
    void render_view(const capture_spec_t& spec);
    void draw_clicks(const capture_spec_t& spec);
    void draw_cursor(const capture_spec_t& spec);
    bool read_back(const capture_spec_t& spec, uint8_t *dst, uint32_t stride);
};
}
