#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/player/knockbackDelay/KnockbackDelay.hpp"
#include "engine/hook/incoming/Hold.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/math/Angle.hpp"
#include "engine/math/Random.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <random>

namespace bigtittes::engine::hook::impl::knockback_delay {
namespace {

using client::feature::impl::player::KnockbackDelay;
using Clock = std::chrono::steady_clock;

constexpr int kSetActorMotion = 0x28;
constexpr std::uintptr_t kMotionRuntimeId = 0x30;
constexpr std::uint32_t kRuntimeId = sdk::entity::type_hash("RuntimeIDComponent");
constexpr std::uint32_t kWasInWater = sdk::entity::type_hash("WasInWaterFlagComponent");
using namespace sdk::entity::component;
constexpr float kDegrees = logic::kDegreesPerRadian;
constexpr float kTargetRange = 5.0F;
constexpr float kTargetHalfAngle = 45.0F;
// a second knockback this soon after the last delayed one isn't delayed again
constexpr auto kHitSpacing = std::chrono::milliseconds(475);
// fewer ground ticks than this counts as airborne and uses the air delay
constexpr int kAirTicks = 3;
constexpr auto kTick = std::chrono::milliseconds(50);

struct State {
    Clock::time_point ticked_at{};
    Clock::time_point last_hit{};
    Clock::time_point release_at{};
    bool holding = false;
    std::uint32_t target = 0;
    int ground_ticks = 0;
};

State state;

KnockbackDelay* module() {
    return client::feature::Manager::instance().enabled<KnockbackDelay>();
}

bool roll(double chance) {
    std::mt19937& engine = logic::random_engine();
    return static_cast<double>(std::uniform_int_distribution<int>(0, 99)(engine)) >= 100.0 - chance;
}

bool should_delay(const KnockbackDelay& delay, std::uintptr_t player) {
    if (delay.water_check() && sdk::entity::has_component(sdk::Actor::from_address(player), kWasInWater)) {
        return false;
    }
    return roll(delay.chance());
}

// someone within 5 blocks and 45 degrees of where we look, or 0
std::uint32_t find_target(sdk::Actor player) {
    float eye[3]{};
    float rotation[2]{};
    std::uint32_t self = 0;
    if (!sdk::entity::read_floats(sdk::entity::find_component(player, kStateVector, kStateVectorSize), eye, 3) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player, kActorRotation, kActorRotationSize), rotation,
                                  2) ||
        !sdk::entity::read_bytes(player.address() + kContextIdentifier, &self, sizeof(self))) {
        return 0;
    }
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player.address(), targets);
    std::uint32_t closest = 0;
    float closest_angle = kTargetHalfAngle;
    for (std::size_t index = 0; index < count; ++index) {
        const targeting::Target& target = targets[index];
        if (target.identifier == self) {
            continue;
        }
        const float dx = target.position[0] - eye[0];
        const float dy = target.position[1] - eye[1];
        const float dz = target.position[2] - eye[2];
        if (std::sqrt(dx * dx + dy * dy + dz * dz) > kTargetRange) {
            continue;
        }
        const float angle = std::abs(std::fmod(std::atan2(-dx, dz) * kDegrees - rotation[1] + 540.0F, 360.0F) - 180.0F);
        if (angle <= closest_angle) {
            closest_angle = angle;
            closest = target.identifier;
        }
    }
    return closest;
}

bool own_knockback(sdk::Actor player, int id, std::uintptr_t packet) {
    std::uint64_t target = 0;
    std::uint64_t self = 0;
    return id == kSetActorMotion && sdk::entity::read_bytes(packet + kMotionRuntimeId, &target, sizeof(target)) &&
        sdk::entity::read_bytes(sdk::entity::find_component(player, kRuntimeId, sizeof(self)), &self, sizeof(self)) &&
        self != 0 && target == self;
}

// once our knockback is held, everything after it waits too so it all lands in order
bool hold(int id, std::uintptr_t packet) {
    KnockbackDelay* delay = module();
    const std::uintptr_t player = sdk::actor::local_player().address();
    const auto now = Clock::now();
    if (delay == nullptr || player == 0) {
        state.holding = false;
        return false;
    }
    if (state.holding && now >= state.release_at) {
        state.holding = false;
    }
    bool velocity = own_knockback(sdk::Actor::from_address(player), id, packet) && now - state.last_hit > kHitSpacing;
    if (velocity) {
        if (state.target == 0 || !should_delay(*delay, player)) {
            velocity = false;
        } else {
            state.last_hit = now;
        }
    }
    if (velocity && !state.holding) {
        const double milliseconds = state.ground_ticks < kAirTicks ? delay->air_delay() : delay->ground_delay();
        if (milliseconds > 0.0) {
            state.release_at = now +
                std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(milliseconds));
            state.holding = true;
        }
    }
    delay->set_holding(state.holding);
    return state.holding;
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    if (module() == nullptr || player == 0) {
        return;
    }
    const auto now = Clock::now();
    if (now - state.ticked_at < kTick) {
        return;
    }
    state.ticked_at = now;
    state.target = find_target(player_actor);
    state.ground_ticks = sdk::entity::has_component(player_actor, kOnGround) ? state.ground_ticks + 1 : 0;
}

void install() {
    local_player::listen_turn(&on_turn);
    incoming::add_policy(&hold);
}

void remove() {
    state = State{};
}

}

const Registration registration{install, nullptr, remove};

}
