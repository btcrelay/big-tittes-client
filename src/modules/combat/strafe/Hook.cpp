#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/combat/aimAssist/AimAssist.hpp"
#include "modules/combat/strafe/Strafe.hpp"
#include "modules/combat/aimAssist/Hook.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/math/Angle.hpp"
#include "engine/sdk/actor/Flags.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "rendering/Overlay.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>

namespace bigtittes::engine::hook::impl::strafe {
namespace {

using client::feature::impl::combat::AimAssist;
using client::feature::impl::combat::Strafe;
using Clock = std::chrono::steady_clock;

using namespace sdk::entity::component;
constexpr std::uint32_t kWasInWater = sdk::entity::type_hash("WasInWaterFlagComponent");
namespace flag = sdk::actor::flag;
constexpr float kRadians = logic::kDegreesPerRadian;
// the push runs on its own 10 ms schedule, several times a game tick
constexpr auto kStep = std::chrono::milliseconds(10);
constexpr double kTickMs = 50.0;
constexpr float kAxisOffset = 0.5F;

struct State {
    bool sprint_reset = false;
    Clock::time_point stepped_at{};
    Clock::time_point ticked_at{};
};

State state;

template <typename Module>
Module* enabled() {
    return client::feature::Manager::instance().enabled<Module>();
}

// whether `to` sits within half_angle of where `from` faces, flat on the ground
bool in_view(const float* from, float from_yaw, const float* to, float half_angle) {
    const float yaw = std::atan2(-(to[0] - from[0]), to[2] - from[2]) * kRadians;
    return std::abs(logic::wrap_degrees(yaw - from_yaw)) <= half_angle;
}

// one 10 ms push: each axis is pushed away from the target's side of a point half a block toward positive x and z
void push(sdk::Actor player, const Strafe& strafe, int steps) {
    const std::uint32_t target = aim_assist::current_target();
    if (target == 0 || !sdk::entity::has_component(player, kOnGround) ||
        sdk::entity::has_component(player, kWasInWater) || sdk::actor::has_flag(player, flag::sneaking) ||
        sdk::actor::has_flag(player, flag::riding)) {
        return;
    }
    float box[6]{};
    float target_low[3]{};
    float target_high[3]{};
    float rotation[2]{};
    float target_rotation[2]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player, kShape, kShapeSize), box, 6) ||
        !targeting::vanilla_box(player.address(), target, target_low, target_high) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player, kActorRotation, kActorRotationSize), rotation,
                                  2) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player, target, kActorRotation, kActorRotationSize),
                                  target_rotation, 2)) {
        return;
    }
    const float self[3]{(box[0] + box[3]) * 0.5F, box[1], (box[2] + box[5]) * 0.5F};
    const float other[3]{(target_low[0] + target_high[0]) * 0.5F, target_low[1],
                         (target_low[2] + target_high[2]) * 0.5F};
    const float distance = std::hypot(self[0] - other[0], self[1] - other[1], self[2] - other[2]);
    if (!in_view(self, rotation[1], other, static_cast<float>(strafe.target_min_angle()) * 0.5F) ||
        !in_view(other, target_rotation[1], self, static_cast<float>(strafe.self_min_angle()) * 0.5F) ||
        distance >= strafe.distance()) {
        return;
    }
    const std::uintptr_t vector = sdk::entity::find_component(player, kStateVector, kStateVectorSize);
    float motion[3]{};
    if (vector == 0 || !sdk::entity::read_floats(vector + kStateVectorDelta, motion, 3)) {
        return;
    }
    const float speed = static_cast<float>(strafe.speed() / 5.0 * 0.1) * static_cast<float>(steps);
    motion[0] += self[0] - other[0] > kAxisOffset ? speed : -speed;
    motion[2] += self[2] - other[2] > kAxisOffset ? speed : -speed;
    sdk::entity::write_bytes(vector + kStateVectorDelta, motion, sizeof(motion));
    state.sprint_reset = true;
}

// setSprinting(false): the sprinting bit in the actor's data flags, which the next movement tick sends as a stop sprint
void stop_sprinting(sdk::Actor player) {
    const std::uintptr_t flags = sdk::actor::flags_of(player);
    std::uint8_t byte = 0;
    if (flags == 0 || !sdk::entity::read_byte(flags + (flag::sprinting >> 3), byte)) {
        return;
    }
    byte = static_cast<std::uint8_t>(byte & ~(1U << (flag::sprinting & 7)));
    sdk::entity::write_bytes(flags + (flag::sprinting >> 3), &byte, sizeof(byte));
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    Strafe* strafe = enabled<Strafe>();
    if (strafe == nullptr || player == 0) {
        state = {};
        return;
    }
    const auto now = Clock::now();
    if (std::chrono::duration<double, std::milli>(now - state.ticked_at).count() >= kTickMs) {
        state.ticked_at = now;
        if (state.sprint_reset) {
            stop_sprinting(player_actor);
            state.sprint_reset = false;
        }
    }
    if (state.stepped_at == Clock::time_point{}) {
        state.stepped_at = now;
    }
    const int steps = static_cast<int>((now - state.stepped_at) / kStep);
    if (steps <= 0) {
        return;
    }
    state.stepped_at += kStep * steps;
    if (enabled<AimAssist>() == nullptr || rendering::is_menu_visible() || !rendering::is_game_cursor_locked()) {
        return;
    }
    push(player_actor, *strafe, std::min(steps, 5));
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install};

}
