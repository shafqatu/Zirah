#include "keys.h"

#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon.h>

#include <cstdlib>
#include <cstring>

namespace zrd
{
Keys::Keys() { m_ctx = xkb_context_new(XKB_CONTEXT_NO_ENVIRONMENT_NAMES); }

Keys::~Keys()
{
    if (m_state) xkb_state_unref(m_state);
    if (m_map) xkb_keymap_unref(m_map);
    if (m_ctx) xkb_context_unref(m_ctx);
}

bool Keys::load(const std::string &layout, const std::string &variant, const std::string &options)
{
    if (!m_ctx) return false;
    xkb_rule_names names{};
    names.rules = "evdev";
    names.model = "pc105";
    names.layout = layout.empty() ? "us" : layout.c_str();
    names.variant = variant.c_str();
    names.options = options.c_str();
    xkb_keymap *map = xkb_keymap_new_from_names(m_ctx, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
    if (!map && m_map) return false;   // (the one it had stays)
    std::string madeLayout = layout.empty() ? "us" : layout, madeVariant = variant;
    if (!map) {
        // A layout this computer doesn't know: US
        xkb_rule_names us{};
        us.rules = "evdev";
        us.model = "pc105";
        us.layout = "us";
        us.options = options.c_str();   // (the options it was asked for still hold)
        map = xkb_keymap_new_from_names(m_ctx, &us, XKB_KEYMAP_COMPILE_NO_FLAGS);
        madeLayout = "us";
        madeVariant.clear();
    }
    if (!map) return false;
    if (m_state) xkb_state_unref(m_state);
    if (m_map) xkb_keymap_unref(m_map);
    m_map = map;
    m_state = xkb_state_new(m_map);
    m_layout = madeLayout;
    m_variant = madeVariant;
    m_options = options;
    return m_state != nullptr && madeLayout == (layout.empty() ? "us" : layout);
}

std::string Keys::keymapText() const
{
    if (!m_map) return {};
    char *s = xkb_keymap_get_as_string(m_map, XKB_KEYMAP_FORMAT_TEXT_V1);
    if (!s) return {};
    std::string out(s);
    free(s);
    return out;
}

Keys::Mods Keys::mods() const
{
    Mods m;
    if (!m_state) return m;
    m.depressed = xkb_state_serialize_mods(m_state, XKB_STATE_MODS_DEPRESSED);
    m.latched = xkb_state_serialize_mods(m_state, XKB_STATE_MODS_LATCHED);
    m.locked = xkb_state_serialize_mods(m_state, XKB_STATE_MODS_LOCKED);
    m.group = xkb_state_serialize_layout(m_state, XKB_STATE_LAYOUT_EFFECTIVE);
    return m;
}

Keys::Mods Keys::press(uint32_t evdev, bool down)
{
    if (m_state) xkb_state_update_key(m_state, evdev + 8, down ? XKB_KEY_DOWN : XKB_KEY_UP);
    return mods();
}
void Keys::reset()
{
    if (!m_map) return;
    if (m_state) xkb_state_unref(m_state);
    m_state = xkb_state_new(m_map);
}
}
