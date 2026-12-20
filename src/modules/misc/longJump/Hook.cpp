#include "engine/hook/Manager.hpp"
#include "engine/hook/localPlayer/Turn.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/longJump/LongJump.hpp"
#include "engine/sdk/actor/Attributes.hpp"
#include "engine/sdk/actor/Effects.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "engine/sdk/actor/Movement.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/math/Angle.hpp"
#include "engine/sdk/world/Block.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>

namespace bigtittes::engine::hook::impl::long_jump {
namespace {

using client::feature::impl::misc::LongJump;
using Clock = std::chrono::steady_clock;

using namespace sdk::entity::component;

constexpr std::uintptr_t kPrevious = 12;
constexpr std::uintptr_t kDelta = 24;
constexpr double kBaseSpeed = 0.28730000691562896;
constexpr double kAirBaseSpeed = 0.3303950079529733;
constexpr double kStartSpeed = 0.27999999999999997;
constexpr float kJump = 0.42F;
constexpr float kDegrees = logic::kRadiansPerDegree;
constexpr auto kTick = std::chrono::milliseconds(50);

struct State {
    bool was_enabled = false;
    bool jump_started = false;
    bool was_on_ground = false;
    double move_speed = kStartSpeed;
    double last_horizontal = 0.0;
    // the motion this tick decided, written again every turn update because the game rebuilds it from input
    bool overriding = false;
    float motion[2]{};
    Clock::time_point ticked_at{};
};

State state;

LongJump* module() {
    return client::feature::Manager::instance().enabled<LongJump>();
}

// speed effects only count while they still have more than 5 ticks left
double speed_scale(sdk::Actor player) {
    if (const auto speed = sdk::actor::effect(player, sdk::actor::Effect::speed); speed && speed->duration > 5) {
        return 1.0 + 0.15 * (speed->amplifier + 1);
    }
    return 1.0;
}

std::string block_name(std::uintptr_t player, double x, double y, double z) {
    return sdk::world::block_name(sdk::world::block_at(
        sdk::LocalPlayer::from_address(player), static_cast<int>(std::floor(x)), static_cast<int>(std::floor(y)), static_cast<int>(std::floor(z))));
}

bool named(const std::string& name, std::string_view wanted) {
    return name == wanted || name == "tile." + std::string(wanted) || name == "minecraft:" + std::string(wanted);
}

bool sneaking(sdk::Actor player) {
    std::uint32_t raw = 0;
    const std::uintptr_t input = sdk::actor::move_input_state(player);
    return input != 0 && sdk::entity::read_bytes(input, &raw, sizeof(raw)) && (raw & sdk::actor::move_sneak) != 0;
}

// the original's movement yaw: backwards turns around, strafing turns 90 degrees (45 while also going forward or back)
float movement_yaw(float yaw, float forward, float strafe) {
    if (forward < 0.0F) {
        yaw += 180.0F;
    }
    const float factor = forward < 0.0F ? -0.5F : (forward > 0.0F ? 0.5F : 1.0F);
    if (strafe > 0.0F) {
        yaw -= 90.0F * factor;
    }
    if (strafe < 0.0F) {
        yaw += 90.0F * factor;
    }
    return yaw * kDegrees;
}

void tick(LongJump& jump, std::uintptr_t player, std::uintptr_t vector) {
    const auto player_ref = sdk::Actor::from_address(player);
    float position[6]{};
    float rotation[2]{};
    float input[2]{};
    float box[6]{};
    if (!sdk::entity::read_floats(vector, position, 6) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player_ref, kActorRotation, kActorRotationSize), rotation,
                                  2) ||
        !sdk::actor::move_direction(player_ref, input) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player_ref, kShape, kShapeSize), box, 6)) {
        return;
    }
    const bool on_ground = sdk::entity::has_component(player_ref, kOnGround);
    // pre motion: how far the last tick went, and the auto toggle off on landing
    state.last_horizontal = std::hypot(position[0] - position[3], position[2] - position[5]);
    const float strafe = input[0];
    const float forward = input[1];
    if (jump.auto_disable()) {
        if (!state.was_on_ground && on_ground && state.jump_started) {
            state.overriding = false;
            jump.set_enabled(false);
            return;
        }
        if (!state.jump_started && (forward != 0.0F || strafe != 0.0F)) {
            state.jump_started = true;
        }
    }
    // pre move
    const bool liquid = sdk::actor::in_liquid(player_ref);
    if ((forward == 0.0F && strafe == 0.0F) || liquid) {
        state.move_speed = kBaseSpeed * speed_scale(player_ref);
        state.overriding = false;
        return;
    }
    const auto hunger = sdk::actor::attribute(player_ref, sdk::actor::Attribute::hunger);
    const bool fed = !hunger || hunger->current >= 6.0F;
    const std::string below = block_name(player, position[0], box[1] - 0.1, position[2]);
    const bool icy = named(below, "ice") || named(below, "packed_ice");
    const std::string feet = block_name(player, position[0], box[1] + 0.1, position[2]);
    const double scale =
        named(feet, "vine") ? 0.5 : (sneaking(player_ref) ? 0.8 : (liquid ? 0.54 : (icy ? 2.4 : (fed ? 1.0 : 0.765))));
    const double base = kBaseSpeed * speed_scale(player_ref) * scale;
    state.move_speed = base;
    if (on_ground) {
        if (state.was_on_ground) {
            state.move_speed = base * jump.boost();
            sdk::entity::write_bytes(vector + kDelta + sizeof(float), &kJump, sizeof(kJump));
        } else {
            state.move_speed = base;
        }
    } else if (state.was_on_ground) {
        const double air_base = kAirBaseSpeed * speed_scale(player_ref);
        state.move_speed = state.last_horizontal - 0.666 * (state.last_horizontal - air_base);
        state.jump_started = true;
    } else {
        state.move_speed = state.last_horizontal - state.last_horizontal / 50.0;
    }
    state.was_on_ground = on_ground;
    state.move_speed = std::max(state.move_speed, base);
    const float yaw = movement_yaw(rotation[1], forward, strafe);
    state.motion[0] = static_cast<float>(-(std::sin(yaw) * state.move_speed));
    state.motion[1] = static_cast<float>(std::cos(yaw) * state.move_speed);
    state.overriding = true;
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    LongJump* jump = module();
    if (jump == nullptr || player == 0) {
        state = {};
        return;
    }
    if (!state.was_enabled) {
        state = {};
        state.was_enabled = true;
    }
    const std::uintptr_t vector = sdk::entity::find_component(sdk::as_actor(local_player_ref), kStateVector, kStateVectorSize);
    if (vector == 0) {
        return;
    }
    const auto now = Clock::now();
    if (now - state.ticked_at >= kTick) {
        state.ticked_at = now;
        tick(*jump, player, vector);
    }
    if (state.overriding && module() != nullptr) {
        sdk::entity::write_bytes(vector + kDelta, &state.motion[0], sizeof(float));
        sdk::entity::write_bytes(vector + kDelta + 2 * sizeof(float), &state.motion[1], sizeof(float));
    }
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install};

}
