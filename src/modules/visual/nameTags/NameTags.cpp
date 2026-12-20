#include "modules/visual/nameTags/NameTags.hpp"

#include "modules/Manager.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/FormattedText.hpp"
#include "rendering/ui/GameIcons.hpp"
#include "rendering/world/View.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace bigtittes::client::feature::impl::visual {
namespace {

namespace canvas = rendering::ui::canvas;
namespace formatted = rendering::ui::formatted;
using engine::sdk::actor::Effect;

// the game's font is 9 pixels a line; tags are laid out in those pixels and scaled into the world
constexpr float kFontHeight = 9.0F;
constexpr float kEquipmentScale = 1.1F;
constexpr float kEnchantScale = 0.7F;
constexpr float kCountScale = 0.75F;

std::string effect_icon(Effect id) {
    constexpr const char* kIcons[]{"",
                                   "speed",
                                   "slowness",
                                   "haste",
                                   "mining_fatigue",
                                   "strength",
                                   "",
                                   "",
                                   "jump_boost",
                                   "nausea",
                                   "regeneration",
                                   "resistance",
                                   "fire_resistance",
                                   "water_breathing",
                                   "invisibility",
                                   "blindness",
                                   "night_vision",
                                   "hunger",
                                   "weakness",
                                   "poison",
                                   "wither",
                                   "health_boost",
                                   "absorption",
                                   "",
                                   "levitation",
                                   "poison",
                                   "conduit_power",
                                   "slow_falling",
                                   "bad_omen",
                                   "village_hero",
                                   "darkness"};
    const auto index = static_cast<std::size_t>(id);
    return index < std::size(kIcons) ? rendering::ui::game_icons::resolve_effect(kIcons[index]) : std::string();
}

std::string roman(int value) {
    constexpr std::pair<int, const char*> kNumerals[]{{1000, "M"}, {900, "CM"}, {500, "D"}, {400, "CD"}, {100, "C"},
                                                      {90, "XC"},  {50, "L"},   {40, "XL"}, {10, "X"},   {9, "IX"},
                                                      {5, "V"},    {4, "IV"},   {1, "I"}};
    std::string out;
    for (const auto& [amount, numeral] : kNumerals) {
        while (value >= amount) {
            out += numeral;
            value -= amount;
        }
    }
    return out;
}

// the game's durability bar colour: green to red with what's left
ImU32 durability_color(float left) {
    return ImGui::ColorConvertFloat4ToU32(ImColor::HSV(std::clamp(left, 0.0F, 1.0F) / 3.0F, 1.0F, 1.0F));
}

// canvas::image sizes in menu units, so world pixel sizes get the unit divided back out
// one item slot of the equipment row: icon, its enchantments, the durability bar and a stack count
void draw_item(ImDrawList* draw, ImVec2 origin, float k, float x, float y, const NameTags::Item& item) {
    const auto& stack = item.stack;
    const std::string icon = stack.icon_key.empty()
        ? rendering::ui::game_icons::resolve_block(stack.name, stack.aux)
        : rendering::ui::game_icons::resolve(stack.icon_atlas, stack.icon_key, stack.icon_frame);
    if (!icon.empty()) {
        canvas::image(draw, icon, {std::round(origin.x + x * k), std::round(origin.y + y * k)},
                      16.0F * k / canvas::unit(), 16.0F * k / canvas::unit(), IM_COL32_WHITE);
    }
    float line = 0.0F;
    for (const std::string& label : item.enchants) {
        formatted::game_draw(draw, k * kEnchantScale, {origin.x + x * k, origin.y + (y - 2.0F + line) * k},
                             IM_COL32_WHITE, label, true);
        line += 6.0F;
    }
    if (stack.max_damage > 0) {
        const float used = static_cast<float>(stack.damage) / static_cast<float>(stack.max_damage);
        const float left = 1.0F - used;
        if (left < 1.0F) {
            const int shade = static_cast<int>(std::lround(255.0F - used * 255.0F));
            const ImVec2 bar{origin.x + (x + 2.0F) * k, origin.y + (y + 13.0F) * k};
            draw->AddRectFilled(bar, {bar.x + 13.0F * k, bar.y + 2.0F * k}, IM_COL32(0, 0, 0, 255));
            draw->AddRectFilled(bar, {bar.x + 12.0F * k, bar.y + 1.0F * k}, IM_COL32((255 - shade) / 4, 64, 0, 255));
            draw->AddRectFilled(bar, {bar.x + 13.0F * left * k, bar.y + 1.0F * k}, durability_color(left));
        }
    }
    if (item.stackable) {
        // our font's digits come out heavier than the game's, so the count is drawn smaller and kept in the icon's
        // corner
        const std::string count = std::to_string(stack.count);
        const float pixel = k * kCountScale;
        const float right = origin.x + 17.0F * k + x * k;
        formatted::game_draw(draw, pixel,
                             {right - formatted::game_width(pixel, count), origin.y + (y + 16.0F) * k - 7.0F * pixel},
                             IM_COL32_WHITE, count, true);
    }
}

}

NameTags::NameTags() : Base("visual.nametags", "NameTags", Category::visual) {
    describe("Renders nametags on entities through walls.");
    players_health_.depends_on(render_players_);
    players_distance_.depends_on(render_players_);
    players_effects_.depends_on(render_players_);
    players_max_distance_.depends_on(render_players_);
    equipment_.depends_on(render_players_);
    strength_indicator_.depends_on(render_players_);
    calculate_effects_.depends_on(strength_indicator_);
    animals_health_.depends_on(render_animals_);
    animals_distance_.depends_on(render_animals_);
    animals_effects_.depends_on(render_animals_);
    animals_max_distance_.depends_on(render_animals_);
    mobs_health_.depends_on(render_mobs_);
    mobs_distance_.depends_on(render_mobs_);
    mobs_effects_.depends_on(render_mobs_);
    mobs_max_distance_.depends_on(render_mobs_);
    ignore_invisibles_.describe("Determines if we draw a nametag\nfor invisible entities");
    auto_scale_.describe("Automatically scales up nametags\nthe further the distance.");
    scale_.describe("Size of the nametags");
    hide_bots_.describe("Hides bots if you're using antibot");
    render_players_.describe("Draws nametags on players");
    players_health_.describe(
        "Shows the player's health\nBedrock servers don't send other players' health, so players never show it");
    players_distance_.describe("Shows how far away the player is");
    players_effects_.describe("Shows the player's potion effects and absorption");
    players_max_distance_.describe("Maximum distance allowed to render.\nUse 0 to render at any distance.");
    equipment_.describe("Shows the player's held items and armor");
    strength_indicator_.describe(
        "Gives you an indicator of your enemies\npossible damage relative to yours.\n    \xC2\xA7"
        "a+ \xC2\xA7"
        "rEnemy deals less damage than you\n"
        "    \xC2\xA7"
        "e= \xC2\xA7"
        "rEnemy deals equal damage to you\n    \xC2\xA7"
        "c- \xC2\xA7"
        "rEnemy deals more damage than you");
    calculate_effects_.describe("Calculates potion effects to determine\ntotal possible damage. (Strength)");
    render_animals_.describe("Draws nametags on animals");
    animals_health_.describe("Shows the animal's health");
    animals_distance_.describe("Shows how far away the animal is");
    animals_effects_.describe("Shows the animal's potion effects and absorption");
    animals_max_distance_.describe("Maximum distance allowed to render.\nUse 0 to render at any distance.");
    render_mobs_.describe("Draws nametags on hostile mobs");
    mobs_health_.describe("Shows the mob's health");
    mobs_distance_.describe("Shows how far away the mob is");
    mobs_effects_.describe("Shows the mob's potion effects and absorption");
    mobs_max_distance_.describe("Maximum distance allowed to render.\nUse 0 to render at any distance.");
}

void NameTags::publish(std::vector<Shown> shown) {
    std::lock_guard lock(mutex_);
    shown_ = std::move(shown);
}

bool NameTags::shows(std::uint32_t identifier) const {
    std::lock_guard lock(mutex_);
    return std::any_of(shown_.begin(), shown_.end(), [identifier](const Shown& tag) {
        return tag.identifier == identifier;
    });
}

void NameTags::render() {
    // a game screen (inventory, forms, chests) frees the cursor and covers the world; the overlay would draw on top of
    // it
    if (!is_enabled() || !rendering::world::ready() || !rendering::is_game_cursor_locked()) {
        return;
    }
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    std::lock_guard lock(mutex_);
    // furthest first so the closest tag ends up on top
    std::vector<const Shown*> order;
    order.reserve(shown_.size());
    for (const Shown& tag : shown_) {
        order.push_back(&tag);
    }
    std::sort(order.begin(), order.end(), [](const Shown* a, const Shown* b) {
        return a->distance > b->distance;
    });
    for (const Shown* tag : order) {
        draw_tag(draw, *tag);
    }
}

void NameTags::draw_tag(ImDrawList* draw, const Shown& tag) const {
    float shift[3]{};
    if (!rendering::world::render_offset(tag.identifier, tag.position, shift)) {
        const float behind = 1.0F - rendering::world::partial_tick();
        for (int axis = 0; axis < 3; ++axis) {
            shift[axis] = -tag.delta[axis] * behind;
        }
    }
    const float height = tag.high[1] - tag.low[1];
    const float anchor[3]{(tag.low[0] + tag.high[0]) * 0.5F + shift[0], tag.low[1] + shift[1] + height + 0.5F,
                          (tag.low[2] + tag.high[2]) * 0.5F + shift[2]};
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
    const float half = formatted::game_width(k, tag.text) / k / 2.0F;
    const float top = -(kFontHeight - 1.0F);
    const ImVec2 min{origin.x + (-half - 2.0F) * k, origin.y + top * k};
    const ImVec2 max{origin.x + (half + 2.0F) * k, origin.y + 2.0F * k};
    draw->AddRectFilled(min, max, tag.background);
    draw->AddRect(min, max, tag.border, 0.0F, 0, k);
    formatted::game_draw(draw, k, {origin.x - half * k, origin.y + (top + 2.0F) * k}, tag.text_color, tag.text);

    bool effects_drawn = false;
    if (!tag.effects.empty()) {
        // effects sit in half-size space: 18 pixel icons, 20 apart
        float x = -static_cast<float>(tag.effects.size()) * 10.0F - 5.0F;
        for (const auto& effect : tag.effects) {
            const ImVec2 at{origin.x + (x + 6.0F) * 0.5F * k, origin.y + (top - 30.0F) * 0.5F * k};
            if (const std::string icon = effect_icon(effect.id); !icon.empty()) {
                canvas::image(draw, icon, at, 9.0F * k / canvas::unit(), 9.0F * k / canvas::unit(), IM_COL32_WHITE);
            }
            formatted::game_draw(draw, k * 0.5F, at, IM_COL32_WHITE, roman(effect.amplifier + 1));
            x += 20.0F;
            effects_drawn = true;
        }
    }
    if (!tag.equipment) {
        return;
    }
    const ImVec2 row{origin.x, origin.y + (effects_drawn ? -8.0F * k : 0.0F)};
    const float scaled = k * kEquipmentScale;
    float x = tag.held ? -8.0F : -16.0F;
    const float y = -26.0F;
    if (tag.off_hand) {
        x -= 8.0F;
    }
    x -= 8.0F * static_cast<float>(tag.armor.size());
    if (tag.held) {
        draw_item(draw, row, scaled, x, y, *tag.held);
    }
    for (const Item& piece : tag.armor) {
        x += 16.0F;
        draw_item(draw, row, scaled, x, y, piece);
    }
    if (tag.off_hand) {
        x += 16.0F;
        draw_item(draw, row, scaled, x, y, *tag.off_hand);
    }
}

const Registration<NameTags> registration;

}
