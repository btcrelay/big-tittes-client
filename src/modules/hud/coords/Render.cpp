#include "rendering/ui/hud/Elements.hpp"

#include "modules/Manager.hpp"
#include "modules/hud/coords/Coords.hpp"
#include "engine/sdk/actor/Status.hpp"
#include "engine/sdk/world/Block.hpp"
#include "rendering/ui/hud/Frame.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace bigtittes::rendering::ui::hud {
namespace {

using client::feature::impl::overlay::Coords;

constexpr ImU32 kDivider = IM_COL32(255, 255, 255, 51);
constexpr ImU32 kShadow = IM_COL32(0, 0, 0, 128);

float horizontal_width = 100.0F;
constexpr ImU32 kBiomeColor = IM_COL32(170, 170, 170, 255);

void label(const Frame& frame, float scale, float x, float y, std::string_view value) {
    x = std::floor(x);
    if (frame.background) {
        hud::text(frame, scale, x, y, IM_COL32_WHITE, value);
    } else {
        shadow_text(frame, scale, x, y, IM_COL32_WHITE, kShadow, value);
    }
}

std::string current_biome(const engine::sdk::actor::Status&) {
    return engine::sdk::world::player_biome();
}

void biome_line(const Frame& frame, float x, float center, const std::string& biome) {
    const float y = std::floor(center - text_height(0.7F) * 0.5F);
    label(frame, 0.7F, x, y, "BIOME:");
    const float value_x = std::floor(x + text_width(0.7F, "BIOME:") + 4.0F);
    if (frame.background) {
        hud::text(frame, 0.7F, value_x, y, kBiomeColor, biome);
    } else {
        shadow_text(frame, 0.7F, value_x, y, kBiomeColor, kShadow, biome);
    }
}

float heading(float yaw) {
    float value = std::fmod(yaw, 360.0F);
    if (value < -180.0F) {
        value += 360.0F;
    }
    if (value > 180.0F) {
        value -= 360.0F;
    }
    return value + 180.0F;
}

void arrow(const Frame& frame, float center_x, float center_y, bool positive) {
    const float x = center_x - 4.0F;
    const float y = center_y - 4.0F;
    rect(frame, x, y, 8.0F, 8.0F, IM_COL32(26, 25, 26, 145));
    if (positive) {
        triangle(frame, {x + 1.8F, y + 4.5F}, {x + 5.7F, y + 4.5F}, {x + 4.0F, y + 2.5F}, IM_COL32(5, 134, 105, 255));
    } else {
        triangle(frame, {x + 1.8F, y + 3.0F}, {x + 4.0F, y + 5.0F}, {x + 5.7F, y + 3.0F}, IM_COL32(250, 50, 56, 255));
    }
}

// value text centred on the row, its small axis letter sitting on the same baseline
void axis_value(const Frame& frame, float x, float center, float label_scale, float value_scale, const char* name,
                int number) {
    const float value_y = std::floor(center - text_height(value_scale) * 0.5F);
    const float label_y = std::floor(value_y + text_height(value_scale) - text_height(label_scale) - 0.5F);
    label(frame, label_scale, x, label_y, name);
    label(frame, value_scale, x + text_width(label_scale, name) + 2.5F, value_y, std::to_string(number));
}

void render_vertical(const Frame& frame, const engine::sdk::actor::Status& status, float facing) {
    const float row = 22.5F;
    const float left = 8.0F;
    const int values[3]{static_cast<int>(std::lround(status.x)), static_cast<int>(std::lround(status.y)),
                        static_cast<int>(std::lround(status.z))};
    const char* names[3]{"X", "Y", "Z"};
    for (int axis = 0; axis < 3; ++axis) {
        axis_value(frame, left, row * (static_cast<float>(axis) + 0.5F), 0.7F, 1.1F, names[axis], values[axis]);
    }
    arrow(frame, 70.0F - 12.0F, row * 0.5F, facing > 0.0F && facing < 180.0F);
    arrow(frame, 70.0F - 12.0F, row * 2.5F, facing > 90.0F && facing < 270.0F);
    for (int index = 1; index <= 3; ++index) {
        rect(frame, left, std::floor(row * static_cast<float>(index)), 70.0F - 16.0F, 1.0F, kDivider);
    }
    biome_line(frame, left, row * 3.5F, current_biome(status));
}

void render_horizontal(const Frame& frame, const engine::sdk::actor::Status& status, float facing) {
    // 35 tall like the reference: coordinates centred on the top half, the biome line on the bottom half
    const float center = 35.0F / 4.0F + 1.0F;
    const int values[3]{static_cast<int>(std::lround(status.x)), static_cast<int>(std::lround(status.y)),
                        static_cast<int>(std::lround(status.z))};
    const char* names[3]{"X", "Y", "Z"};
    float offset = 10.0F;
    for (int axis = 0; axis < 3; ++axis) {
        const std::string value = std::to_string(values[axis]);
        axis_value(frame, offset, center, 0.75F, 1.2F, names[axis], values[axis]);
        offset += text_width(0.75F, names[axis]) + 2.5F;
        offset += std::max(22.0F, 5.0F + text_width(1.2F, "0") * static_cast<float>(value.size()));
        if (axis == 0) {
            arrow(frame, offset, center, facing > 0.0F && facing < 180.0F);
            offset += 10.0F;
        }
        if (axis < 2) {
            rect(frame, std::floor(offset), center - 4.0F, 1.2F, 8.0F, kDivider);
            offset += 10.0F;
        }
    }
    arrow(frame, offset, center, facing > 90.0F && facing < 270.0F);
    // arrow is 8 wide around offset, so 4 + 10 mirrors the 10 of padding on the left
    horizontal_width = offset + 14.0F;
    biome_line(frame, 10.0F, 35.0F * 0.75F, current_biome(status));
}

}

void render_coords() {
    auto* self = client::feature::Manager::instance().find<Coords>();
    if (self == nullptr || !self->is_enabled()) {
        return;
    }
    const auto status = engine::sdk::actor::local_status();
    const bool vertical = self->vertical();
    const Frame frame =
        begin(*self, vertical ? 70.0F : horizontal_width, vertical ? 90.0F : 35.0F, {4.0F, 135.0F}, self->background());
    if (!status.valid) {
        return;
    }
    const float facing = heading(status.yaw);
    if (vertical) {
        render_vertical(frame, status, facing);
    } else {
        render_horizontal(frame, status, facing);
    }
}

}
