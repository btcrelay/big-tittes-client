#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Local.hpp"

#include <array>

#include "engine/memory/Access.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/abi/Map.hpp"
#include "engine/abi/String.hpp"
#include "engine/abi/Call.hpp"
#include "engine/sdk/Layout.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string_view>

namespace bigtittes::engine::sdk::actor {
namespace {

constexpr std::uintptr_t kPlayerInventory = layout::Inventory::PlayerInventory;
constexpr std::uintptr_t kSelectedSlot = layout::Inventory::SelectedSlot;
constexpr std::uintptr_t kInventoryContainer = layout::Inventory::InventoryContainer;
constexpr std::uintptr_t kGetItemSlot = layout::Inventory::GetItemSlot;
constexpr std::uintptr_t kStackItem = layout::Inventory::StackItem;
constexpr std::uintptr_t kStackBlock = layout::Inventory::StackBlock;
constexpr std::uintptr_t kStackAux = layout::Inventory::StackAux;
constexpr std::uintptr_t kStackCount = layout::Inventory::StackCount;
constexpr std::uintptr_t kItemName = layout::Inventory::ItemName;
constexpr std::uintptr_t kItemIconAtlas = layout::Inventory::ItemIconAtlas;
constexpr std::uintptr_t kItemIconFrame = layout::Inventory::ItemIconFrame;
constexpr std::uintptr_t kItemIconKey = layout::Inventory::ItemIconKey;
constexpr std::uintptr_t kItemIconKeyOverride = layout::Inventory::ItemIconKeyOverride;
constexpr std::uintptr_t kItemMaxDamage = layout::Inventory::ItemMaxDamage;
constexpr std::uintptr_t kStackUserData = layout::Inventory::StackUserData;
constexpr std::uintptr_t kTagMap = layout::Inventory::TagMap;
constexpr std::uintptr_t kIntTagValue = layout::Inventory::IntTagValue;
constexpr std::uintptr_t kStringTagValue = layout::Inventory::StringTagValue;
constexpr std::uintptr_t kListTagItems = layout::Inventory::ListTagItems;
constexpr std::size_t kMaxEnchants = 64;
constexpr std::uint32_t kEquipment = entity::type_hash("ActorEquipmentComponent");
constexpr std::size_t kEquipmentSize = layout::Inventory::EquipmentSize;
constexpr std::uintptr_t kEquipmentArmor = layout::Inventory::EquipmentArmor;
constexpr int kArmorSlots = 4;
constexpr std::size_t kMaxName = 128;
constexpr int kInventorySlots = 36;
constexpr std::uintptr_t kSyncSelectedSlot = layout::Inventory::SyncSelectedSlot;

template <typename T>
bool read(std::uintptr_t address, T& value) {
    return entity::read_bytes(address, &value, sizeof(value));
}

bool read_string(std::uintptr_t address, std::string& out) {
    out = abi::read_string(address, kMaxName);
    return !out.empty();
}

std::string item_name(std::uintptr_t item) {
    const auto address = item + kItemName;
#if defined(BIGTITTES_ITEM_NAME_HAS_VIEW)
    std::uint8_t kind = 0;
    if (!read(item + layout::Inventory::ItemNameKind, kind))
        return {};
    if (kind == 1) {
        std::uintptr_t data = 0;
        std::size_t length = 0;
        if (!read(address, data) || data == 0 || !read(address + sizeof(data), length) || length > kMaxName)
            return {};
        std::string name(length, '\0');
        return length != 0 && entity::read_bytes(data, name.data(), length) ? name : std::string{};
    }
    if (kind != 0)
        return {};
#endif
    return abi::read_string(address, kMaxName);
}

int stack_damage(std::uintptr_t stack) {
    std::uintptr_t tag = 0;
    std::int32_t damage = 0;
    if (!read(stack + kStackUserData, tag) || tag == 0) {
        return 0;
    }
    const std::uintptr_t value = abi::map_find(tag + kTagMap, "Damage");
    return value != 0 && read(value + kIntTagValue, damage) ? damage : 0;
}

std::string bare_name(std::string_view name) {
    if (const auto colon = name.rfind(':'); colon != std::string_view::npos) {
        name = name.substr(colon + 1);
    }
    for (const std::string_view prefix : {"item.", "tile."}) {
        if (name.starts_with(prefix)) {
            name.remove_prefix(prefix.size());
        }
    }
    if (const auto dot = name.find('.'); dot != std::string_view::npos) {
        name = name.substr(0, dot);
    }
    return std::string(name);
}

std::uintptr_t stack_at(Actor player, int slot) {
    if (!player || slot < 0 || slot >= kInventorySlots) {
        return 0;
    }
    std::uintptr_t get_item = 0;
    std::uintptr_t inventory = 0;
    std::uintptr_t container = 0;
    std::uintptr_t table = 0;
    if (!read(player.address() + kPlayerInventory, inventory) || inventory == 0 ||
        !read(inventory + kInventoryContainer, container) || container == 0 || !read(container, table) ||
        !read(table + kGetItemSlot, get_item) || get_item == 0) {
        return 0;
    }
    using GetItem = std::uintptr_t(BIGTITTES_GAME_CALL*)(std::uintptr_t, int);
    return reinterpret_cast<GetItem>(get_item)(container, slot);
}

}

int selected_slot(Actor player) {
    std::uintptr_t inventory = 0;
    std::uint32_t slot = 0;
    if (!player || !read(player.address() + kPlayerInventory, inventory) || inventory == 0 ||
        !read(inventory + kSelectedSlot, slot) || slot >= kHotbarSlots) {
        return 0;
    }
    return static_cast<int>(slot);
}

bool read_stack(std::uintptr_t stack, HeldItem& out, std::string* identifier) {
    out = {};
    if (identifier)
        identifier->clear();
    std::uintptr_t weak = 0;
    std::uintptr_t item = 0;
    std::uint8_t count = 0;
    std::uintptr_t block = 0;
    if (stack == 0) {
        return false;
    }
    if (!read(stack + kStackCount, count) || count == 0 || !read(stack + kStackItem, weak) || weak == 0 ||
        !read(weak, item) || item == 0) {
        return true;
    }
    read(stack + kStackBlock, block);
    read(stack + kStackAux, out.aux);
    read_string(item + kItemIconAtlas, out.icon_atlas);
    if (kItemIconKeyOverride == 0 || !read_string(item + kItemIconKeyOverride, out.icon_key)) {
        read_string(item + kItemIconKey, out.icon_key);
    }
    read(item + kItemIconFrame, out.icon_frame);
    std::int16_t max_damage = 0;
    read(item + kItemMaxDamage, max_damage);
    out.max_damage = max_damage;
    out.damage = max_damage > 0 ? stack_damage(stack) : 0;
    auto name = item_name(item);
    out.name = bare_name(name);
    if (identifier)
        *identifier = std::move(name);
    out.count = count;
    out.block = block != 0;
    return true;
}

bool inventory_item(Actor player, int slot, HeldItem& out) {
    return read_stack(stack_at(player, slot), out);
}

// the stack's "ench" list in order: one compound per enchantment holding short "id" and short "lvl"
std::vector<std::pair<int, int>> stack_enchants(std::uintptr_t stack) {
    std::vector<std::pair<int, int>> out;
    std::uintptr_t tag = 0;
    if (stack == 0 || !read(stack + kStackUserData, tag) || tag == 0) {
        return out;
    }
    const std::uintptr_t list = abi::map_find(tag + kTagMap, "ench");
    std::uintptr_t begin = 0;
    std::uintptr_t end = 0;
    if (list == 0 || !read(list + kListTagItems, begin) || !read(list + kListTagItems + sizeof(std::uintptr_t), end) ||
        end < begin || (end - begin) / sizeof(std::uintptr_t) > kMaxEnchants) {
        return out;
    }
    for (std::uintptr_t entry = begin; entry < end; entry += sizeof(std::uintptr_t)) {
        std::uintptr_t compound = 0;
        std::int16_t id = 0;
        std::int16_t level = 0;
        if (!read(entry, compound) || compound == 0) {
            continue;
        }
        const std::uintptr_t id_tag = abi::map_find(compound + kTagMap, "id");
        const std::uintptr_t level_tag = abi::map_find(compound + kTagMap, "lvl");
        if (id_tag != 0 && level_tag != 0 && read(id_tag + kIntTagValue, id) && read(level_tag + kIntTagValue, level)) {
            out.emplace_back(id, level);
        }
    }
    return out;
}

// the name an anvil gave the stack: its "display" compound's "Name" string
std::string stack_custom_name(std::uintptr_t stack) {
    std::uintptr_t tag = 0;
    if (stack == 0 || !read(stack + kStackUserData, tag) || tag == 0) {
        return {};
    }
    const std::uintptr_t display = abi::map_find(tag + kTagMap, "display");
    const std::uintptr_t name = display == 0 ? 0 : abi::map_find(display + kTagMap, "Name");
    return name == 0 ? std::string() : abi::read_string(name + kStringTagValue, kMaxName);
}

bool slot_has_tag(Actor player, int slot, std::string_view key) {
    const std::uintptr_t stack = stack_at(player, slot);
    std::uintptr_t tag = 0;
    return stack != 0 && read(stack + kStackUserData, tag) && tag != 0 && abi::map_find(tag + kTagMap, key) != 0;
}

int enchant_level(Actor player, int slot, int id) {
    for (const auto& [enchant, level] : stack_enchants(stack_at(player, slot))) {
        if (enchant == id) {
            return level;
        }
    }
    return 0;
}

// Player::getDestroySpeed reads the selected slot, so the slot is swapped in for the call and put back
float destroy_speed(Actor player, std::uintptr_t block, int slot) {
    auto* function = memory::resolve<void>(offsets::Player::GetDestroySpeed);
    std::uintptr_t inventory = 0;
    std::int32_t selected = 0;
    if (function == nullptr || block == 0 || !read(player.address() + kPlayerInventory, inventory) || inventory == 0 ||
        !read(inventory + kSelectedSlot, selected)) {
        return 0.0F;
    }
    const std::int32_t wanted = slot;
    entity::write_bytes(inventory + kSelectedSlot, &wanted, sizeof(wanted));
    const float speed =
        reinterpret_cast<float(BIGTITTES_GAME_CALL*)(std::uintptr_t, std::uintptr_t)>(function)(player.address(), block);
    entity::write_bytes(inventory + kSelectedSlot, &selected, sizeof(selected));
    return std::isfinite(speed) ? speed : 0.0F;
}

int quiet_select(Actor player, int slot) {
    std::uintptr_t inventory = 0;
    std::int32_t selected = 0;
    if (slot < 0 || slot >= kHotbarSlots || !read(player.address() + kPlayerInventory, inventory) || inventory == 0 ||
        !read(inventory + kSelectedSlot, selected)) {
        return -1;
    }
    const std::int32_t wanted = slot;
    entity::write_bytes(inventory + kSelectedSlot, &wanted, sizeof(wanted));
    return selected;
}

bool hotbar_item(Actor player, int slot, HeldItem& out) {
    out = {};
    return slot >= 0 && slot < kHotbarSlots && inventory_item(player, slot, out);
}

bool armor_item(Actor player, int slot, HeldItem& out) {
    out = {};
    const std::uintptr_t equipment = !player ? 0 : entity::find_component(player, kEquipment, kEquipmentSize);
    std::uintptr_t container = 0;
    std::uintptr_t table = 0;
    std::uintptr_t get_item = 0;
    if (equipment == 0 || slot < 0 || slot >= kArmorSlots || !read(equipment + kEquipmentArmor, container) ||
        container == 0 || !read(container, table) || !read(table + kGetItemSlot, get_item) || get_item == 0) {
        return false;
    }
    using GetItem = std::uintptr_t(BIGTITTES_GAME_CALL*)(std::uintptr_t, int);
    return read_stack(reinterpret_cast<GetItem>(get_item)(container, slot), out);
}

bool held_item(Actor player, HeldItem& out) {
    return hotbar_item(player, selected_slot(player), out);
}

bool held_matches(Actor player, std::string_view list) {
    HeldItem held;
    (void)held_item(player, held);
    return item_matches(held, selected_slot(player) + 1, list);
}

bool item_matches(const HeldItem& held, int slot, std::string_view list) {
    static constexpr std::string_view kFood[]{"apple",         "golden_apple",   "enchanted_golden_apple",
                                              "bread",         "carrot",         "golden_carrot",
                                              "potato",        "baked_potato",   "beef",
                                              "cooked_beef",   "porkchop",       "cooked_porkchop",
                                              "chicken",       "cooked_chicken", "mutton",
                                              "cooked_mutton", "rabbit",         "cooked_rabbit",
                                              "cod",           "cooked_cod",     "salmon",
                                              "cooked_salmon", "melon_slice",    "cookie",
                                              "pumpkin_pie",   "beetroot",       "beetroot_soup",
                                              "mushroom_stew", "rabbit_stew",    "suspicious_stew",
                                              "sweet_berries", "glow_berries",   "honey_bottle",
                                              "dried_kelp",    "chorus_fruit",   "tropical_fish",
                                              "pufferfish"};
    std::size_t start = 0;
    while (start <= list.size()) {
        const std::size_t end = std::min(list.find(',', start), list.size());
        std::string entry;
        for (const char c : list.substr(start, end - start)) {
            entry.push_back(c == ' ' ? '_' : static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
        start = end + 1;
        while (!entry.empty() && entry.front() == '_') {
            entry.erase(entry.begin());
        }
        while (!entry.empty() && entry.back() == '_') {
            entry.pop_back();
        }
        if (entry.empty()) {
            continue;
        }
        const std::string_view name = held.name;
        const bool empty = held.count == 0 || name.empty();
        if ((entry == "hand" || entry == "air") && empty) {
            return true;
        }
        if (entry.starts_with("slot") && entry.size() > 4 && std::atoi(entry.c_str() + 4) == slot) {
            return true;
        }
        if (empty) {
            continue;
        }
        if ((entry == "swords" && name.ends_with("_sword")) || (entry == "axes" && name.ends_with("_axe")) ||
            (entry == "pickaxes" && name.ends_with("_pickaxe")) || (entry == "shovels" && name.ends_with("_shovel")) ||
            (entry == "hoes" && name.ends_with("_hoe")) || (entry == "blocks" && held.block) ||
            (entry == "potions" && name.find("potion") != std::string_view::npos) || entry == name) {
            return true;
        }
        if (entry == "food") {
            for (const auto food : kFood) {
                if (name == food) {
                    return true;
                }
            }
        }
    }
    return false;
}

void drop_selected() {
    auto* drop = memory::resolve<void BIGTITTES_GAME_CALL(std::uintptr_t)>(offsets::ClientInstance::DropSelectedItem);
    if (const auto client = local_client(); drop != nullptr && client) {
        drop(client.address());
    }
}

void select_slot(Actor actor, int slot) {
    using SelectSlot = void(BIGTITTES_GAME_CALL*)(std::uintptr_t, int, int);
    using Sync = void(BIGTITTES_GAME_CALL*)(std::uintptr_t, int);
    auto* function = memory::resolve<void>(offsets::PlayerInventory::SelectSlot);
    std::uintptr_t inventory = 0;
    std::uintptr_t table = 0;
    std::uintptr_t sync = 0;
    if (function == nullptr || slot < 0 || slot >= kHotbarSlots || selected_slot(actor) == slot ||
        !entity::read_bytes(actor.address() + kPlayerInventory, &inventory, sizeof(inventory)) || inventory == 0) {
        return;
    }
    // the hotbar sync is a ClientInstance virtual, like the vanilla scroll handler calls it; on the player's table that
    // slot is something else. a 0 slot means selectSlot already syncs on this target
    const auto client = local_client();
    if (kSyncSelectedSlot != 0 && client &&
        (!entity::read_bytes(client.address(), &table, sizeof(table)) || table == 0 ||
         !entity::read_bytes(table + kSyncSelectedSlot, &sync, sizeof(sync)) || !memory::in_image(sync))) {
        return;
    }
    reinterpret_cast<SelectSlot>(function)(inventory, slot, 0);
    if (sync != 0) {
        reinterpret_cast<Sync>(sync)(client.address(), 0);
    }
}

int armor_piece(std::string_view name) {
    static constexpr std::array<std::array<std::string_view, 2>, kArmorSlots> kPieces{
        {{"cap", "helmet"}, {"tunic", "chestplate"}, {"pants", "leggings"}, {"boots", "boots"}}};
    for (int piece = 0; piece < kArmorSlots; ++piece) {
        for (const std::string_view part : kPieces[piece]) {
            if (name.find(part) != std::string_view::npos) {
                return piece;
            }
        }
    }
    return -1;
}

namespace {

struct ArmorMaterial {
    std::string_view prefix;
    std::array<int, kArmorSlots> defense;
    double toughness;
};

constexpr ArmorMaterial kArmorMaterials[]{
    {"leather_", {1, 3, 2, 1}, 0.0},   {"golden_", {2, 5, 3, 1}, 0.0}, {"chainmail_", {2, 5, 4, 1}, 0.0},
    {"iron_", {2, 6, 5, 2}, 0.0},      {"turtle_", {2, 0, 0, 0}, 0.0}, {"diamond_", {3, 8, 6, 3}, 2.0},
    {"netherite_", {3, 8, 6, 3}, 3.0},
};

const ArmorMaterial* armor_material(std::string_view name) {
    for (const ArmorMaterial& material : kArmorMaterials) {
        if (name.starts_with(material.prefix)) {
            return &material;
        }
    }
    return nullptr;
}

}

double armor_defense(std::string_view name) {
    const int piece = armor_piece(name);
    const ArmorMaterial* material = armor_material(name);
    return piece < 0 || material == nullptr ? 0.0 : material->defense[piece];
}

double armor_toughness(std::string_view name) {
    const ArmorMaterial* material = armor_piece(name) < 0 ? nullptr : armor_material(name);
    return material == nullptr ? 0.0 : material->toughness;
}

int other_axe_slot(Actor player) {
    const int selected = selected_slot(player);
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        HeldItem item;
        if (slot != selected && hotbar_item(player, slot, item) && item.name.ends_with("_axe")) {
            return slot;
        }
    }
    return -1;
}

double armor_score(std::string_view name) {
    return armor_defense(name) + armor_toughness(name);
}

}
