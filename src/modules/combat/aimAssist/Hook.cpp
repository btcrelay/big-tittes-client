#include "engine/sdk/entity/Identifier.hpp"
#include "modules/combat/aimAssist/Hook.hpp"

#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "modules/Manager.hpp"
#include "modules/combat/aimAssist/AimAssist.hpp"
#include "engine/memory/Image.hpp"
#include "modules/combat/aimAssist/Adaptive.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/math/Angle.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"
#include "engine/math/Random.hpp"
#include "engine/sdk/actor/View.hpp"
#include "platform/Input.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <random>
#include <unordered_map>

namespace bigtittes::engine::hook::impl::aim_assist {
namespace {

using client::feature::impl::combat::AimAssist;
using Clock = std::chrono::steady_clock;
using logic::wrap_degrees;

using namespace sdk::entity::component;

constexpr float kRadians = logic::kDegreesPerRadian;
constexpr std::uint32_t kPlayer = sdk::entity::type_hash("PlayerComponent");
constexpr float kTargetSmoothing = 0.08F;
constexpr float kMaxShare = 0.35F;
constexpr float kMouseDegrees = 0.15F;
constexpr float kChestBelowEyes = 0.7F;
constexpr float kEyeHeight = sdk::actor::kEyeHeight;
constexpr float kHeight = 1.8F;
constexpr float kHalfWidth = 0.3F;
constexpr float kInset = 0.12F;
constexpr float kSettleRate = 6.0F;
constexpr std::size_t kMaxPlayers = 128;

float velocity = 0.0F;
Clock::time_point last_turn{};

float random_between(float low, float high) {
    std::mt19937& engine = logic::random_engine();
    return std::uniform_real_distribution<float>(low, high)(engine);
}

struct Aim {
    float yaw = 0.0F;
    float pitch = 0.0F;
    float distance = 0.0F;
    std::uint32_t identifier = 0;
    targeting::Target target{};
};

Adaptive adaptive;
// controller time not yet stepped; it runs in fixed worker steps, as many as real time has passed
float pending_steps = 0.0F;
std::uint32_t adaptive_target = 0;
constexpr float kBreakReach = 5.0F;
constexpr float kBreakStep = 0.05F;
constexpr float kWorkerStep = 1.0F / 120.0F;
constexpr float kGameTickSeconds = 0.05F;
constexpr float kDefaultSensitivity = 0.5F;

struct Smoothed {
    std::uint32_t identifier = 0;
    float yaw = 0.0F;
    float pitch = 0.0F;
    bool valid = false;
};

Smoothed smoothed;
std::atomic<std::uint32_t> aimed_at{0};

void smooth(Aim& aim, float yaw, float pitch, float elapsed) {
    const float target_yaw = yaw + aim.yaw;
    const float target_pitch = pitch + aim.pitch;
    if (!smoothed.valid || smoothed.identifier != aim.identifier) {
        smoothed = {aim.identifier, target_yaw, target_pitch, true};
    } else {
        const float blend = 1.0F - std::exp(-elapsed / kTargetSmoothing);
        smoothed.yaw += wrap_degrees(target_yaw - smoothed.yaw) * blend;
        smoothed.pitch += (target_pitch - smoothed.pitch) * blend;
    }
    aim.yaw = wrap_degrees(smoothed.yaw - yaw);
    aim.pitch = smoothed.pitch - pitch;
}

// the target filter's verdict (sight line, friends, teams, anti-bot) only moves with the game, so it's worked out once
// a tick per entity instead of on every frame the turn listener runs
struct Verdicts {
    std::uintptr_t player = 0;
    Clock::time_point taken{};
    std::unordered_map<std::uint32_t, bool> allowed;
};

constexpr auto kVerdictLifetime = std::chrono::milliseconds(50);
Verdicts verdicts;

bool allowed(std::uintptr_t player, const AimAssist& assist, const targeting::Target& target, const float* eye) {
    const auto now = Clock::now();
    if (verdicts.player != player || now - verdicts.taken >= kVerdictLifetime) {
        verdicts.allowed.clear();
        verdicts.player = player;
        verdicts.taken = now;
    }
    if (const auto found = verdicts.allowed.find(target.identifier); found != verdicts.allowed.end()) {
        return found->second;
    }
    const bool result = targeting::allowed(player, target, assist.target_filter(), eye);
    verdicts.allowed.emplace(target.identifier, result);
    return result;
}

bool find_aim(sdk::Actor player, const AimAssist& assist, float yaw, float pitch, Aim& out) {
    float position[3]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player, kStateVector, kStateVectorSize), position, 3)) {
        return false;
    }
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player.address(), targets);
    const float yaw_radians = yaw / kRadians;
    const float pitch_radians = pitch / kRadians;
    const float look[3]{-std::sin(yaw_radians) * std::cos(pitch_radians), -std::sin(pitch_radians),
                        std::cos(yaw_radians) * std::cos(pitch_radians)};
    const auto self = sdk::entity::identifier_or(player, {}).raw;
    const float limit = static_cast<float>(assist.distance());
    const float half_angle = static_cast<float>(assist.max_angle()) * 0.5F;
    float best = 1.0e9F;
    bool found = false;
    for (std::size_t index = 0; index < count; ++index) {
        const targeting::Target& target = targets[index];
        if (target.identifier == self) {
            continue;
        }
        const float center[3]{(target.low[0] + target.high[0]) * 0.5F, (target.low[1] + target.high[1]) * 0.5F,
                              (target.low[2] + target.high[2]) * 0.5F};
        const float reach[3]{center[0] - position[0], center[1] - position[1], center[2] - position[2]};
        if (reach[0] * reach[0] + reach[1] * reach[1] + reach[2] * reach[2] >= limit * limit) {
            continue;
        }
        float point[3]{center[0], center[1], center[2]};
        if (assist.closest_area()) {
            const float along = std::max(0.0F, reach[0] * look[0] + reach[1] * look[1] + reach[2] * look[2]);
            for (int axis = 0; axis < 3; ++axis) {
                point[axis] = std::clamp(position[axis] + look[axis] * along, target.low[axis] + kInset,
                                         target.high[axis] - kInset);
            }
        }
        const float dx = point[0] - position[0];
        const float dy = point[1] - position[1];
        const float dz = point[2] - position[2];
        const float horizontal = std::sqrt(dx * dx + dz * dz);
        const float distance = std::sqrt(horizontal * horizontal + dy * dy);
        if (distance <= 0.001F || distance >= limit) {
            continue;
        }
        const float target_yaw = std::atan2(-dx, dz) * kRadians;
        const float yaw_error = wrap_degrees(target_yaw - yaw);
        if (std::abs(yaw_error) > half_angle) {
            continue;
        }
        const float score = assist.target_mode() == AimAssist::TargetMode::distance ? distance : std::abs(yaw_error);
        const float bias = assist.adaptive() && target.identifier == adaptive_target ? -1.0e6F : 0.0F;
        if (score + bias >= best || !allowed(player.address(), assist, target, position)) {
            continue;
        }
        best = score + bias;
        out = {yaw_error, -std::atan2(dy, horizontal) * kRadians - pitch, distance, target.identifier, target};
        found = true;
    }
    return found;
}

struct Interpolated {
    float raw[3]{};
    Clock::time_point changed_at{};
};

std::unordered_map<std::uint32_t, Interpolated> interpolation;

bool interpolate(sdk::Actor player, std::uint32_t identifier, bool self, float* out) {
    float raw[6]{};
    const std::uintptr_t state = self ? sdk::entity::find_component(player, kStateVector, kStateVectorSize)
                                      : sdk::entity::find_component(player, identifier, kStateVector, kStateVectorSize);
    if (!sdk::entity::read_floats(state, raw, 6)) {
        return false;
    }
    const auto now = Clock::now();
    Interpolated& entry = interpolation[self ? 0U : identifier];
    if (raw[0] != entry.raw[0] || raw[1] != entry.raw[1] || raw[2] != entry.raw[2]) {
        entry.raw[0] = raw[0];
        entry.raw[1] = raw[1];
        entry.raw[2] = raw[2];
        entry.changed_at = now;
    }
    const float alpha =
        std::clamp(std::chrono::duration<float>(now - entry.changed_at).count() / kGameTickSeconds, 0.0F, 1.0F);
    for (int axis = 0; axis < 3; ++axis) {
        out[axis] = raw[axis + 3] + (raw[axis] - raw[axis + 3]) * alpha;
    }
    return true;
}

bool breaking_block(sdk::Actor player, const AimAssist& assist, const float* rotation) {
    if (!platform::input::down(platform::input::Action::attack)) {
        return false;
    }
    if (assist.break_blocks_whitelist() && !sdk::actor::held_matches(player, assist.break_blocks_items())) {
        return false;
    }
    float eye[3]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player, kStateVector, kStateVectorSize), eye, 3)) {
        return false;
    }
    const float pitch = rotation[0] / kRadians;
    const float yaw = rotation[1] / kRadians;
    const float look[3]{-std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    const sdk::world::BlockReader reader(sdk::LocalPlayer::from_address(player.address()));
    for (float travelled = kBreakStep; travelled < kBreakReach; travelled += kBreakStep) {
        if (sdk::world::solid_at(reader, static_cast<int>(std::floor(eye[0] + look[0] * travelled)),
                                 static_cast<int>(std::floor(eye[1] + look[1] * travelled)),
                                 static_cast<int>(std::floor(eye[2] + look[2] * travelled)))) {
            return true;
        }
    }
    return false;
}

void run_adaptive(sdk::Actor player, const AimAssist& assist, const Aim& aim, const float* rotation, float elapsed,
                  float* delta) {
    if (aim.identifier != adaptive_target) {
        adaptive.reset();
        adaptive_target = aim.identifier;
        if (interpolation.size() > 64) {
            interpolation.clear();
        }
    }
    Adaptive::Frame frame;
    const std::uintptr_t state = sdk::entity::find_component(player, kStateVector, kStateVectorSize);
    if (!interpolate(player, 0, true, frame.eye)) {
        return;
    }
    float target_now[3]{};
    float shift[3]{};
    const auto target_state = sdk::entity::find_component(player, aim.identifier, kStateVector, kStateVectorSize);
    if (interpolate(player, aim.identifier, false, target_now)) {
        float raw[3]{};
        if (!sdk::entity::read_floats(target_state, raw, 3)) {
            return;
        }
        for (int axis = 0; axis < 3; ++axis) {
            shift[axis] = target_now[axis] - raw[axis];
        }
    }
    if (!state || !sdk::entity::read_floats(state + kStateVectorDelta, frame.motion, 3)) {
        return;
    }
    frame.on_ground = sdk::entity::has_component(player, kOnGround);
    frame.yaw = rotation[1];
    frame.pitch = rotation[0];
    for (int axis = 0; axis < 3; ++axis) {
        frame.low[axis] = aim.target.low[axis] + shift[axis];
        frame.high[axis] = aim.target.high[axis] + shift[axis];
        frame.center[axis] = (aim.target.low[axis] + aim.target.high[axis]) * 0.5F + shift[axis];
    }
    if (!target_state || !sdk::entity::read_floats(target_state + kStateVectorDelta, frame.target_motion, 3)) {
        return;
    }
    frame.distance = aim.distance;
    frame.closest_area = assist.closest_area();
    frame.aim_vertically = assist.aim_vertically();
    frame.horizontal_speed = static_cast<float>(assist.horizontal_speed());
    frame.vertical_speed = static_cast<float>(assist.vertical_speed());
    frame.sensitivity = kDefaultSensitivity;
    // one worker step per 1/120 s that actually passed; stepping more against this frame's unchanged pitch made the
    // vertical aim integrate far past the target and run into the ±90 clamp
    pending_steps = std::min(pending_steps + elapsed / kWorkerStep, 12.0F);
    const int ticks = static_cast<int>(pending_steps);
    pending_steps -= static_cast<float>(ticks);
    for (int tick = 0; tick < ticks; ++tick) {
        adaptive.update(frame, kWorkerStep);
    }
    const auto output = adaptive.take(kDefaultSensitivity);
    delta[1] += output.yaw;
    delta[0] -= output.pitch;
}

void assist_turn(sdk::LocalPlayer local_player_ref, float* delta_in) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    aimed_at = 0;
    auto* assist = client::feature::Manager::instance().find<AimAssist>();
    auto* delta = delta_in;
    const auto now = Clock::now();
    const float elapsed = std::min(std::chrono::duration<float>(now - last_turn).count(), 0.1F);
    last_turn = now;
    if (assist == nullptr || !assist->is_enabled() || delta == nullptr || player == 0) {
        velocity = 0.0F;
        return;
    }
    if (assist->require_mouse_down() && !platform::input::down(platform::input::Action::attack)) {
        velocity = 0.0F;
        return;
    }
    float rotation[2]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player_actor, kActorRotation, kActorRotationSize), rotation,
                                  2)) {
        return;
    }
    if ((assist->limit_to_items() && !sdk::actor::held_matches(player_actor, assist->allowed_items())) ||
        (assist->check_block_break() && breaking_block(player_actor, *assist, rotation))) {
        velocity = 0.0F;
        return;
    }
    Aim aim;
    if (!find_aim(player_actor, *assist, rotation[1], rotation[0], aim)) {
        velocity = 0.0F;
        smoothed.valid = false;
        adaptive_target = 0;
        adaptive.reset();
        pending_steps = 0.0F;
        return;
    }
    aimed_at = aim.identifier;
    if (assist->adaptive()) {
        run_adaptive(player_actor, *assist, aim, rotation, elapsed, delta);
        return;
    }
    smooth(aim, rotation[1], rotation[0], elapsed);

    const float speed = static_cast<float>(assist->horizontal_speed());
    const int ticks = std::max(1, static_cast<int>(elapsed * 1000.0F));
    float remaining = aim.yaw;
    if (velocity * aim.yaw < 0.0F) {
        velocity = 0.0F;
    }
    float step = 0.0F;
    for (int tick = 0; tick < ticks; ++tick) {
        const float difference = std::abs(remaining);
        float force = 1.0F + random_between(0.0F, 2.0F) + difference / 50.0F;
        force += std::max(0.0F, (9.0F - aim.distance) / 2.5F - 2.0F);
        if (aim.distance < 0.5F) {
            force /= 5.0F;
        }
        if (difference < 5.0F) {
            velocity *= 0.7F;
        } else {
            velocity += force / 90.0F * (remaining > 0.0F ? 1.0F : -1.0F);
        }
        float adjustment = velocity * 0.15F;
        if (difference <= 9.0F) {
            adjustment /= 10.0F - difference;
        }
        float degrees = adjustment * speed * kMouseDegrees;
        if (std::abs(degrees) > difference) {
            degrees = remaining;
            velocity = 0.0F;
        }
        step += degrees;
        remaining -= degrees;
    }
    const float settle = aim.yaw * std::min(1.0F, elapsed * kSettleRate * speed / 5.0F);
    if (std::abs(settle) > std::abs(step)) {
        step = settle;
    }
    const float limit = std::abs(aim.yaw) * kMaxShare;
    delta[1] += std::clamp(step, -limit, limit);

    if (assist->aim_vertically() && std::abs(aim.pitch) > 1.0F) {
        const float pitch_step =
            aim.pitch * std::min(1.0F, elapsed * 3.0F * static_cast<float>(assist->vertical_speed()));
        delta[0] -= std::abs(pitch_step) > std::abs(aim.pitch) ? aim.pitch : pitch_step;
    }
}

void install() {
    local_player::listen_turn(assist_turn);
}

}

std::uint32_t current_target() {
    return aimed_at.load();
}

const Registration registration{install};

}
