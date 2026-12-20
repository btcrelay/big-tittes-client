#pragma once

#include "modules/TargetFilter.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace bigtittes::engine::hook::targeting {

struct Target {
    std::uint32_t identifier = 0;
    float position[3]{};
    float low[3]{};
    float high[3]{};
    bool player = false;
};

inline constexpr std::size_t max_targets = 256;

[[nodiscard]] std::size_t living(std::uintptr_t local, std::span<Target> out);
[[nodiscard]] std::optional<std::uint32_t> armor_color(std::uintptr_t local, std::uint32_t identifier, bool self);
// same team by the anti bot's team settings (name colour, armour colour)
[[nodiscard]] bool is_teammate(std::uintptr_t local, const Target& target);
// an active friend from the friends list, matched against the name tag
[[nodiscard]] bool is_friend(std::uintptr_t local, std::uint32_t identifier);
// another actor's equipment stacks: hand slot 0 main hand, 1 off hand; armour 0 helmet to 3 boots
[[nodiscard]] std::uintptr_t hand_stack(std::uintptr_t local, std::uint32_t identifier, int slot);
[[nodiscard]] std::uintptr_t armor_stack(std::uintptr_t local, std::uint32_t identifier, int slot);
// existing Animals/Mobs display groups, including their neutral species
[[nodiscard]] bool is_animal(std::uintptr_t local, std::uint32_t identifier);
[[nodiscard]] bool is_mob(std::uintptr_t local, std::uint32_t identifier);
// any actor by its StateVector: position, last tick's position and motion
struct Entity {
    std::uint32_t identifier = 0;
    float position[3]{};
    float previous[3]{};
    float motion[3]{};
    bool on_ground = false;
};

// every actor of a type ("ender_pearl", "tnt"), living or not
[[nodiscard]] std::vector<Entity> entities_of_type(std::uintptr_t local, std::string_view type);
// the entity's type without namespace or variant ("ender_pearl", "zombie"), empty when unreadable
[[nodiscard]] std::string entity_type(std::uintptr_t local, std::uint32_t identifier);
// the entity's box at its real size, undoing what HitBoxes grew it by
[[nodiscard]] bool vanilla_box(std::uintptr_t local, std::uint32_t identifier, float* low, float* high);
// a clear line from the eye to the middle of the target's box
[[nodiscard]] bool visible(std::uintptr_t local, const float* eye, const Target& target);
// the anti bot's verdict on a target, seen from the given eye position
[[nodiscard]] bool is_bot(std::uintptr_t local, const Target& target, const float* eye);
// invisible with nothing in hand and no armour, so there's nothing of it to see at all
[[nodiscard]] bool invisible_without_equipment(std::uintptr_t local, std::uint32_t identifier);
// summed armour score of what the target wears
[[nodiscard]] double armor_value(std::uintptr_t local, std::uint32_t identifier);
// attack damage of the sword or axe the target holds, 0 for anything else
[[nodiscard]] double weapon_value(std::uintptr_t local, std::uint32_t identifier);
[[nodiscard]] bool allowed(std::uintptr_t local, const Target& target, const client::feature::TargetFilter& filter,
                           const float* eye);

}
