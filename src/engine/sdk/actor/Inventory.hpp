#pragma once

#include "engine/sdk/NativeRef.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bigtittes::engine::sdk::actor {

inline constexpr int kHotbarSlots = 9;

struct HeldItem {
    std::string name;
    int count = 0;
    std::int16_t aux = 0;
    bool block = false;
    std::string icon_atlas;
    std::string icon_key;
    int icon_frame = 0;
    int damage = 0;
    int max_damage = 0;
};

[[nodiscard]] int selected_slot(Actor player);
void select_slot(Actor player, int slot);
// writes the selected slot without the game's select, so no equip animation and no hotbar sync; whatever runs before
// the slot is put back acts with that item. returns the slot it replaced, -1 when it couldn't. game thread only
int quiet_select(Actor player, int slot);
// drops one of the selected hotbar item through the game's own drop key path; game thread only
void drop_selected();
[[nodiscard]] bool read_stack(std::uintptr_t stack, HeldItem& out, std::string* identifier = nullptr);
[[nodiscard]] bool inventory_item(Actor player, int slot, HeldItem& out);
// bedrock enchantment ids and levels on a stack, in the order the item lists them
[[nodiscard]] std::vector<std::pair<int, int>> stack_enchants(std::uintptr_t stack);
// the stack's custom name, empty when it was never renamed
[[nodiscard]] std::string stack_custom_name(std::uintptr_t stack);
// level of a bedrock enchantment id on an inventory slot's stack, 0 when it isn't there
[[nodiscard]] int enchant_level(Actor player, int slot, int id);
// the slot's stack carries this key in its user data ("chargedItem" on a loaded crossbow)
[[nodiscard]] bool slot_has_tag(Actor player, int slot, std::string_view key);
// how fast the player breaks the block holding the hotbar slot's item; game thread only
[[nodiscard]] float destroy_speed(Actor player, std::uintptr_t block, int slot);
[[nodiscard]] bool hotbar_item(Actor player, int slot, HeldItem& out);
// an axe in a hotbar slot other than the selected one, -1 when there's none
[[nodiscard]] int other_axe_slot(Actor player);
[[nodiscard]] bool held_item(Actor player, HeldItem& out);
[[nodiscard]] bool armor_item(Actor player, int slot, HeldItem& out);
[[nodiscard]] bool held_matches(Actor player, std::string_view list);
[[nodiscard]] bool item_matches(const HeldItem& item, int slot, std::string_view list);
// 0 helmet, 1 chestplate, 2 leggings, 3 boots; -1 when the item isn't armour
[[nodiscard]] int armor_piece(std::string_view name);
// vanilla defense points plus toughness, enchantments aren't read
[[nodiscard]] double armor_score(std::string_view name);
[[nodiscard]] double armor_defense(std::string_view name);
[[nodiscard]] double armor_toughness(std::string_view name);

}
