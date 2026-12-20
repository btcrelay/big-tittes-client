#include "engine/sdk/actor/Effects.hpp"

#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/Layout.hpp"

namespace bigtittes::engine::sdk::actor {
namespace {

constexpr std::uint32_t kMobEffects = entity::type_hash("MobEffectsComponent");
constexpr std::size_t kMobEffectsSize = layout::Effects::MobEffectsSize;
constexpr std::uintptr_t kStride = layout::Effects::Stride;
constexpr std::uintptr_t kId = layout::Effects::Id;
constexpr std::uintptr_t kDuration = layout::Effects::Duration;
constexpr std::uintptr_t kAmplifier = layout::Effects::Amplifier;
constexpr std::uintptr_t kMaxSlots = 64;
// the game never ticks a -1 duration down, it's an endless effect
constexpr int kInfinite = -1;

bool slots(Actor actor, std::uintptr_t& first, std::uintptr_t& count) {
    const std::uintptr_t component = !actor ? 0 : entity::find_component(actor, kMobEffects, kMobEffectsSize);
    std::uintptr_t bounds[2]{};
    if (component == 0 || !entity::read_bytes(component, bounds, sizeof(bounds)) || bounds[1] <= bounds[0]) {
        return false;
    }
    first = bounds[0];
    count = (bounds[1] - bounds[0]) / kStride;
    return count <= kMaxSlots;
}

std::optional<ActiveEffect> read_slot(std::uintptr_t first, Effect id) {
    const std::uintptr_t slot = first + static_cast<std::uintptr_t>(id) * kStride;
    std::uint32_t stored = 0;
    ActiveEffect active;
    active.id = id;
    if (!entity::read_bytes(slot + kId, &stored, sizeof(stored)) || stored != static_cast<std::uint32_t>(id) ||
        !entity::read_bytes(slot + kDuration, &active.duration, sizeof(active.duration)) ||
        (active.duration <= 0 && active.duration != kInfinite) ||
        !entity::read_bytes(slot + kAmplifier, &active.amplifier, sizeof(active.amplifier))) {
        return std::nullopt;
    }
    return active;
}

}

std::optional<ActiveEffect> effect(Actor actor, Effect id) {
    std::uintptr_t first = 0;
    std::uintptr_t count = 0;
    if (!slots(actor, first, count) || static_cast<std::uintptr_t>(id) >= count) {
        return std::nullopt;
    }
    return read_slot(first, id);
}

std::vector<ActiveEffect> effects(Actor actor) {
    std::vector<ActiveEffect> out;
    std::uintptr_t first = 0;
    std::uintptr_t count = 0;
    if (!slots(actor, first, count)) {
        return out;
    }
    for (std::uintptr_t index = 1; index < count; ++index) {
        if (auto active = read_slot(first, static_cast<Effect>(index))) {
            out.push_back(*active);
        }
    }
    return out;
}

bool is_negative(Effect id) {
    switch (id) {
    case Effect::slowness:
    case Effect::mining_fatigue:
    case Effect::instant_damage:
    case Effect::nausea:
    case Effect::blindness:
    case Effect::hunger:
    case Effect::weakness:
    case Effect::poison:
    case Effect::wither:
    case Effect::levitation:
    case Effect::fatal_poison:
    case Effect::bad_omen:
    case Effect::darkness:
        return true;
    default:
        return false;
    }
}

}
