#include "modules/player/autoTotem/AutoTotem.hpp"

#include "modules/Manager.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/ui/Canvas.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace bigtittes::client::feature::impl::player {

AutoTotem::AutoTotem() : Base("player.autototem", "AutoTotem", Category::player) {
    describe("Automatically equips totems to your offhand");
    mode_.describe("Hover equips only the totem under the cursor.");
    hover_delay_.depends_on(mode_, {1});
    random_slot_.depends_on(mode_, {0});
    delay_.depends_on(mode_, {0});
    extra_randomization_.depends_on(mode_, {0});
    offhand_items_.depends_on(offhand_whitelist_);
    offhand_whitelist_.set_compact_list(offhand_items_);
    offhand_whitelist_.describe("Only replace occupied offhand slots if their item is enabled in the list.");
    double_hand_.describe("Also equip a spare totem in your currently selected hotbar slot.");
    silent_open_.depends_on(open_inventory_);
    silent_move_delay_.depends_on(silent_open_);
    open_inventory_.describe("Opens your inventory to equip a totem");
    silent_open_.describe("Silently opens your inventory to equip a totem");
    silent_move_delay_.describe("Delay before preventing movement keys after silently opening the inventory");
    close_inventory_.describe("Closes your inventory after equipping a totem");
    inventory_only_.describe("Only equips a totem when in your inventory");
    random_slot_.describe("Chooses a random totem slot from your inventory");
    delay_.describe("How long to wait before equipping a totem");
    extra_randomization_.describe("Adds human-like timing variance while equipping totems");
    show_totem_count_.describe("Renders your totem count on the center of your screen");
}

double AutoTotem::delay() {
    if (hover()) {
        return 0.0;
    }
    if (!extra_randomization_.value()) {
        return delay_.random();
    }
    // mostly around the middle of the range, and now and then a much longer pause like a person hesitating
    const double low = delay_.low();
    const double high = delay_.high();
    const double range = std::max(1.0, high - low);
    std::normal_distribution<double> spread(low + range * 0.5, std::max(1.0, range / 4.0));
    double result = std::clamp(spread(random_), low, high);
    if (std::uniform_real_distribution<double>(0.0, 1.0)(random_) < 0.18) {
        const double extra_low = std::max(120.0, range * 1.25);
        const double extra_high = std::max(350.0, range * 3.25);
        result += std::uniform_real_distribution<double>(extra_low, extra_high)(random_);
    }
    return result;
}

void AutoTotem::render() {
    const int count = totem_count_.load();
    if (!is_enabled() || !show_totem_count_.value() || count < 0 || ImGui::GetCurrentContext() == nullptr ||
        rendering::is_menu_visible() || !rendering::is_game_cursor_locked()) {
        return;
    }
    namespace canvas = rendering::ui::canvas;
    const ImU32 color = count >= 4 ? IM_COL32(2, 190, 58, 255)
                                   : (count >= 2 ? IM_COL32(255, 249, 18, 255) : IM_COL32(255, 20, 20, 255));
    const std::string text = std::to_string(count);
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float width = canvas::text_width(canvas::Font::regular, 1.0F, text);
    const float x = display.x * 0.5F - std::ceil(width * 0.5F) + canvas::u(1.0F);
    const float y = display.y * 0.5F + canvas::u(10.0F);
    canvas::text(ImGui::GetForegroundDrawList(), canvas::Font::regular, 1.0F, {x, y}, color, text);
}

const Registration<AutoTotem> registration;

}
