#include "engine/sdk/entity/Identifier.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "modules/Manager.hpp"
#include "modules/combat/jumpReset/JumpReset.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/Effects.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "engine/math/Angle.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <random>

namespace bigtittes::engine::hook::impl::jump_reset {
namespace {

using client::feature::impl::combat::JumpReset;
using Clock = std::chrono::steady_clock;

using namespace sdk::entity::component;

constexpr std::uint32_t kWasInWater = sdk::entity::type_hash("WasInWaterFlagComponent");
constexpr double kTickMs = 50.0;
constexpr float kMatchTolerance = 0.01F;
constexpr int kWaitTicks = 10;
constexpr float kRadians = logic::kDegreesPerRadian;
constexpr float kFacingYaw = 60.0F;
constexpr float kFacingPitch = 45.0F;
constexpr float kTargetRange = 6.0F;

struct State {
    std::uint32_t seen = 0;
    bool waiting = false;
    bool should_jump = false;
    bool jumping = false;
    int waited = 0;
    float expected[3]{};
    std::uintptr_t jump_state = 0;
    Clock::time_point ticked_at{};
};

State state;

std::mt19937& engine() {
    static std::mt19937 generator{std::random_device{}()};
    return generator;
}

int roll() {
    return std::uniform_int_distribution<int>(0, 99)(engine());
}

bool facing_opponent(sdk::Actor actor) {
    float eye[3]{};
    float rotation[2]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(actor, kStateVector, kStateVectorSize), eye, 3) ||
        !sdk::entity::read_floats(sdk::entity::find_component(actor, kActorRotation, kActorRotationSize), rotation,
                                  2)) {
        return false;
    }
    const auto self = sdk::entity::identifier_or(actor, {}).raw;
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(actor.address(), targets);
    for (std::size_t index = 0; index < count; ++index) {
        const targeting::Target& target = targets[index];
        if (!target.player || target.identifier == self || targeting::is_friend(actor.address(), target.identifier)) {
            continue;
        }
        const float center[3]{(target.low[0] + target.high[0]) * 0.5F, (target.low[1] + target.high[1]) * 0.5F,
                              (target.low[2] + target.high[2]) * 0.5F};
        const float dx = center[0] - eye[0];
        const float dy = center[1] - eye[1];
        const float dz = center[2] - eye[2];
        const float flat = std::hypot(dx, dz);
        if (std::hypot(flat, dy) > kTargetRange) {
            continue;
        }
        const float yaw = std::atan2(-dx, dz) * kRadians;
        const float pitch = -std::atan2(dy, flat) * kRadians;
        if (std::abs(logic::wrap_degrees(yaw - rotation[1])) <= kFacingYaw &&
            std::abs(pitch - rotation[0]) <= kFacingPitch) {
            return true;
        }
    }
    return false;
}

bool should_reduce(const JumpReset& jump_reset, std::uintptr_t actor) {
    const auto actor_ref = sdk::Actor::from_address(actor);
    if (state.jumping) {
        return false;
    }
    if (sdk::actor::effect(actor_ref, sdk::actor::Effect::jump_boost)) {
        return false;
    }
    if (jump_reset.water_check() && sdk::entity::has_component(actor_ref, kWasInWater)) {
        return false;
    }
    if (jump_reset.only_when_targeting() && !facing_opponent(actor_ref)) {
        return false;
    }
    return roll() >= 100.0 - jump_reset.chance();
}

void release_jump() {
    if (state.jump_state != 0) {
        sdk::actor::set_move_input(state.jump_state, sdk::actor::move_jump, false);
        state.jump_state = 0;
    }
    state.jumping = false;
}

void tick(const JumpReset& jump_reset, std::uintptr_t actor) {
    const auto actor_ref = sdk::Actor::from_address(actor);
    const std::uintptr_t input = sdk::actor::move_input_state(actor_ref);
    if (state.jumping) {
        release_jump();
    }
    const std::uint32_t knockbacks = sdk::actor::local_knockbacks();
    if (knockbacks != state.seen) {
        state.seen = knockbacks;
        const auto motion = sdk::actor::last_local_motion();
        const bool unsuitable = (motion[0] == 0.0F && motion[2] == 0.0F) || motion[1] < 0.0F;
        if (!unsuitable && should_reduce(jump_reset, actor)) {
            state.expected[0] = motion[0];
            state.expected[1] = motion[1];
            state.expected[2] = motion[2];
            state.waiting = true;
            state.waited = 0;
        }
    }
    if (state.waiting) {
        float current[3]{};
        const std::uintptr_t vector = sdk::entity::find_component(actor_ref, kStateVector, kStateVectorSize);
        if (vector != 0 && sdk::entity::read_floats(vector + kStateVectorDelta, current, 3) &&
            std::abs(current[0] - state.expected[0]) <= kMatchTolerance &&
            std::abs(current[1] - state.expected[1]) <= kMatchTolerance &&
            std::abs(current[2] - state.expected[2]) <= kMatchTolerance) {
            state.waiting = false;
            if ((sdk::actor::move_input(input) & sdk::actor::move_jump) == 0) {
                state.should_jump = true;
            }
        } else if (++state.waited > kWaitTicks) {
            state.waiting = false;
        }
    }
    if (state.should_jump) {
        state.should_jump = false;
        if (roll() < 100.0 - jump_reset.accuracy()) {
            return;
        }
        sdk::actor::set_move_input(input, sdk::actor::move_jump | sdk::actor::move_jump_pressed, true);
        state.jump_state = input;
        state.jumping = true;
    }
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    auto* jump_reset = client::feature::Manager::instance().find<JumpReset>();
    if (jump_reset == nullptr || !jump_reset->is_enabled()) {
        if (state.jumping) {
            release_jump();
        }
        state.waiting = false;
        state.should_jump = false;
        state.seen = sdk::actor::local_knockbacks();
        return;
    }
    if (state.jumping && state.jump_state != 0) {
        sdk::actor::set_move_input(state.jump_state, sdk::actor::move_jump, true);
    }
    const auto now = Clock::now();
    if (std::chrono::duration<double, std::milli>(now - state.ticked_at).count() < kTickMs) {
        return;
    }
    state.ticked_at = now;
    tick(*jump_reset, player);
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install, nullptr, release_jump};

}
