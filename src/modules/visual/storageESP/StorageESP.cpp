#include "modules/visual/storageESP/StorageESP.hpp"

#include "modules/Manager.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/world/View.hpp"

#include <imgui.h>

namespace bigtittes::client::feature::impl::visual {
namespace {

using engine::sdk::world::Storage;
using engine::sdk::world::StorageType;

ImU32 to_u32(const setting::Color::Value& value) {
    return ImGui::ColorConvertFloat4ToU32({value[0], value[1], value[2], value[3]});
}

// the outline of an open container is the fill color inverted, drawn at 0.7 alpha whatever the fill alpha is
ImU32 inverted(ImU32 color) {
    return IM_COL32(255 - (color & 0xFF), 255 - ((color >> 8) & 0xFF), 255 - ((color >> 16) & 0xFF), 178);
}

}

StorageESP::StorageESP() : Base("visual.storageesp", "StorageESP", Category::visual) {
    describe("Renders storage blocks like chests and furnaces through walls");
    chest_color_.depends_on(render_chests_);
    trapped_color_.depends_on(render_trapped_);
    ender_color_.depends_on(render_ender_);
    hopper_color_.depends_on(render_hopper_);
    furnace_color_.depends_on(render_furnace_);
    dispenser_color_.depends_on(render_dispenser_);
    dropper_color_.depends_on(render_dropper_);
    outline_open_.describe("Outlines open chests by contrasting color");
    render_chests_.describe("Highlights chests through walls");
    chest_color_.describe("Color of highlighted chests");
    render_trapped_.describe("Highlights trapped chests through walls");
    trapped_color_.describe("Color of highlighted trapped chests");
    render_ender_.describe("Highlights ender chests through walls");
    ender_color_.describe("Color of highlighted ender chests");
    render_hopper_.describe("Highlights hoppers through walls");
    hopper_color_.describe("Color of highlighted hoppers");
    render_furnace_.describe("Highlights furnaces through walls");
    furnace_color_.describe("Color of highlighted furnaces");
    render_dispenser_.describe("Highlights dispensers through walls");
    dispenser_color_.describe("Color of highlighted dispensers");
    render_dropper_.describe("Highlights droppers through walls");
    dropper_color_.describe("Color of highlighted droppers");
}

void StorageESP::publish(std::vector<Storage> found) {
    std::lock_guard lock(found_mutex_);
    found_ = std::move(found);
    found_at_ = std::chrono::steady_clock::now();
}

void StorageESP::render() {
    // a container screen (or any game screen) frees the cursor; the boxes go with it instead of hanging on stale data
    if (!is_enabled() || !rendering::world::ready() ||
        (!rendering::is_game_cursor_locked() && !rendering::is_menu_visible())) {
        return;
    }
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    std::lock_guard lock(found_mutex_);
    // the scan runs from the turn update, which stops while a screen is open
    if (std::chrono::steady_clock::now() - found_at_ > std::chrono::milliseconds(250)) {
        return;
    }
    for (const Storage& storage : found_) {
        ImU32 color = 0;
        switch (storage.type) {
        case StorageType::chest:
            if (!storage.trapped && render_chests_.value()) {
                color = to_u32(chest_color_.value());
            } else if (storage.trapped && render_trapped_.value()) {
                color = to_u32(trapped_color_.value());
            }
            break;
        case StorageType::ender_chest:
            color = render_ender_.value() ? to_u32(ender_color_.value()) : 0;
            break;
        case StorageType::hopper:
            color = render_hopper_.value() ? to_u32(hopper_color_.value()) : 0;
            break;
        case StorageType::furnace:
            color = render_furnace_.value() ? to_u32(furnace_color_.value()) : 0;
            break;
        case StorageType::dispenser:
            color = render_dispenser_.value() ? to_u32(dispenser_color_.value()) : 0;
            break;
        case StorageType::dropper:
            color = render_dropper_.value() ? to_u32(dropper_color_.value()) : 0;
            break;
        }
        if (color == 0) {
            continue;
        }
        // chest models sit 1px in from each side and stop 2px short of the top, a full block box looks like it breathes
        // when you walk
        const bool chest_model = storage.type == StorageType::chest || storage.type == StorageType::ender_chest;
        const float inset = chest_model ? 1.0F / 16.0F : 0.0F;
        const float height = chest_model ? 14.0F / 16.0F : 1.0F;
        const float low[3]{static_cast<float>(storage.x) + inset, static_cast<float>(storage.y),
                           static_cast<float>(storage.z) + inset};
        const float high[3]{static_cast<float>(storage.x) + 1.0F - inset, low[1] + height,
                            static_cast<float>(storage.z) + 1.0F - inset};
        // every face is filled with both windings, so a face reads at twice its alpha like the reference box
        rendering::world::box_filled(draw, low, high, color);
        rendering::world::box_filled(draw, low, high, color);
        if (chest_model && outline_open_.value() && storage.openness > 0.0F) {
            rendering::world::box_outline(draw, low, high, inverted(color), 3.0F);
        }
    }
}

const Registration<StorageESP> registration;

}
