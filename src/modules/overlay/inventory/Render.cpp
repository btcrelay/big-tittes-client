#include "rendering/ui/hud/Elements.hpp"

#include "modules/Manager.hpp"
#include "modules/overlay/inventory/Inventory.hpp"
#include "engine/sdk/actor/Status.hpp"
#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/GameIcons.hpp"
#include "rendering/ui/hud/Frame.hpp"

#include <string>

namespace bigtittes::rendering::ui::hud {
namespace {

constexpr int kColumns = 9;
constexpr int kRows = 3;
constexpr float kSlot = 16.0F;
constexpr float kSpacing = 18.0F;
constexpr float kInset = 2.0F;
constexpr float kWidth = 164.0F;

float height(int rows) {
    return 4.0F + static_cast<float>(rows - 1) * kSpacing + kSlot;
}

}

void render_inventory() {
    auto* self = client::feature::Manager::instance().find<client::feature::impl::overlay::Inventory>();
    if (self == nullptr || !self->is_enabled()) {
        return;
    }
    const int rows = self->show_hotbar() ? kRows + 1 : kRows;
    const Frame frame = begin(*self, kWidth, height(rows), {4.0F, 300.0F}, false);
    if (self->background()) {
        rect(frame, 0.0F, 0.0F, kWidth, height(rows), IM_COL32(0, 0, 0, 120), 3.0F);
    }
    const auto status = engine::sdk::actor::local_status();
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < kColumns; ++column) {
            const float x = kInset + static_cast<float>(column) * kSpacing;
            const float y = kInset + static_cast<float>(row) * kSpacing;
            if (self->background()) {
                rect(frame, x, y, kSlot, kSlot, IM_COL32(0, 0, 0, 55), 1.5F);
            }
            if (!status.has_inventory) {
                continue;
            }
            const int slot = row < kRows ? kColumns + row * kColumns + column : column;
            const auto& item = status.inventory[static_cast<std::size_t>(slot)];
            if (item.count <= 0) {
                continue;
            }
            const std::string icon = item.icon_key.empty()
                ? game_icons::resolve_block(item.name, item.aux)
                : game_icons::resolve(item.icon_atlas, item.icon_key, item.icon_frame);
            if (!icon.empty()) {
                canvas::image(frame.draw, icon, frame.at(x, y), kSlot, kSlot, IM_COL32_WHITE);
            }
            if (item.count > 1) {
                const std::string count = std::to_string(item.count);
                hud::text(frame, 0.65F, x + kSlot - text_width(0.65F, count) - 1.0F, y + kSlot - text_height(0.65F),
                          IM_COL32_WHITE, count);
            }
        }
    }
}

}
