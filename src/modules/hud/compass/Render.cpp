#include "rendering/ui/hud/Elements.hpp"

#include "modules/Manager.hpp"
#include "modules/hud/compass/Compass.hpp"
#include "engine/sdk/actor/Status.hpp"
#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/hud/Frame.hpp"

#include <cmath>
#include <string>

namespace bigtittes::rendering::ui::hud {
namespace {

constexpr float kWidth = 308.0F;
constexpr float kHeight = 30.0F;
constexpr float kSpan = 70.0F;

const char* cardinal(int heading) {
    constexpr const char* kNames[]{"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    return kNames[(heading / 45) % 8];
}

void label(const Frame& frame, std::string_view text, float x, float y, ImU32 color) {
    const float half = text_width(0.7F, text) * 0.5F;
    if (frame.background) {
        shadow_text(frame, 0.7F, x - half, y, color, IM_COL32(0, 0, 0, 30), text);
    } else {
        shadow_text(frame, 0.7F, x - half, y, IM_COL32(230, 230, 230, 255), IM_COL32(0, 0, 0, 150), text);
    }
}

}

void render_compass() {
    auto* self = client::feature::Manager::instance().find<client::feature::impl::overlay::Compass>();
    if (self == nullptr || !self->is_enabled()) {
        return;
    }
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const Frame frame =
        begin(*self, kWidth, kHeight, {display.x / canvas::unit() * 0.5F - kWidth * 0.5F, 20.0F}, self->background());
    const auto status = engine::sdk::actor::local_status();
    if (!status.valid) {
        return;
    }
    float heading = std::fmod(engine::sdk::actor::local_yaw(), 360.0F);
    if (heading < -180.0F) {
        heading += 360.0F;
    }
    if (heading > 180.0F) {
        heading -= 360.0F;
    }
    heading += 180.0F;

    frame.draw->PushClipRect(frame.at(0.0F, -10.0F), frame.at(kWidth, kHeight), true);
    const float mid = kHeight * 0.5F;
    const int first = static_cast<int>(std::ceil(heading - kSpan));
    for (int degree = first; static_cast<float>(degree) < heading + kSpan; ++degree) {
        const float x = (static_cast<float>(degree) - (heading - kSpan)) / (kSpan * 2.0F) * (kWidth + 4.0F);
        const int wrapped = ((degree % 360) + 360) % 360;
        if (wrapped % 45 == 0) {
            if (!frame.background) {
                image(frame, "compassbigpoint", x - 3.5F + 0.5F, mid - 6.0F + 0.5F, 7.0F, 10.0F,
                      IM_COL32(0, 0, 0, 100));
            }
            image(frame, "compassbigpoint", x - 3.5F, mid - 6.0F, 7.0F, 10.0F, IM_COL32_WHITE);
            label(frame, cardinal(wrapped), x, mid + 4.0F, IM_COL32_WHITE);
        } else if (wrapped % 5 == 0) {
            if (!frame.background) {
                image(frame, "compasssmallpoint", x - 3.5F + 0.5F, mid - 6.0F + 0.5F, 7.0F, 8.0F,
                      IM_COL32(0, 0, 0, 50));
            }
            image(frame, "compasssmallpoint", x - 3.5F, mid - 6.0F, 7.0F, 8.0F, IM_COL32_WHITE);
            if (wrapped % 15 == 0) {
                label(frame, std::to_string(wrapped), x, mid + 4.0F, IM_COL32(163, 163, 163, 255));
            }
        }
    }
    image(frame, "compassarrow", kWidth * 0.5F - 5.0F + 2.3F, -2.5F, 16.0F * 18.0F / 31.0F, 16.0F, IM_COL32_WHITE);
    const std::string text = std::to_string(static_cast<int>(heading));
    shadow_text(frame, 0.8F, kWidth * 0.5F + 2.3F - text_width(0.8F, text) * 0.5F, -8.0F, IM_COL32(230, 230, 230, 255),
                IM_COL32(0, 0, 0, 180), text);
    frame.draw->PopClipRect();
}

}
