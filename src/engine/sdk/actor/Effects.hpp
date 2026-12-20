#pragma once

#include "engine/sdk/NativeRef.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace bigtittes::engine::sdk::actor {

enum class Effect : std::uint32_t {
    speed = 1,
    slowness = 2,
    haste = 3,
    mining_fatigue = 4,
    strength = 5,
    instant_health = 6,
    instant_damage = 7,
    jump_boost = 8,
    nausea = 9,
    regeneration = 10,
    resistance = 11,
    fire_resistance = 12,
    water_breathing = 13,
    invisibility = 14,
    blindness = 15,
    night_vision = 16,
    hunger = 17,
    weakness = 18,
    poison = 19,
    wither = 20,
    health_boost = 21,
    absorption = 22,
    saturation = 23,
    levitation = 24,
    fatal_poison = 25,
    conduit_power = 26,
    slow_falling = 27,
    bad_omen = 28,
    village_hero = 29,
    darkness = 30,
};

struct ActiveEffect {
    Effect id = Effect::speed;
    int amplifier = 0;
    int duration = 0;
};

[[nodiscard]] std::optional<ActiveEffect> effect(Actor actor, Effect id);
[[nodiscard]] std::vector<ActiveEffect> effects(Actor actor);
[[nodiscard]] bool is_negative(Effect id);

}
