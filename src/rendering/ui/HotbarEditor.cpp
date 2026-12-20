#include "rendering/ui/HotbarEditor.hpp"

#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/GameIcons.hpp"
#include "rendering/ui/Theme.hpp"

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

namespace bigtittes::rendering::ui::hotbar_editor {
namespace {

using namespace canvas;
using client::feature::setting::Hotbar;

constexpr float kAddHeight = 20.0F;
constexpr float kRowHeight = 15.0F;
constexpr float kRowSlot = 9.0F;
constexpr float kPickerWidth = 332.0F;
constexpr float kPickerHeader = 20.0F;
constexpr float kPreviewWidth = 70.0F;
constexpr float kCell = 27.5F;
constexpr float kSearchHeight = 40.0F;
constexpr float kListHeight = 110.0F;
constexpr float kSelectorHeight = 50.0F;
constexpr int kColumns = 9;

struct Item {
    std::string name;
    int aux = -1;
    std::string label;
    // an item texture, or empty for a block drawn from its block texture
    std::string texture;
};

struct Picker {
    Hotbar* hotbar = nullptr;
    std::size_t layout = 0;
    int slot = 0;
    std::array<char, 64> search{};
    float scroll = 0.0F;
};

Picker picker;

std::string title_of(std::string_view name) {
    std::string out;
    bool start = true;
    for (const char c : name) {
        if (c == '_') {
            out.push_back(' ');
            start = true;
            continue;
        }
        out.push_back(start ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c);
        start = false;
    }
    return out;
}

std::string lower(std::string_view text) {
    std::string out;
    for (const char c : text) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

Item item(std::string name, std::string texture) {
    std::string label = title_of(name);
    return {std::move(name), -1, std::move(label), "textures/items/" + texture};
}

Item block(std::string name) {
    std::string label = title_of(name);
    return {std::move(name), -1, std::move(label), {}};
}

Item splash(int aux, std::string effect, std::string texture) {
    return {"splash_potion", aux, "Splash Potion of " + effect, "textures/items/potion_bottle_splash_" + texture};
}

// what the original offers before anything is searched: the usual pvp kit
const std::vector<Item>& defaults() {
    static const std::vector<Item> list{
        item("diamond_sword", "diamond_sword"),
        item("diamond_pickaxe", "diamond_pickaxe"),
        item("diamond_axe", "diamond_axe"),
        item("bow", "bow_standby"),
        item("cooked_beef", "beef_cooked"),
        item("ender_pearl", "ender_pearl"),
        item("snowball", "snowball"),
        item("egg", "egg"),
        item("fishing_rod", "fishing_rod_uncast"),
        item("golden_apple", "apple_golden"),
        item("enchanted_golden_apple", "apple_golden"),
        item("water_bucket", "bucket_water"),
        item("lava_bucket", "bucket_lava"),
        splash(21, "Healing", "heal"),
        splash(28, "Regeneration", "regeneration"),
        splash(14, "Swiftness", "moveSpeed"),
        splash(12, "Fire Resistance", "fireResistance"),
        splash(25, "Poison", "poison"),
        item("mushroom_stew", "mushroom_stew"),
        block("stone"),
    };
    return list;
}

// everything search can find; bedrock item names, drawn from the pack textures they use
const std::vector<Item>& catalog() {
    static const std::vector<Item> list = [] {
        std::vector<Item> all;
        constexpr std::pair<std::string_view, std::string_view> kTools[]{
            {"wooden", "wood"}, {"stone", "stone"},     {"iron", "iron"},
            {"golden", "gold"}, {"diamond", "diamond"}, {"netherite", "netherite"}};
        for (const auto& [material, texture] : kTools) {
            for (const std::string_view kind : {"sword", "pickaxe", "axe", "shovel", "hoe"}) {
                all.push_back(item(std::string(material) + "_" + std::string(kind),
                                   std::string(texture) + "_" + std::string(kind)));
            }
        }
        constexpr std::pair<std::string_view, std::string_view> kArmor[]{
            {"leather", "leather"}, {"chainmail", "chainmail"}, {"iron", "iron"},
            {"golden", "gold"},     {"diamond", "diamond"},     {"netherite", "netherite"}};
        for (const auto& [material, texture] : kArmor) {
            for (const std::string_view piece : {"helmet", "chestplate", "leggings", "boots"}) {
                all.push_back(item(std::string(material) + "_" + std::string(piece),
                                   std::string(texture) + "_" + std::string(piece)));
            }
        }
        for (const auto& [name, texture] :
             std::initializer_list<std::pair<const char*, const char*>>{{"bow", "bow_standby"},
                                                                        {"crossbow", "crossbow_standby"},
                                                                        {"arrow", "arrow"},
                                                                        {"trident", "trident"},
                                                                        {"mace", "mace"},
                                                                        {"cooked_beef", "beef_cooked"},
                                                                        {"cooked_porkchop", "porkchop_cooked"},
                                                                        {"cooked_chicken", "chicken_cooked"},
                                                                        {"cooked_mutton", "mutton_cooked"},
                                                                        {"bread", "bread"},
                                                                        {"baked_potato", "potato_baked"},
                                                                        {"carrot", "carrot"},
                                                                        {"golden_carrot", "carrot_golden"},
                                                                        {"apple", "apple"},
                                                                        {"golden_apple", "apple_golden"},
                                                                        {"enchanted_golden_apple", "apple_golden"},
                                                                        {"mushroom_stew", "mushroom_stew"},
                                                                        {"rabbit_stew", "rabbit_stew"},
                                                                        {"cookie", "cookie"},
                                                                        {"melon_slice", "melon"},
                                                                        {"ender_pearl", "ender_pearl"},
                                                                        {"snowball", "snowball"},
                                                                        {"egg", "egg"},
                                                                        {"fishing_rod", "fishing_rod_uncast"},
                                                                        {"flint_and_steel", "flint_and_steel"},
                                                                        {"fire_charge", "fireball"},
                                                                        {"totem_of_undying", "totem"},
                                                                        {"shears", "shears"},
                                                                        {"bucket", "bucket_empty"},
                                                                        {"water_bucket", "bucket_water"},
                                                                        {"lava_bucket", "bucket_lava"},
                                                                        {"milk_bucket", "bucket_milk"},
                                                                        {"wind_charge", "wind_charge"},
                                                                        {"stick", "stick"},
                                                                        {"diamond", "diamond"},
                                                                        {"iron_ingot", "iron_ingot"},
                                                                        {"gold_ingot", "gold_ingot"},
                                                                        {"emerald", "emerald"},
                                                                        {"elytra", "elytra"},
                                                                        {"ender_eye", "ender_eye"},
                                                                        {"blaze_rod", "blaze_rod"},
                                                                        {"turtle_helmet", "turtle_helmet"}}) {
            all.push_back(item(name, texture));
        }
        for (const Item& potion :
             {splash(21, "Healing", "heal"), splash(22, "Healing II", "heal"),
              splash(28, "Regeneration", "regeneration"), splash(30, "Regeneration II", "regeneration"),
              splash(14, "Swiftness", "moveSpeed"), splash(16, "Swiftness II", "moveSpeed"),
              splash(12, "Fire Resistance", "fireResistance"), splash(31, "Strength", "damageBoost"),
              splash(33, "Strength II", "damageBoost"), splash(9, "Leaping", "jump"),
              splash(7, "Invisibility", "invisibility"), splash(25, "Poison", "poison"), splash(23, "Harming", "harm"),
              splash(34, "Weakness", "weakness"), splash(17, "Slowness", "moveSlowdown")}) {
            all.push_back(potion);
        }
        for (const char* colour : {"white", "orange", "magenta", "light_blue", "yellow", "lime", "pink", "gray",
                                   "light_gray", "cyan", "purple", "blue", "brown", "green", "red", "black"}) {
            all.push_back(block(std::string(colour) + "_wool"));
        }
        for (const char* name : {"stone", "cobblestone", "oak_planks", "spruce_planks", "birch_planks", "end_stone",
                                 "obsidian", "sandstone", "red_sandstone", "hardened_clay", "glass", "oak_log",
                                 "ladder", "web", "tnt", "dirt", "netherrack", "slime"}) {
            all.push_back(block(name));
        }
        return all;
    }();
    return list;
}

std::string icon_of(const Item& entry) {
    return entry.texture.empty() ? game_icons::resolve_block(entry.name, std::max(entry.aux, 0))
                                 : game_icons::resolve_path(entry.texture);
}

// a rule only knows its item name and aux; the catalog brings the picture
std::string icon_of(const Hotbar::Rule& rule) {
    if (rule.empty()) {
        return {};
    }
    for (const Item& entry : catalog()) {
        if (entry.name == rule.name && (rule.aux < 0 || entry.aux < 0 || entry.aux == rule.aux)) {
            return icon_of(entry);
        }
    }
    return game_icons::resolve_block(rule.name, std::max(rule.aux, 0));
}

std::string label_of(const Hotbar::Rule& rule) {
    for (const Item& entry : catalog()) {
        if (entry.name == rule.name && (rule.aux < 0 || entry.aux == rule.aux)) {
            return entry.label;
        }
    }
    return title_of(rule.name);
}

void draw_icon(ImDrawList* draw, const std::string& icon, ImVec2 center, float size) {
    if (!icon.empty()) {
        image_centered(draw, icon, center, size, size, IM_COL32_WHITE);
    }
}

std::vector<const Item*> shown_items() {
    std::vector<const Item*> shown;
    const std::string query = lower(picker.search.data());
    if (query.empty()) {
        for (const Item& entry : defaults()) {
            shown.push_back(&entry);
        }
        return shown;
    }
    for (const Item& entry : catalog()) {
        if (lower(entry.label).find(query) != std::string::npos || entry.name.find(query) != std::string::npos) {
            shown.push_back(&entry);
        }
    }
    return shown;
}

// one icon tile: dark square, lighter while hovered, outlined when it's the chosen one
bool tile(ImDrawList* draw, const char* id, ImVec2 min, const std::string& icon, bool selected,
          bool* right_clicked = nullptr) {
    const bool clicked = button(id, min, {u(kCell), u(kCell)}, right_clicked);
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 inner{min.x + u(1), min.y + u(1)};
    const ImVec2 inner_max{min.x + u(kCell - 1), min.y + u(kCell - 1)};
    draw->AddRectFilled(inner, inner_max, hovered ? theme::y : theme::m, u(2));
    if (selected) {
        draw->AddRect(inner, inner_max, theme::accent().start, u(2), 0, u(1));
    }
    draw_icon(draw, icon, {(inner.x + inner_max.x) * 0.5F, (inner.y + inner_max.y) * 0.5F}, 16.0F);
    return clicked;
}

}

float height(const Hotbar& hotbar) {
    return kAddHeight + kRowHeight * static_cast<float>(hotbar.layouts().size());
}

void render_rows(ImDrawList* draw, Hotbar& hotbar, ImVec2 min, float width) {
    ImGui::PushID(&hotbar);
    const ImVec2 add_min{min.x + u(5), min.y + u(2.5F)};
    const ImVec2 add_max{min.x + width - u(5), min.y + u(kAddHeight - 2.5F)};
    if (button("add", add_min, {add_max.x - add_min.x, add_max.y - add_min.y})) {
        hotbar.add_layout();
    }
    const bool add_hovered = ImGui::IsItemHovered();
    draw->AddRectFilled(add_min, add_max, add_hovered ? theme::y : theme::l);
    draw->AddRectFilled({add_min.x + u(0.5F), add_min.y + u(0.5F)}, {add_max.x - u(0.5F), add_max.y - u(0.5F)},
                        theme::i);
    image_centered(draw, "newadd", {(add_min.x + add_max.x) * 0.5F, (add_min.y + add_max.y) * 0.5F}, 6, 6, theme::A);

    float y = min.y + u(kAddHeight);
    for (std::size_t index = 0; index < hotbar.layouts().size(); ++index) {
        ImGui::PushID(static_cast<int>(index));
        const ImVec2 row_min{min.x + u(5), y + u(1)};
        const ImVec2 row_max{min.x + width - u(5), y + u(kRowHeight - 1)};
        const ImVec2 close_min{row_max.x - u(10), y};
        const bool on_close = ImGui::IsMouseHoveringRect(close_min, {row_max.x, y + u(kRowHeight)});
        const bool removed = button("remove", close_min, {u(10), u(kRowHeight)});
        const bool picked = !on_close && button("row", row_min, {close_min.x - row_min.x, row_max.y - row_min.y});
        const bool selected = hotbar.selected() == index;
        draw->AddRectFilled(row_min, row_max, selected ? theme::K : theme::m);
        float x = min.x + u(10);
        for (const Hotbar::Rule& rule : hotbar.layouts()[index]) {
            const ImVec2 slot_min{x, y + u(kRowHeight) * 0.5F - u(4.5F)};
            draw->AddRectFilled(slot_min, {slot_min.x + u(8.5F), slot_min.y + u(9)}, theme::r);
            draw_icon(draw, icon_of(rule), {slot_min.x + u(4.25F), slot_min.y + u(4.5F)}, 8.0F);
            x += u(kRowSlot);
        }
        image_centered(draw, "newclose", {close_min.x + u(5), y + u(kRowHeight) * 0.5F}, 9, 9,
                       on_close ? theme::A : theme::W);
        ImGui::PopID();
        if (removed) {
            if (picker.hotbar == &hotbar) {
                close();
            }
            hotbar.remove_layout(index);
            break;
        }
        // like the original: a click selects the layout, a click on the selected one opens the picker for it
        if (picked) {
            if (selected) {
                picker = {};
                picker.hotbar = &hotbar;
                picker.layout = index;
            }
            hotbar.select(index);
        }
        y += u(kRowHeight);
    }
    ImGui::PopID();
}

void render_picker() {
    if (picker.hotbar == nullptr || picker.layout >= picker.hotbar->layouts().size()) {
        picker = {};
        return;
    }
    Hotbar& hotbar = *picker.hotbar;
    const Hotbar::Layout& layout = hotbar.layouts()[picker.layout];
    const float width = u(kPickerWidth);
    const float height = u(kPickerHeader + kSearchHeight + kListHeight + kSelectorHeight);
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const ImVec2 min{std::round((display.x - width) * 0.5F), std::round((display.y - height) * 0.5F)};
    const ImVec2 max{min.x + width, min.y + height};
    ImGui::SetNextWindowPos(min);
    ImGui::SetNextWindowSize({width, height});
    ImGui::Begin("##hotbar_picker", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    ImDrawList* draw = ImGui::GetWindowDrawList();
    frame_body(draw, min, max, theme::i, u(3));
    draw->AddRect(min, max, theme::l, u(3), 0, u(0.75F));

    // header
    text_mid(draw, Font::regular, 0.9F, min.x + u(8), min.y + u(kPickerHeader) * 0.5F, theme::A, "AutoHotbar");
    const ImVec2 close_at{max.x - u(15), min.y + u(3)};
    bool done = button("close", close_at, {u(12), u(14)});
    image_centered(draw, "newclose", {close_at.x + u(6), min.y + u(kPickerHeader) * 0.5F}, 11, 11,
                   ImGui::IsItemHovered() ? theme::A : theme::W);
    draw->AddRectFilled({min.x, min.y + u(kPickerHeader)}, {max.x, min.y + u(kPickerHeader + 0.5F)}, theme::l);
    const float body = min.y + u(kPickerHeader);

    // the selected slot, big
    const float preview = u(55);
    const ImVec2 preview_min{min.x + (u(kPreviewWidth) - preview) * 0.5F, body + u(15)};
    draw->AddRectFilled({preview_min.x - u(0.5F), preview_min.y - u(0.5F)},
                        {preview_min.x + preview + u(0.5F), preview_min.y + preview + u(0.5F)}, theme::l);
    draw->AddRectFilled(preview_min, {preview_min.x + preview, preview_min.y + preview}, theme::r);
    const Hotbar::Rule& current = layout[static_cast<std::size_t>(picker.slot)];
    draw_icon(draw, icon_of(current), {preview_min.x + preview * 0.5F, preview_min.y + preview * 0.5F}, 32.0F);
    const std::string slot_label = "SLOT " + std::to_string(picker.slot + 1);
    text_mid(draw, Font::regular, 0.8F, preview_min.x + (preview - text_width(Font::regular, 0.8F, slot_label)) * 0.5F,
             preview_min.y + preview + u(8), theme::Z, slot_label);
    if (!current.empty()) {
        const std::string name = label_of(current);
        draw->PushClipRect({min.x, body}, {min.x + u(kPreviewWidth), max.y}, true);
        text_mid(draw, Font::regular, 0.7F, preview_min.x + (preview - text_width(Font::regular, 0.7F, name)) * 0.5F,
                 preview_min.y + preview + u(17), theme::h, name);
        draw->PopClipRect();
    }

    // search and save
    const float right = min.x + u(kPreviewWidth);
    const ImVec2 field{right, body + u(12.5F)};
    const float field_w = u(kCell * 6 + 5);
    const float field_h = u(15);
    draw->AddRect(field, {field.x + field_w, field.y + field_h},
                  ImGui::IsMouseHoveringRect(field, {field.x + field_w, field.y + field_h}) ? theme::y : theme::l, u(4),
                  0, u(0.75F));
    ImGui::PushFont(font(Font::regular), font_size(0.8F));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, theme::Z);
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, theme::h);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {u(4), (field_h - font_size(0.8F)) * 0.5F});
    ImGui::SetCursorScreenPos(field);
    ImGui::SetNextItemWidth(field_w);
    if (ImGui::InputTextWithHint("##search", "Search Item Name", picker.search.data(), picker.search.size())) {
        picker.scroll = 0.0F;
    }
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(3);
    ImGui::PopFont();
    const ImVec2 save{field.x + field_w + u(5), body + u(15)};
    const ImVec2 save_size{u(kCell * 2), u(15)};
    if (button("save", save, save_size)) {
        done = true;
    }
    draw->AddRectFilled(save, {save.x + save_size.x, save.y + save_size.y},
                        ImGui::IsItemHovered() ? theme::y : theme::m, u(3));
    text_mid(draw, Font::regular, 0.8F, save.x + (save_size.x - text_width(Font::regular, 0.8F, "Save & Exit")) * 0.5F,
             save.y + save_size.y * 0.5F, theme::A, "Save & Exit");

    // the item grid, nine to a row, scrolled with the wheel
    const std::vector<const Item*> items = shown_items();
    const ImVec2 list_min{right, body + u(kSearchHeight)};
    const ImVec2 list_max{right + u(kCell * kColumns), list_min.y + u(kListHeight)};
    const int rows = (static_cast<int>(items.size()) + kColumns - 1) / kColumns;
    const float overflow = std::max(0.0F, rows * u(kCell) - u(kListHeight));
    if (ImGui::IsMouseHoveringRect(list_min, list_max)) {
        picker.scroll = std::clamp(picker.scroll - ImGui::GetIO().MouseWheel * u(kCell), 0.0F, overflow);
    }
    draw->PushClipRect(list_min, list_max, true);
    for (std::size_t index = 0; index < items.size(); ++index) {
        const ImVec2 cell{list_min.x + u(kCell) * static_cast<float>(index % kColumns),
                          list_min.y + u(kCell) * static_cast<float>(index / kColumns) - picker.scroll};
        if (cell.y + u(kCell) < list_min.y || cell.y > list_max.y) {
            continue;
        }
        ImGui::PushID(static_cast<int>(index));
        const bool chosen = !current.empty() && current.name == items[index]->name && current.aux == items[index]->aux;
        const bool inside = ImGui::IsMouseHoveringRect(list_min, list_max);
        if (tile(draw, "item", cell, icon_of(*items[index]), chosen) && inside) {
            hotbar.set_rule(picker.layout, static_cast<std::size_t>(picker.slot),
                            {items[index]->name, items[index]->aux});
        }
        if (ImGui::IsItemHovered() && inside) {
            tooltip(items[index]->label);
        }
        ImGui::PopID();
    }
    draw->PopClipRect();

    // the nine slots: left click picks the slot to fill, right click empties it
    const float selector_y = list_max.y + u(10);
    for (int slot = 0; slot < kColumns; ++slot) {
        ImGui::PushID(1000 + slot);
        bool cleared = false;
        const ImVec2 cell{right + u(kCell) * static_cast<float>(slot), selector_y};
        if (tile(draw, "slot", cell, icon_of(layout[static_cast<std::size_t>(slot)]), picker.slot == slot, &cleared)) {
            picker.slot = slot;
        }
        if (cleared) {
            hotbar.set_rule(picker.layout, static_cast<std::size_t>(slot), {});
        }
        ImGui::PopID();
    }
    ImGui::End();
    if (done) {
        close();
    }
}

void close() {
    picker = {};
}

}
