#include "modules/misc/murderFinder/MurderFinder.hpp"

#include "modules/Manager.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/FormattedText.hpp"

#include <imgui.h>

namespace bigtittes::client::feature::impl::misc {

MurderFinder::MurderFinder() : Base("misc.murderfinder", "MurdererFinder", Category::misc) {
    describe("Shows a list of suspected Murderers.");
    callout_.describe("Calls out who the suspected murderer is in chat.");
    delay_.describe("Delay between murderer callouts.");
    messages_.describe("Use %s to use the murderer's name");
    murderer_items_.describe("Items that give a murderer away\nAdd items or categories: swords, axes, pickaxes, "
                             "shovels, hoes, blocks, food, potions");
    delay_.depends_on(callout_);
    messages_.depends_on(callout_);
}

void MurderFinder::publish(std::vector<std::string> names) {
    std::lock_guard lock(mutex_);
    names_ = std::move(names);
}

void MurderFinder::on_disable() {
    publish({});
}

// "Murderer List" underlined at the top middle, the names under it, 10 gui pixels a line
void MurderFinder::render() {
    std::lock_guard lock(mutex_);
    if (!is_enabled() || names_.empty() || rendering::is_hud_hidden()) {
        return;
    }
    namespace formatted = rendering::ui::formatted;
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const float pixel = rendering::ui::canvas::u(1.0F);
    const float x = ImGui::GetIO().DisplaySize.x * 0.5F - 20.0F * pixel;
    float y = 15.0F * pixel;
    constexpr std::string_view kTitle = "Murderer List";
    formatted::game_draw(draw, pixel, {x, y}, IM_COL32_WHITE, kTitle, true);
    const float underline = y + 8.0F * pixel;
    const float width = formatted::game_width(pixel, kTitle);
    draw->AddRectFilled({x + pixel, underline + pixel}, {x + width + pixel, underline + 2.0F * pixel},
                        IM_COL32(63, 63, 63, 255));
    draw->AddRectFilled({x, underline}, {x + width, underline + pixel}, IM_COL32_WHITE);
    y = 25.0F * pixel;
    for (const std::string& name : names_) {
        formatted::game_draw(draw, pixel, {x, y}, IM_COL32_WHITE, name, true);
        y += 10.0F * pixel;
    }
}

const Registration<MurderFinder> registration;

}
