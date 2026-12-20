#include "rendering/ui/hud/Elements.hpp"

#include "modules/Manager.hpp"
#include "modules/hud/reachDisplay/ReachDisplay.hpp"
#include "rendering/ui/hud/Frame.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace bigtittes::rendering::ui::hud {

void render_reach_display() {
    auto* self = client::feature::Manager::instance().find<client::feature::impl::overlay::ReachDisplay>();
    if (self == nullptr || !self->is_enabled()) {
        return;
    }
    char text[32];
    std::snprintf(text, sizeof(text), "%.2f blocks", static_cast<double>(self->last_reach()));
    // our font runs wider than the reference one, so the 50 wide box grows to keep the 5 unit padding on both sides
    const float width = std::max(50.0F, std::ceil(text_width(1.0F, text)) + 10.0F);
    const Frame frame = begin(*self, width, 20.0F, {60.0F, 40.0F}, self->background());
    const float x = std::floor((width - text_width(1.0F, text)) * 0.5F);
    const float y = std::floor(10.0F - text_height(1.0F) * 0.5F);
    if (frame.background) {
        hud::text(frame, 1.0F, x, y, IM_COL32_WHITE, text);
    } else {
        shadow_text(frame, 1.0F, x, y, IM_COL32_WHITE, IM_COL32(0, 0, 0, 128), text);
    }
}

}
