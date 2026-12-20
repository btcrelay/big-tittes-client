#include "modules/combat/hitSelect/Hook.hpp"

#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/combat/hitSelect/HitSelect.hpp"
#include "modules/combat/reach/Reach.hpp"
#include "engine/hook/gameMode/Attack.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/Attack.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/math/Angle.hpp"
#include "rendering/Overlay.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>

namespace bigtittes::engine::hook::impl::hit_select {
namespace {

using client::feature::impl::combat::HitSelect;
using Clock = std::chrono::steady_clock;

using namespace sdk::entity::component;

constexpr std::uint32_t kHurtTime = sdk::entity::type_hash("MobHurtTimeComponent");
constexpr float kDegrees = logic::kDegreesPerRadian;
constexpr float kVanillaReach = 3.0F;
constexpr auto kTick = std::chrono::milliseconds(50);
// knockback taken keeps the active mode's preference in play for this many clicks
constexpr int kVelocityTicks = 7;
// a failed chance roll in pause mode backs off for this many ticks
constexpr int kCooldownTicks = 8;
// java's 20 tick hurt resistance above 12 is the first 8 ticks after a hit; bedrock's hurt time counts 10 down, so
// the same window is hurt time above 2
constexpr int kRecoveringHurtTime = 2;
// the attack timing estimate never warms up in the original, so the expected hurt time stays 0 ticks
constexpr int kExpectedHurtTime = 0;

struct State {
    Clock::time_point ticked_at{};
    int cooldown = -1;
    int velocity_ticks = 0;
    std::uint32_t knockbacks_seen = 0;
};

State state;
std::atomic_bool pause_active = false;

HitSelect* module() {
    return client::feature::Manager::instance().enabled<HitSelect>();
}

int hurt_time(std::uintptr_t actor) {
    std::int32_t value = 0;
    return actor != 0 &&
            sdk::entity::read_bytes(sdk::entity::find_component(sdk::Actor::from_address(actor), kHurtTime, sizeof(value)), &value, sizeof(value))
        ? value
        : 0;
}

bool living(sdk::Actor actor) {
    return actor && sdk::entity::has_component(actor, kHurtTime);
}

bool on_ground(sdk::Actor player) {
    return sdk::entity::has_component(player, kOnGround);
}

float reach_distance() {
    auto* reach = client::feature::Manager::instance().find<client::feature::impl::combat::Reach>();
    return reach != nullptr && reach->is_enabled() ? static_cast<float>(reach->maximum_range()) : kVanillaReach;
}

bool ray_hits_box(const float* origin, const float* direction, const float* low, const float* high, float limit) {
    float enter = 0.0F;
    float leave = limit;
    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(direction[axis]) < 1.0e-6F) {
            if (origin[axis] < low[axis] || origin[axis] > high[axis]) {
                return false;
            }
            continue;
        }
        float near_hit = (low[axis] - origin[axis]) / direction[axis];
        float far_hit = (high[axis] - origin[axis]) / direction[axis];
        if (near_hit > far_hit) {
            std::swap(near_hit, far_hit);
        }
        enter = std::max(enter, near_hit);
        leave = std::min(leave, far_hit);
        if (enter > leave) {
            return false;
        }
    }
    return true;
}

// the living entity under the crosshair within reach, 0 for none
std::uint32_t crosshair_target(sdk::Actor player) {
    float eye[3]{};
    float rotation[2]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player, kStateVector, kStateVectorSize), eye, 3) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player, kActorRotation, kActorRotationSize), rotation,
                                  2)) {
        return 0;
    }
    const float pitch = rotation[0] / kDegrees;
    const float yaw = rotation[1] / kDegrees;
    const float look[3]{-std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    std::uint32_t self = 0;
    if (!sdk::entity::read_bytes(player.address() + kContextIdentifier, &self, sizeof(self))) {
        return 0;
    }
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player.address(), targets);
    const float limit = reach_distance();
    std::uint32_t closest = 0;
    float closest_distance = limit + 1.0F;
    for (std::size_t index = 0; index < count; ++index) {
        const targeting::Target& target = targets[index];
        if (target.identifier == self || !ray_hits_box(eye, look, target.low, target.high, limit)) {
            continue;
        }
        const float dx = target.position[0] - eye[0];
        const float dz = target.position[2] - eye[2];
        const float gap = std::sqrt(dx * dx + dz * dz);
        if (gap < closest_distance) {
            closest_distance = gap;
            closest = target.identifier;
        }
    }
    return closest;
}

// pause mode re-decides every tick whether clicks should go through
void tick_pause(const HitSelect& select, std::uintptr_t player) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (state.cooldown > 0) {
        --state.cooldown;
        pause_active = false;
        return;
    }
    const std::uint32_t target = crosshair_target(player_ref);
    if (target == 0) {
        pause_active = false;
        return;
    }
    if (on_ground(player_ref) && hurt_time(sdk::actor::actor_of(player_ref, target).address()) > kRecoveringHurtTime) {
        if (!select.should_trigger()) {
            state.cooldown = kCooldownTicks;
        }
        pause_active = true;
        return;
    }
    pause_active = false;
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    HitSelect* select = module();
    if (select == nullptr || player == 0) {
        pause_active = false;
        state.velocity_ticks = 0;
        return;
    }
    const auto now = Clock::now();
    if (now - state.ticked_at < kTick) {
        return;
    }
    state.ticked_at = now;
    const std::uint32_t knockbacks = sdk::actor::local_knockbacks();
    if (knockbacks != state.knockbacks_seen) {
        state.knockbacks_seen = knockbacks;
        state.velocity_ticks = kVelocityTicks;
    }
    if (select->active_mode()) {
        pause_active = false;
        return;
    }
    tick_pause(*select, player);
}

// both of our motion's signs point the way the target lies
bool moving_toward(sdk::Actor player, std::uintptr_t target) {
    float self[9]{};
    float other[3]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player, kStateVector, kStateVectorSize), self, 9) ||
        !sdk::entity::read_floats(sdk::entity::find_component(sdk::Actor::from_address(target), kStateVector, kStateVectorSize), other, 3)) {
        return false;
    }
    const float dx = other[0] - self[0];
    const float dz = other[2] - self[2];
    return (dx < 0.0F) == (self[6] < 0.0F) && (dz < 0.0F) == (self[8] < 0.0F);
}

// active mode: lets a hit through only when the target's hurt time is about to run out
bool allow_active(const HitSelect& select, std::uintptr_t player, std::uintptr_t target) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (!select.should_trigger()) {
        return true;
    }
    bool airborne_after_velocity = false;
    if (state.velocity_ticks > 0) {
        --state.velocity_ticks;
        if (on_ground(player_ref)) {
            state.velocity_ticks = 0;
        }
        if (select.prefers_knockback_reduction()) {
            return true;
        }
        float motion[9]{};
        const bool rising =
            sdk::entity::read_floats(sdk::entity::find_component(player_ref, kStateVector, kStateVectorSize), motion, 9) &&
            motion[7] > 0.0F;
        if (rising) {
            airborne_after_velocity = true;
        } else if (!on_ground(player_ref)) {
            return true;
        }
    }
    if (!living(sdk::Actor::from_address(target)) || !moving_toward(player_ref, target)) {
        return true;
    }
    // not hurt yet, or one tick from recovering: the hit lands
    if (!airborne_after_velocity && hurt_time(target) <= kExpectedHurtTime + 1) {
        return true;
    }
    // the dropped hit still swings, so it looks like any other click
    sdk::actor::swing(player_ref);
    return false;
}

bool on_attack(std::uintptr_t, std::uintptr_t target) {
    const HitSelect* select = module();
    const std::uintptr_t player = sdk::actor::local_player().address();
    if (select == nullptr || player == 0) {
        return true;
    }
    if (!select->active_mode()) {
        return !pause_active;
    }
    return allow_active(*select, player, target);
}

void install() {
    local_player::listen_turn(&on_turn);
    game_mode::filter_attack(&on_attack);
}

void remove() {
    pause_active = false;
    state = State{};
}

}

bool paused() {
    return pause_active.load();
}

const Registration registration{install, nullptr, remove};

}
