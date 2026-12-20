#include "engine/hook/Manager.hpp"

#include "engine/hook/camera/Transform.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/Options.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "engine/sdk/actor/Movement.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"
#include "modules/Manager.hpp"
#include "modules/misc/cameraClip/CameraClip.hpp"
#include "modules/misc/robloxCamera/RobloxCamera.hpp"
#include "modules/misc/freecam/Freecam.hpp"
#include "platform/Input.hpp"
#include "rendering/Overlay.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>

// the third person boom, shared by CameraClip (no block collision) and RobloxCamera (wheel distance)
namespace bigtittes::engine::hook::impl::third_person {
namespace {

using client::feature::impl::misc::CameraClip;
using client::feature::impl::misc::RobloxCamera;
using client::feature::impl::misc::Freecam;
using Clock = std::chrono::steady_clock;

constexpr int kThirdPersonBehind = 1;
constexpr auto kTick = std::chrono::milliseconds(50);
// vanilla's boom before anything learns it; the game only ever shortens it, so the longest one seen wins
constexpr float kDefaultRadius = 4.0F;
constexpr float kWallMargin = 0.2F;
constexpr float kEaseRate = 14.0F;

std::mutex mutex;
float vanilla_radius = kDefaultRadius;
float wanted = 0.0F;
float shown = 0.0F;
float last_previous[3]{};
Clock::time_point ticked_at{};
Clock::time_point placed_at{};
bool wheel_held = false;

// the orbit's own look, in the game's degrees; the player keeps theirs
struct Orbit {
    bool active = false;
    float yaw = 0.0F;
    float pitch = 0.0F;
    float turn_yaw = 0.0F;
    float turn_pitch = 0.0F;
};
Orbit orbit;
std::atomic_bool orbiting{false};
constexpr float kRadians = 3.14159265F / 180.0F;
constexpr float kMaxPitch = 89.9F;
constexpr float kFaceRate = 12.0F;
Clock::time_point turned_at{};
// set_move_direction leaves its vector in the move state, so it has to be cleared the moment the keys let go
bool steering = false;

bool orbit_wanted(const RobloxCamera& roblox) {
    switch (roblox.orbit()) {
    case RobloxCamera::Orbit::always:
        return true;
    case RobloxCamera::Orbit::right_click:
        return platform::input::held(platform::input::Action::use);
    default:
        return false;
    }
}

float axis(platform::input::Action positive, platform::input::Action negative) {
    return (platform::input::held(positive) ? 1.0F : 0.0F) - (platform::input::held(negative) ? 1.0F : 0.0F);
}

// distance along `direction` before the first block you'd collide with
float free_distance(std::uintptr_t player, const float* from, const float* direction, float limit) {
    int cell[3];
    int step[3];
    float next[3];
    float delta[3];
    for (int axis = 0; axis < 3; ++axis) {
        cell[axis] = static_cast<int>(std::floor(from[axis]));
        step[axis] = direction[axis] > 0.0F ? 1 : -1;
        const float span = std::abs(direction[axis]) > 1.0e-6F ? 1.0F / std::abs(direction[axis]) : 1.0e9F;
        delta[axis] = span;
        const float edge = direction[axis] > 0.0F ? cell[axis] + 1.0F - from[axis] : from[axis] - cell[axis];
        next[axis] = edge * span;
    }
    float travelled = 0.0F;
    while (travelled < limit) {
        const int axis = next[0] < next[1] ? (next[0] < next[2] ? 0 : 2) : (next[1] < next[2] ? 1 : 2);
        travelled = next[axis];
        cell[axis] += step[axis];
        next[axis] += delta[axis];
        if (travelled < limit && sdk::world::solid_at(sdk::LocalPlayer::from_address(player), cell[0], cell[1], cell[2]))
            return travelled;
    }
    return limit;
}

void on_transform(camera_transform::Transform& camera) {
    auto& manager = client::feature::Manager::instance();
    const bool clip = manager.enabled<CameraClip>() != nullptr;
    const auto* roblox = manager.enabled<RobloxCamera>();
    const std::uintptr_t player = sdk::actor::local_player().address();
    if ((!clip && roblox == nullptr) || manager.enabled<Freecam>() != nullptr || player == 0 ||
        sdk::options::perspective() != kThirdPersonBehind) {
        camera_transform::set_clipping(false);
        return;
    }
    float state[6]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(sdk::Actor::from_address(player), sdk::entity::component::kStateVector,
                                                              sdk::entity::component::kStateVectorSize),
                                  state, 6))
        return;
    std::lock_guard lock(mutex);
    const auto now = Clock::now();
    if (state[3] != last_previous[0] || state[4] != last_previous[1] || state[5] != last_previous[2]) {
        std::copy(state + 3, state + 6, last_previous);
        ticked_at = now;
    }
    const float alpha = std::clamp(std::chrono::duration<float>(now - ticked_at) / kTick, 0.0F, 1.0F);
    float look[3]{};
    camera_transform::forward_of(camera.rotation, look);
    if (roblox != nullptr && orbiting.load()) {
        if (!orbit.active) {
            camera_transform::angles_of(camera.rotation, orbit.yaw, orbit.pitch);
            orbit.active = true;
        }
        orbit.yaw = std::remainder(orbit.yaw + orbit.turn_yaw, 360.0F);
        orbit.pitch = std::clamp(orbit.pitch + orbit.turn_pitch, -kMaxPitch, kMaxPitch);
        orbit.turn_yaw = orbit.turn_pitch = 0.0F;
    } else {
        orbit.active = false;
    }
    // the boom's pivot sits on the camera's own line of sight; the point there closest to this frame's eye is it,
    // which keeps any interpolation error along the line instead of shaking the view sideways
    float along = 0.0F;
    for (int axis = 0; axis < 3; ++axis) {
        const float eye = state[axis + 3] + (state[axis] - state[axis + 3]) * alpha;
        along += (eye - camera.position[axis]) * look[axis];
    }
    if (!std::isfinite(along) || along < 0.0F || along > 64.0F)
        return;
    float pivot[3];
    for (int axis = 0; axis < 3; ++axis)
        pivot[axis] = camera.position[axis] + look[axis] * along;
    if (orbit.active) {
        // from here on the boom hangs off the orbit's look instead of the player's
        const float yaw = orbit.yaw * kRadians;
        const float pitch = orbit.pitch * kRadians;
        look[0] = -std::sin(yaw) * std::cos(pitch);
        look[1] = -std::sin(pitch);
        look[2] = std::cos(yaw) * std::cos(pitch);
        float rotation[4];
        camera_transform::rotation_of(orbit.yaw, orbit.pitch, rotation);
        camera_transform::write_rotation(camera, rotation);
    }
    if (along > vanilla_radius && along < 12.0F)
        vanilla_radius = along;

    const float step = std::min(std::chrono::duration<float>(now - placed_at).count(), 0.1F);
    placed_at = now;
    float target = vanilla_radius;
    if (roblox != nullptr) {
        wanted = std::max(wanted, vanilla_radius);
        shown = shown <= 0.0F ? wanted : shown;
        shown = roblox->smooth() ? std::lerp(shown, wanted, -std::expm1(-step * kEaseRate)) : wanted;
        target = std::max(shown, vanilla_radius);
    }
    float distance = target;
    if (!clip) {
        const float back[3]{-look[0], -look[1], -look[2]};
        const float open = free_distance(player, pivot, back, target);
        distance = open < target ? std::max(open - kWallMargin, 0.3F) : target;
    }
    camera_transform::set_clipping(clip);
    float position[3];
    for (int axis = 0; axis < 3; ++axis)
        position[axis] = pivot[axis] - look[axis] * distance;
    camera_transform::write_position(camera, position);
}

// the wheel only belongs to the camera while playing in third person; the hotbar gets it back everywhere else
void on_turn(sdk::LocalPlayer local_player_ref, float* delta) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    const auto now = Clock::now();
    const float elapsed = std::min(std::chrono::duration<float>(now - turned_at).count(), 0.1F);
    turned_at = now;
    const auto* roblox = client::feature::Manager::instance().enabled<RobloxCamera>();
    const bool active = roblox != nullptr && player != 0 && sdk::options::perspective() == kThirdPersonBehind &&
        client::feature::Manager::instance().enabled<Freecam>() == nullptr && !rendering::is_menu_visible() &&
        rendering::is_game_cursor_locked();
    if (active != wheel_held) {
        platform::input::capture_wheel(active);
        wheel_held = active;
    }
    const bool orbit_now = active && orbit_wanted(*roblox);
    orbiting.store(orbit_now);
    const auto stop_steering = [&] {
        if (steering && player != 0)
            sdk::actor::clear_walk_input(player_actor);
        steering = false;
    };
    if (!orbit_now || roblox->orbit() != RobloxCamera::Orbit::always)
        stop_steering();
    if (!active)
        return;
    const float notches = platform::input::take_wheel();
    std::lock_guard lock(mutex);
    if (notches != 0.0F) {
        // wheel up pulls the camera in, like roblox
        wanted = std::max(std::max(wanted, vanilla_radius) - notches * roblox->scroll_step(), vanilla_radius);
    }
    if (!orbit_now || delta == nullptr)
        return;
    // the mouse turns the orbit, not the player; the turn delta runs opposite to pitch
    orbit.turn_pitch -= delta[0];
    orbit.turn_yaw += delta[1];
    delta[0] = 0.0F;
    delta[1] = 0.0F;
    if (roblox->orbit() != RobloxCamera::Orbit::always)
        return;
    // walking follows the camera and the player turns to face the way they walk
    const float forward = axis(platform::input::Action::forward, platform::input::Action::back);
    const float right = axis(platform::input::Action::right, platform::input::Action::left);
    sdk::actor::View view;
    if ((forward == 0.0F && right == 0.0F) || !sdk::actor::read_view(player_actor, view)) {
        stop_steering();
        return;
    }
    const float camera_yaw = orbit.yaw * kRadians;
    const float move[2]{-std::sin(camera_yaw) * forward - std::cos(camera_yaw) * right,
                        std::cos(camera_yaw) * forward - std::sin(camera_yaw) * right};
    const float player_yaw = view.yaw * kRadians;
    const float along = -move[0] * std::sin(player_yaw) + move[1] * std::cos(player_yaw);
    const float side = move[0] * std::cos(player_yaw) + move[1] * std::sin(player_yaw);
    steering = sdk::actor::set_move_direction(player_actor, side, along);
    const float facing = std::atan2(-move[0], move[1]) / kRadians;
    delta[1] = std::remainder(facing - view.yaw, 360.0F) * std::min(1.0F, elapsed * kFaceRate);
}

void install() {
    camera_transform::listen_transform(&on_transform);
    local_player::listen_turn(&on_turn);
}

void remove() {
    if (wheel_held)
        platform::input::capture_wheel(false);
    wheel_held = false;
    orbiting.store(false);
    camera_transform::set_clipping(false);
}

}

const Registration registration{install, nullptr, remove};

}
