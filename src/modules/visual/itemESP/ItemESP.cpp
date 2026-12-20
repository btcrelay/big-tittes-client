#include "modules/visual/itemESP/ItemESP.hpp"

#include "modules/Manager.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/ui/FormattedText.hpp"
#include "rendering/world/View.hpp"

#include <algorithm>
#include <cmath>

namespace bigtittes::client::feature::impl::visual {
namespace {

namespace formatted = rendering::ui::formatted;

constexpr float kFontHeight = 9.0F;
constexpr ImU32 kBackground = IM_COL32(20, 20, 20, 64);

}

ItemESP::ItemESP() : Base("visual.itemesp", "ItemESP", Category::visual) {
    describe("Renders tags on dropped items.");
    allowed_items_.depends_on(whitelist_only_);
    show_distance_.describe("Shows the distance of the item.");
    group_items_.describe("Groups items into easier to read tags.");
    auto_scale_.describe("Automatically scales up tags\nthe further the distance.");
    scale_.describe("Size of the tags");
    whitelist_only_.describe("Only renders whitelisted items.");
    allowed_items_.describe(
        "Items that get a tag\nAdd items or categories: swords, axes, pickaxes, shovels, hoes, blocks, food, potions");
}

void ItemESP::publish(std::vector<Shown> shown) {
    std::lock_guard lock(mutex_);
    shown_ = std::move(shown);
}

void ItemESP::render() {
    if (!is_enabled() || !rendering::world::ready() || !rendering::is_game_cursor_locked()) {
        return;
    }
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    std::lock_guard lock(mutex_);
    for (const Shown& tag : shown_) {
        draw_tag(draw, tag);
    }
}

void ItemESP::draw_tag(ImDrawList* draw, const Shown& tag) const {
    if (tag.lines.empty()) {
        return;
    }
    const float partial = rendering::world::partial_tick();
    float anchor[3]{};
    for (int axis = 0; axis < 3; ++axis) {
        anchor[axis] = tag.previous[axis] + (tag.position[axis] - tag.previous[axis]) * partial;
    }
    anchor[1] += 0.75F;
    float world_per_pixel = static_cast<float>(0.03333335 * scale_.value());
    if (auto_scale_.value()) {
        const float grown = tag.distance / 5.0F <= 2.0F ? 2.0F : tag.distance / 5.0F;
        world_per_pixel = static_cast<float>(0.01666666753590107 * grown * scale_.value());
    }
    // how many screen pixels one font pixel covers at the tag's distance
    const float above[3]{anchor[0], anchor[1] + world_per_pixel, anchor[2]};
    ImVec2 origin{};
    ImVec2 up{};
    if (!rendering::world::project(anchor, origin) || !rendering::world::project(above, up)) {
        return;
    }
    const float k = origin.y - up.y;
    if (!(k > 0.0F) || k > 1000.0F) {
        return;
    }
    float half = 0.0F;
    for (const std::string& line : tag.lines) {
        half = std::max(half, std::floor(formatted::game_width(k, line) / k / 2.0F));
    }
    const float top = -(kFontHeight * static_cast<float>(tag.lines.size()) - 1.0F);
    draw->AddRectFilled({origin.x + (-half - 2.0F) * k, origin.y + top * k},
                        {origin.x + (half + 2.0F) * k, origin.y + 2.0F * k}, kBackground);
    float y = top + 2.0F;
    for (const std::string& line : tag.lines) {
        const float line_half = std::floor(formatted::game_width(k, line) / k / 2.0F);
        formatted::game_draw(draw, k, {origin.x - line_half * k, origin.y + y * k}, IM_COL32_WHITE, line);
        y += kFontHeight;
    }
}

const Registration<ItemESP> registration;

}
