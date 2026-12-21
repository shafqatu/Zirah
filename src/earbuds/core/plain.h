#pragma once
// Earbuds and headphones of any other make, or of none. There's no common
// language for their noise control or for a bud leaving an ear, so this only
// carries what Bluetooth itself says about them: the battery, if it says.
#include "models.h"

namespace earbuds
{
class PlainTalk : public Talk
{
  public:
    explicit PlainTalk(const Model &model)
    {
        m_state.brand = Brand::Other;
        m_state.model = model.name;
        m_state.can = model.can;
    }
    void start() override
    {
        m_state.ready = true;
        say(Event::Ready);
        tell();
    }
    void feed(View) override {}
    bool set(std::string_view, int) override { return false; }
    /** What Bluetooth says, in percent; -1: it doesn't */
    void battery(int percent)
    {
        const Charge c{percent >= 0 && percent <= 100 ? percent : -1, false};
        if (c == m_state.one) return;
        m_state.one = c;
        tell();
    }
};
}
