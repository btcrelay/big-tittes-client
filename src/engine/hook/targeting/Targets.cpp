#include "engine/hook/targeting/Targets.hpp"
#include "engine/hook/targeting/Kind.hpp"

#include "modules/Manager.hpp"
#include "client/friends/Friends.hpp"
#include "modules/misc/antiBot/AntiBot.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/actor/Flags.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"
#include "engine/abi/String.hpp"
#include "engine/abi/Call.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <vector>
#include <optional>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

namespace bigtittes::engine::hook::targeting {
namespace {

constexpr std::uint32_t kMobBody = sdk::entity::type_hash("MobBodyRotationComponent");
constexpr std::uint32_t kPlayer = sdk::entity::type_hash("PlayerComponent");
using namespace sdk::entity::component;
constexpr std::uint32_t kIsDead = sdk::entity::type_hash("IsDeadFlagComponent");
constexpr std::uint32_t kEquipment = sdk::entity::type_hash("ActorEquipmentComponent");
constexpr std::size_t kEquipmentSize = 16;
constexpr std::uintptr_t kHandContainer = 0;
constexpr std::uintptr_t kArmorContainer = 8;
constexpr std::uintptr_t kGetItemSlot = layout::Inventory::GetItemSlot;
constexpr std::uintptr_t kItemStackItem = 8;
constexpr std::uintptr_t kItemStackCount = 34;
constexpr int kArmorSlots = 4;
constexpr std::uintptr_t kItemStackUserData = 0x10;
constexpr std::uintptr_t kCompoundMap = 0x8;
constexpr std::uintptr_t kNodeLeft = 0x0;
constexpr std::uintptr_t kNodeParent = 0x8;
constexpr std::uintptr_t kNodeRight = 0x10;
constexpr std::uintptr_t kNodeIsNil = 0x19;
constexpr std::uintptr_t kNodeKey = 0x20;
constexpr std::uintptr_t kNodeIntValue = 0x48;
constexpr std::size_t kMaxTags = 64;

constexpr std::size_t kMaxIdentifier = 160;
constexpr float kEyeHeight = sdk::actor::kEyeHeight;
constexpr float kHalfWidth = 0.3F;
constexpr float kHeight = 1.8F;
constexpr float kSightStep = 0.25F;

template <typename T>
bool read(std::uintptr_t address, T& value) {
    return sdk::entity::read_bytes(address, &value, sizeof(value));
}

bool read_string(std::uintptr_t address, std::string& out) {
    out = abi::read_string(address, kMaxIdentifier);
    return !out.empty();
}

std::uintptr_t armor_container(std::uintptr_t equipment, std::uintptr_t& get_item) {
    std::uintptr_t container = 0;
    std::uintptr_t table = 0;
    if (equipment == 0 || !read(equipment + kArmorContainer, container) || container == 0 || !read(container, table) ||
        !read(table + kGetItemSlot, get_item) || get_item == 0) {
        return 0;
    }
    return container;
}

std::optional<std::uint32_t> custom_color(std::uintptr_t stack) {
    std::uintptr_t tag = 0;
    std::uintptr_t head = 0;
    std::uint64_t size = 0;
    std::uintptr_t root = 0;
    if (!read(stack + kItemStackUserData, tag) || tag == 0 || !read(tag + kCompoundMap, head) || head == 0 ||
        !read(tag + kCompoundMap + 8, size) || size == 0 || size > kMaxTags || !read(head + kNodeParent, root)) {
        return std::nullopt;
    }
    std::uintptr_t pending[kMaxTags]{};
    std::size_t count = 0;
    pending[count++] = root;
    for (std::size_t visited = 0; count > 0 && visited < kMaxTags * 2; ++visited) {
        const std::uintptr_t node = pending[--count];
        std::uint8_t is_nil = 1;
        if (node == 0 || node == head || !read(node + kNodeIsNil, is_nil) || is_nil != 0) {
            continue;
        }
        std::string key;
        if (read_string(node + kNodeKey, key) && key == "customColor") {
            std::uint32_t color = 0;
            if (read(node + kNodeIntValue, color)) {
                return color & 0x00FFFFFFU;
            }
            return std::nullopt;
        }
        std::uintptr_t left = 0;
        std::uintptr_t right = 0;
        if (read(node + kNodeLeft, left) && count < kMaxTags) {
            pending[count++] = left;
        }
        if (read(node + kNodeRight, right) && count < kMaxTags) {
            pending[count++] = right;
        }
    }
    return std::nullopt;
}

// ActorEquipmentComponent keeps the hand container before the armour one; slot 0 of the hand is the main hand
std::uintptr_t equipment_stack(std::uintptr_t local, std::uint32_t identifier, std::uintptr_t which, int slot) {
    std::uintptr_t container = 0;
    std::uintptr_t table = 0;
    std::uintptr_t get_item = 0;
    const std::uintptr_t equipment = sdk::entity::find_component(sdk::Actor::from_address(local), identifier, kEquipment, kEquipmentSize);
    if (equipment == 0 || !read(equipment + which, container) || container == 0 || !read(container, table) ||
        !read(table + kGetItemSlot, get_item) || get_item == 0) {
        return 0;
    }
    using GetItem = std::uintptr_t(BIGTITTES_GAME_CALL*)(std::uintptr_t, int);
    return reinterpret_cast<GetItem>(get_item)(container, slot);
}

bool naked(std::uintptr_t local, std::uint32_t identifier) {
    std::uintptr_t container = 0;
    std::uintptr_t table = 0;
    std::uintptr_t get_item = 0;
    const std::uintptr_t equipment = sdk::entity::find_component(sdk::Actor::from_address(local), identifier, kEquipment, kEquipmentSize);
    if (equipment == 0 || !read(equipment + kArmorContainer, container) || container == 0 || !read(container, table) ||
        !read(table + kGetItemSlot, get_item) || get_item == 0) {
        return false;
    }
    using GetItem = std::uintptr_t(BIGTITTES_GAME_CALL*)(std::uintptr_t, int);
    for (int slot = 0; slot < kArmorSlots; ++slot) {
        const std::uintptr_t stack = reinterpret_cast<GetItem>(get_item)(container, slot);
        std::uintptr_t item = 0;
        std::uint8_t count = 0;
        if (stack != 0 && read(stack + kItemStackItem, item) && item != 0 && read(stack + kItemStackCount, count) &&
            count > 0) {
            return false;
        }
    }
    return true;
}

bool solid(const sdk::world::BlockReader& reader, float x, float y, float z) {
    return sdk::world::solid_at(reader, static_cast<int>(std::floor(x)), static_cast<int>(std::floor(y)),
                                static_cast<int>(std::floor(z)));
}

bool can_see(std::uintptr_t local, const float* eye, const Target& target) {
    const float aim[3]{(target.low[0] + target.high[0]) * 0.5F, (target.low[1] + target.high[1]) * 0.5F,
                       (target.low[2] + target.high[2]) * 0.5F};
    const float delta[3]{aim[0] - eye[0], aim[1] - eye[1], aim[2] - eye[2]};
    const float length = std::sqrt(delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2]);
    const sdk::world::BlockReader reader(sdk::LocalPlayer::from_address(local));
    for (float travelled = kSightStep; travelled < length; travelled += kSightStep) {
        const float t = travelled / length;
        if (solid(reader, eye[0] + delta[0] * t, eye[1] + delta[1] * t, eye[2] + delta[2] * t)) {
            return false;
        }
    }
    return true;
}

}

std::optional<std::uint32_t> armor_color(std::uintptr_t local, std::uint32_t identifier, bool self);

namespace {

// your own armour colour and name tag are the same for every target checked in one pass, and the armour walks NBT;
// each is read at most once a tick per thread, and only when a check actually needs it
struct Own {
    std::uintptr_t local = 0;
    std::chrono::steady_clock::time_point taken{};
    bool has_armor = false;
    std::optional<std::uint32_t> armor;
    bool has_tag = false;
    std::string tag;
};

Own& own_state(std::uintptr_t local) {
    constexpr auto kLifetime = std::chrono::milliseconds(50);
    thread_local Own cached;
    const auto now = std::chrono::steady_clock::now();
    if (cached.local != local || now - cached.taken >= kLifetime) {
        cached = Own{};
        cached.local = local;
        cached.taken = now;
    }
    return cached;
}

const std::optional<std::uint32_t>& own_armor(std::uintptr_t local) {
    Own& own = own_state(local);
    if (!own.has_armor) {
        own.armor = armor_color(local, 0, true);
        own.has_armor = true;
    }
    return own.armor;
}

const std::string& own_tag(std::uintptr_t local) {
    Own& own = own_state(local);
    if (!own.has_tag) {
        own.tag = sdk::actor::name_tag(sdk::Actor::from_address(local));
        own.has_tag = true;
    }
    return own.tag;
}

bool teammate(std::uintptr_t local, const Target& target) {
    auto* anti_bot = client::feature::Manager::instance().find<client::feature::impl::misc::AntiBot>();
    if (anti_bot == nullptr || !anti_bot->is_enabled()) {
        return false;
    }
    if (anti_bot->teams_by_armor()) {
        const auto& armor = own_armor(local);
        if (armor && armor_color(local, target.identifier, false) == armor) {
            return true;
        }
    }
    const std::string other = sdk::actor::name_tag(sdk::actor::actor_of(sdk::Actor::from_address(local), target.identifier));
    return anti_bot->is_teammate(own_tag(local), other);
}

bool bot(std::uintptr_t local, const Target& target, const float* eye) {
    const auto local_ref = sdk::Actor::from_address(local);
    auto* anti_bot = client::feature::Manager::instance().find<client::feature::impl::misc::AntiBot>();
    if (anti_bot == nullptr || !anti_bot->is_enabled()) {
        return false;
    }
    client::feature::impl::misc::AntiBot::Sample sample{target.identifier};
    float motion[3]{};
    const std::uintptr_t state = sdk::entity::find_component(local_ref, target.identifier, kStateVector, kStateVectorSize);
    if (state != 0 && sdk::entity::read_floats(state + kStateVectorDelta, motion, 3)) {
        sample.vertical_motion = motion[1];
    }
    sample.on_ground = sdk::entity::has_component(local_ref, target.identifier, kOnGround);
    const float feet = target.low[1] + 0.01F;
    const float below = feet - (sample.vertical_motion < 0.05F ? 0.45F : 0.9F);
    const sdk::world::BlockReader reader(sdk::LocalPlayer::from_address(local));
    sample.standing = !solid(reader, target.position[0], feet, target.position[2]) &&
        solid(reader, target.position[0], below, target.position[2]);
    sample.invisible = sdk::actor::has_flag(local_ref, target.identifier, sdk::actor::flag::invisible);
    sample.name_tag = sdk::actor::name_tag(sdk::actor::actor_of(local_ref, target.identifier));
    const float dx = target.position[0] - eye[0];
    const float dy = target.position[1] - eye[1];
    const float dz = target.position[2] - eye[2];
    sample.distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    return anti_bot->is_bot(sample);
}

}

double armor_value(std::uintptr_t local, std::uint32_t identifier) {
    double total = 0.0;
    for (int slot = 0; slot < kArmorSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (sdk::actor::read_stack(equipment_stack(local, identifier, kArmorContainer, slot), item) && item.count > 0) {
            total += sdk::actor::armor_score(item.name);
        }
    }
    return total;
}

std::uintptr_t hand_stack(std::uintptr_t local, std::uint32_t identifier, int slot) {
    return equipment_stack(local, identifier, kHandContainer, slot);
}

std::uintptr_t armor_stack(std::uintptr_t local, std::uint32_t identifier, int slot) {
    return equipment_stack(local, identifier, kArmorContainer, slot);
}

bool is_animal(std::uintptr_t local, std::uint32_t identifier) {
    return visual_kind(entity_type(local, identifier)) == Kind::passive;
}

bool is_mob(std::uintptr_t local, std::uint32_t identifier) {
    return visual_kind(entity_type(local, identifier)) == Kind::hostile;
}

std::vector<Entity> entities_of_type(std::uintptr_t local, std::string_view type) {
    const auto local_ref = sdk::Actor::from_address(local);
    std::vector<Entity> out;
    static constexpr std::uint32_t kActorOwner = sdk::entity::type_hash("ActorOwnerComponent");
    static constexpr std::size_t kMaxEntities = 512;
    std::array<sdk::entity::Found, kMaxEntities> found{};
    const std::size_t count = sdk::entity::each_with(local_ref, kActorOwner, kStateVector, kStateVectorSize, found);
    for (std::size_t index = 0; index < count; ++index) {
        float vector[9]{};
        if (!sdk::entity::read_floats(found[index].component, vector, 9) || !std::isfinite(vector[0]) ||
            entity_type(local, found[index].identifier) != type) {
            continue;
        }
        Entity entity;
        entity.identifier = found[index].identifier;
        for (int axis = 0; axis < 3; ++axis) {
            entity.position[axis] = vector[axis];
            entity.previous[axis] = vector[axis + 3];
            entity.motion[axis] = vector[axis + 6];
        }
        const std::uintptr_t actor = sdk::actor::actor_of(local_ref, entity.identifier).address();
        entity.on_ground = actor != 0 && sdk::entity::has_component(sdk::Actor::from_address(actor), kOnGround);
        out.push_back(entity);
    }
    return out;
}

std::string entity_type(std::uintptr_t local, std::uint32_t identifier) {
    std::string type;
    const std::uintptr_t actor = sdk::actor::actor_of(sdk::Actor::from_address(local), identifier).address();
    if (actor == 0 || !read_string(actor + layout::NameTag::ActorIdentifier, type)) {
        return {};
    }
    return std::string(bare_type(type));
}

bool vanilla_box(std::uintptr_t local, std::uint32_t identifier, float* low, float* high) {
    // {min xyz, max xyz, width, height}: hitboxes grows min/max around their centre, the size beside them stays true
    float shape[8]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(sdk::Actor::from_address(local), identifier, kShape, kShapeSize), shape, 8) ||
        !(shape[6] > 0.0F) || !(shape[7] > 0.0F)) {
        return false;
    }
    const float half[3]{shape[6] * 0.5F, shape[7] * 0.5F, shape[6] * 0.5F};
    for (int axis = 0; axis < 3; ++axis) {
        const float centre = (shape[axis] + shape[axis + 3]) * 0.5F;
        low[axis] = centre - half[axis];
        high[axis] = centre + half[axis];
    }
    return true;
}

bool visible(std::uintptr_t local, const float* eye, const Target& target) {
    return can_see(local, eye, target);
}

bool is_bot(std::uintptr_t local, const Target& target, const float* eye) {
    return bot(local, target, eye);
}

bool invisible_without_equipment(std::uintptr_t local, std::uint32_t identifier) {
    if (!sdk::actor::has_flag(sdk::Actor::from_address(local), identifier, sdk::actor::flag::invisible)) {
        return false;
    }
    sdk::actor::HeldItem item;
    if (sdk::actor::read_stack(equipment_stack(local, identifier, kHandContainer, 0), item) && item.count > 0) {
        return false;
    }
    for (int slot = 0; slot < kArmorSlots; ++slot) {
        if (sdk::actor::read_stack(equipment_stack(local, identifier, kArmorContainer, slot), item) && item.count > 0) {
            return false;
        }
    }
    return true;
}

double weapon_value(std::uintptr_t local, std::uint32_t identifier) {
    sdk::actor::HeldItem item;
    if (!sdk::actor::read_stack(equipment_stack(local, identifier, kHandContainer, 0), item) || item.count == 0) {
        return 0.0;
    }
    static constexpr std::pair<std::string_view, int> kTiers[]{{"wooden_", 0}, {"golden_", 0},  {"stone_", 1},
                                                               {"iron_", 2},   {"diamond_", 3}, {"netherite_", 4}};
    int tier = -1;
    for (const auto& [prefix, value] : kTiers) {
        if (item.name.starts_with(prefix)) {
            tier = value;
        }
    }
    if (tier < 0) {
        return 0.0;
    }
    // vanilla bedrock attack damage per tier
    static constexpr double kSword[]{4.0, 5.0, 6.0, 7.0, 8.0};
    static constexpr double kAxe[]{3.0, 4.0, 5.0, 6.0, 7.0};
    if (item.name.ends_with("_sword")) {
        return kSword[tier];
    }
    return item.name.ends_with("_axe") ? kAxe[tier] : 0.0;
}

namespace {

std::size_t scan_living(std::uintptr_t local, std::span<Target> out) {
    const auto local_ref = sdk::Actor::from_address(local);
    std::array<sdk::entity::Found, max_targets> found{};
    const std::size_t count = sdk::entity::each_with(local_ref, kMobBody, kStateVector, kStateVectorSize, found);
    std::size_t written = 0;
    for (std::size_t index = 0; index < count && written < out.size(); ++index) {
        const std::uint32_t identifier = found[index].identifier;
        if (sdk::entity::has_component(local_ref, identifier, kIsDead)) {
            continue;
        }
        Target target{identifier};
        if (!sdk::entity::read_floats(found[index].component, target.position, 3) ||
            !std::isfinite(target.position[0]) || !std::isfinite(target.position[1]) ||
            !std::isfinite(target.position[2])) {
            continue;
        }
        target.player = sdk::entity::has_component(local_ref, identifier, kPlayer);
        float box[6]{};
        const std::uintptr_t shape = sdk::entity::find_component(local_ref, identifier, kShape, kShapeSize);
        if (shape != 0 && sdk::entity::read_floats(shape, box, 6) && box[4] > box[1] && box[4] - box[1] < 8.0F &&
            std::abs(box[1] - target.position[1]) < 4.0F) {
            for (int axis = 0; axis < 3; ++axis) {
                target.low[axis] = box[axis];
                target.high[axis] = box[axis + 3];
            }
        } else {
            const float feet = target.player ? target.position[1] - kEyeHeight : target.position[1];
            target.low[0] = target.position[0] - kHalfWidth;
            target.low[1] = feet;
            target.low[2] = target.position[2] - kHalfWidth;
            target.high[0] = target.position[0] + kHalfWidth;
            target.high[1] = feet + kHeight;
            target.high[2] = target.position[2] + kHalfWidth;
        }
        out[written++] = target;
    }
    return written;
}

}

// most modules ask for this list from the same game-thread pass, so one scan is shared per thread for a few
// milliseconds. that's well under a game tick, so nobody gets positions from the tick before
std::size_t living(std::uintptr_t local, std::span<Target> out) {
    struct Snapshot {
        std::uintptr_t local = 0;
        std::chrono::steady_clock::time_point taken{};
        std::size_t count = 0;
        std::array<Target, max_targets> targets{};
    };
    constexpr auto kLifetime = std::chrono::milliseconds(4);
    thread_local Snapshot snapshot;
    const auto now = std::chrono::steady_clock::now();
    if (snapshot.local != local || now - snapshot.taken > kLifetime) {
        snapshot.count = scan_living(local, snapshot.targets);
        snapshot.local = local;
        snapshot.taken = now;
    }
    const std::size_t count = std::min(snapshot.count, out.size());
    std::copy_n(snapshot.targets.begin(), count, out.begin());
    return count;
}

namespace {

std::string_view verdict(std::uintptr_t local, const Target& target, const client::feature::TargetFilter& filter,
                         const float* eye) {
    if (filter.ignore_invisible() && sdk::actor::has_flag(sdk::Actor::from_address(local), target.identifier, sdk::actor::flag::invisible)) {
        return "ignored: invisible";
    }
    if (filter.ignore_behind_walls() && !can_see(local, eye, target)) {
        return "ignored: behind a wall";
    }
    if (target.player) {
        if (!filter.players()) {
            return "ignored: Players is off";
        }
        if (is_friend(local, target.identifier)) {
            return "ignored: friend";
        }
        if (filter.ignore_naked() && naked(local, target.identifier)) {
            return "ignored: naked";
        }
        if (teammate(local, target)) {
            return "ignored: teammate";
        }
        if (bot(local, target, eye)) {
            return client::feature::impl::misc::AntiBot::last_reason();
        }
        return "target";
    }
    const auto reason = rejection(classify(entity_type(local, target.identifier)), filter);
    return reason.empty() ? "target" : reason;
}

}

bool is_teammate(std::uintptr_t local, const Target& target) {
    return teammate(local, target);
}

bool is_friend(std::uintptr_t local, std::uint32_t identifier) {
    return client::friends::is_friend(sdk::actor::name_tag(sdk::actor::actor_of(sdk::Actor::from_address(local), identifier)));
}

bool allowed(std::uintptr_t local, const Target& target, const client::feature::TargetFilter& filter,
             const float* eye) {
    return verdict(local, target, filter, eye) == "target";
}

std::optional<std::uint32_t> armor_color(std::uintptr_t local, std::uint32_t identifier, bool self) {
    const auto local_ref = sdk::Actor::from_address(local);
    std::uintptr_t get_item = 0;
    const std::uintptr_t equipment = self ? sdk::entity::find_component(local_ref, kEquipment, kEquipmentSize)
                                          : sdk::entity::find_component(local_ref, identifier, kEquipment, kEquipmentSize);
    const std::uintptr_t container = armor_container(equipment, get_item);
    if (container == 0) {
        return std::nullopt;
    }
    using GetItem = std::uintptr_t(BIGTITTES_GAME_CALL*)(std::uintptr_t, int);
    std::optional<std::uint32_t> shared;
    for (int slot = 0; slot < kArmorSlots; ++slot) {
        const std::uintptr_t stack = reinterpret_cast<GetItem>(get_item)(container, slot);
        if (stack == 0) {
            return std::nullopt;
        }
        const auto color = custom_color(stack);
        if (!color || (shared && *shared != *color)) {
            return std::nullopt;
        }
        shared = color;
    }
    return shared;
}

}
