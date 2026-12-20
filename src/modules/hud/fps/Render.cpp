#include "rendering/ui/hud/Elements.hpp"

#include "modules/Manager.hpp"
#include "modules/hud/fps/Fps.hpp"
#include "rendering/ui/hud/Frame.hpp"

#include <cmath>
#include <string>

namespace bigtittes::rendering::ui::hud {

void render_fps() {
    auto* self = client::feature::Manager::instance().find<client::feature::impl::overlay::Fps>();
    if (self == nullptr || !self->is_enabled()) {
        return;
    }
    const Frame frame = begin(*self, 50.0F, 20.0F, {4.0F, 40.0F}, self->background());
    const std::string text = std::to_string(static_cast<int>(std::lround(ImGui::GetIO().Framerate))) + " FPS";
    const float x = std::floor(25.0F - text_width(1.2F, text) * 0.5F);
    const float y = std::floor(10.0F - text_height(1.2F) * 0.5F);
    if (frame.background) {
        hud::text(frame, 1.2F, x, y, IM_COL32_WHITE, text);
    } else {
        shadow_text(frame, 1.2F, x, y, IM_COL32_WHITE, IM_COL32(0, 0, 0, 128), text);
    }
}

}
