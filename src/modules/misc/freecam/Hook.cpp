#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/freecam/Freecam.hpp"
#include "engine/hook/camera/Transform.hpp"
#include "engine/hook/firstPerson/View.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "engine/sdk/actor/Movement.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "platform/Input.hpp"
#include "engine/math/Angle.hpp"
#include "rendering/Overlay.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>

namespace bigtittes::engine::hook::impl::freecam {
namespace {

using client::feature::impl::misc::Freecam;
using Clock = std::chrono::steady_clock;
using platform::input::Action;

constexpr float kDegrees = logic::kRadiansPerDegree;
constexpr float kMaxPitch = 89.9F;
// how fast the flight speed eases toward the keys, per second
constexpr float kResponse = 12.0F;
constexpr double kMaxStep = 0.1;
// the game's own camera jumping this far in a frame means a teleport, respawn or world change
constexpr float kJumpSquared = 32.0F * 32.0F;
constexpr int kThirdPersonBehind = 1;
using Camera = camera_transform::Transform;

struct State {
    bool active = false;
    std::uint32_t identifier = sdk::entity::kNoEntity;
    float yaw = 0.0F;
    float pitch = 0.0F;
    float position[3]{};
    float velocity[3]{};
    float game_position[3]{};
    float turn_yaw = 0.0F;
    float turn_pitch = 0.0F;
    Clock::time_point stepped_at{};
};

Detour inside_block_hook;
Detour player_model_hook;
Detour perspective_hook;
std::mutex state_mutex;
State state;
std::atomic_bool flying{false};

Freecam* module() {
    return client::feature::Manager::instance().enabled<Freecam>();
}

using camera_transform::angles_of;
using camera_transform::rotation_of;

float axis(Action positive, Action negative) {
    return (platform::input::held(positive) ? 1.0F : 0.0F) - (platform::input::held(negative) ? 1.0F : 0.0F);
}

void stop() {
    state.active = false;
    flying = false;
    first_person::set_hidden(false);
}

// false once the game's camera went somewhere else (teleport, respawn, world change): freecam ends there
bool fly(const Freecam& freecam, const Camera& camera) {
    const auto now = Clock::now();
    if (!state.active) {
        state = {};
        angles_of(camera.rotation, state.yaw, state.pitch);
        std::copy(camera.position, camera.position + 3, state.position);
        std::copy(camera.position, camera.position + 3, state.game_position);
        state.identifier = camera.identifier;
        state.stepped_at = now;
        state.active = true;
        flying = true;
        first_person::set_hidden(true);
    }
    float jump = 0.0F;
    for (int i = 0; i < 3; ++i) {
        jump += (camera.position[i] - state.game_position[i]) * (camera.position[i] - state.game_position[i]);
    }
    std::copy(camera.position, camera.position + 3, state.game_position);
    if (camera.identifier != state.identifier || jump > kJumpSquared) {
        return false;
    }
    const float step =
        static_cast<float>(std::clamp(std::chrono::duration<double>(now - state.stepped_at).count(), 0.0, kMaxStep));
    state.stepped_at = now;
    state.yaw = std::remainder(state.yaw + state.turn_yaw, 360.0F);
    state.pitch = std::clamp(state.pitch + state.turn_pitch, -kMaxPitch, kMaxPitch);
    state.turn_yaw = 0.0F;
    state.turn_pitch = 0.0F;

    float target[3]{};
    if (!rendering::is_menu_visible() && rendering::is_game_cursor_locked()) {
        const float forward = axis(Action::forward, Action::back);
        const float right = axis(Action::right, Action::left);
        const float up = axis(Action::jump, Action::sneak);
        const float sy = std::sin(state.yaw * kDegrees);
        const float cy = std::cos(state.yaw * kDegrees);
        const float sp = std::sin(state.pitch * kDegrees);
        const float cp = std::cos(state.pitch * kDegrees);
        // forward follows the look, pitch included, like flying in spectator
        const float along[3]{-sy * cp * forward - cy * right, -sp * forward, cy * cp * forward - sy * right};
        const float length = std::sqrt(along[0] * along[0] + along[1] * along[1] + along[2] * along[2]);
        if (length > 0.0001F) {
            for (int i = 0; i < 3; ++i) {
                target[i] = along[i] / length * freecam.horizontal_speed();
            }
        }
        target[1] += up * freecam.vertical_speed();
    }
    const float blend = 1.0F - std::exp(-kResponse * step);
    for (int i = 0; i < 3; ++i) {
        state.velocity[i] += (target[i] - state.velocity[i]) * blend;
        state.position[i] += state.velocity[i] * step;
    }
    float rotation[4]{};
    rotation_of(state.yaw, state.pitch, rotation);
    camera_transform::write_rotation(camera, rotation);
    camera_transform::write_position(camera, state.position);
    return true;
}

// after the game built this frame's camera transforms: the active camera gets the free camera's look and eye instead
void on_transform(Camera& camera) {
    Freecam* freecam = module();
    std::lock_guard lock(state_mutex);
    if (freecam == nullptr) {
        if (state.active) {
            stop();
        }
        return;
    }
    if (!fly(*freecam, camera)) {
        stop();
        freecam->set_enabled(false);
    }
}

// the player keeps still: no walking, jumping or sneaking, and the mouse turns the free camera instead of the head
void on_turn(sdk::LocalPlayer local_player_ref, float* delta) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    if (!flying.load() || module() == nullptr) {
        return;
    }
    sdk::actor::clear_walk_input(player_actor);
    sdk::actor::set_move_input(sdk::actor::move_input_state(player_actor),
                               sdk::actor::move_jump | sdk::actor::move_jump_pressed | sdk::actor::move_sneak |
                                   sdk::actor::move_sneak_pressed,
                               false);
    if (delta == nullptr) {
        return;
    }
    {
        std::lock_guard lock(state_mutex);
        // the turn delta runs opposite to pitch: adding to it looks up
        state.turn_pitch -= delta[0];
        state.turn_yaw += delta[1];
    }
    delta[0] = 0.0F;
    delta[1] = 0.0F;
}

// no in-wall overlay while the camera flies through blocks, or CameraClip parks it in a wall
bool on_inside_block(void* camera) {
    return !flying.load() && !camera_transform::clipping() && inside_block_hook.call<bool>(camera);
}

// the body the player left behind stays visible
bool on_player_model(void* client) {
    return flying.load() || player_model_hook.call<bool>(client);
}

int on_perspective(void* options) {
    const int perspective = perspective_hook.call<int>(options);
    return flying.load() ? kThirdPersonBehind : perspective;
}

template <typename Function>
void attach(Detour& hook, std::uintptr_t offset, Function* replacement) {
    if (hook) {
        hook.enable();
    } else if (auto* site = memory::resolve<void>(offset)) {
        hook.attach(site, reinterpret_cast<void*>(replacement));
    }
}

void install() {
    if constexpr (layout::DebugCamera::TransformSize == 0) {
        return;
    }
    camera_transform::listen_transform(&on_transform);
    attach(inside_block_hook, offsets::Camera::InsideBlock, &on_inside_block);
    attach(player_model_hook, offsets::ClientInstance::ShowsPlayerModel, &on_player_model);
    attach(perspective_hook, offsets::Options::GetPerspective, &on_perspective);
    local_player::listen_turn(&on_turn);
}

void remove() {
    for (Detour* hook : {&inside_block_hook, &player_model_hook, &perspective_hook}) {
        if (*hook) {
            hook->disable();
        }
    }
    std::lock_guard lock(state_mutex);
    stop();
}

}

const Registration registration{install, nullptr, remove};

}
