#include "engine/sdk/entity/Identifier.hpp"
#include "modules/visual/chams/Inside.hpp"

#include "engine/hook/Manager.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "modules/Manager.hpp"
#include "modules/visual/chams/Chams.hpp"
#include "rendering/world/Humanoid.hpp"
#include "rendering/world/View.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>

namespace bigtittes::engine::hook::impl::chams::inside {
namespace {

using client::feature::impl::visual::Chams;
using Clock = std::chrono::steady_clock;

constexpr int kNebula = 2;
constexpr float kFadeSeconds = 0.18F;

std::atomic<float> strength{0.0F};
constexpr std::uint32_t kHeadRotation = sdk::entity::type_hash("ActorHeadRotationComponent");
constexpr std::uint32_t kBodyRotation = sdk::entity::type_hash("MobBodyRotationComponent");
constexpr std::size_t kYawSize = 8;

std::mutex part_mutex;
Part part;

rendering::world::humanoid::Pose pose_of(sdk::Actor player, std::uint32_t identifier) {
    rendering::world::humanoid::Pose pose;
    float rotation[2]{};
    float yaw = 0.0F;
    using sdk::entity::find_component;
    if (sdk::entity::read_floats(find_component(player, identifier, sdk::entity::component::kActorRotation,
                                                sdk::entity::component::kActorRotationSize),
                                 rotation, 2)) {
        pose.pitch = rotation[0];
        pose.head_yaw = pose.body_yaw = rotation[1];
    }
    if (sdk::entity::read_floats(find_component(player, identifier, kHeadRotation, kYawSize), &yaw, 1))
        pose.head_yaw = yaw;
    if (sdk::entity::read_floats(find_component(player, identifier, kBodyRotation, kYawSize), &yaw, 1))
        pose.body_yaw = yaw;
    return pose;
}

// corner bit 0 is the cube's x, bit 1 y, bit 2 z, so corners 1, 2 and 4 sit one edge away from corner 0
bool inside_part(const float (*corners)[3], const float* eye, Part& out) {
    for (int axis = 0; axis < 3; ++axis) {
        float edge[3]{};
        for (int k = 0; k < 3; ++k)
            edge[k] = corners[1 << axis][k] - corners[0][k];
        const float length = std::sqrt(edge[0] * edge[0] + edge[1] * edge[1] + edge[2] * edge[2]);
        if (length < 1.0e-4F)
            return false;
        for (int k = 0; k < 3; ++k)
            out.axes[axis][k] = edge[k] / length;
        out.half[axis] = length * 0.5F;
    }
    for (int k = 0; k < 3; ++k)
        out.center[k] = (corners[0][k] + corners[7][k]) * 0.5F;
    for (int axis = 0; axis < 3; ++axis) {
        float local = 0.0F;
        for (int k = 0; k < 3; ++k)
            local += (eye[k] - out.center[k]) * out.axes[axis][k];
        if (std::abs(local) >= out.half[axis])
            return false;
    }
    return true;
}
Clock::time_point last_turn{};

bool camera_inside(std::uintptr_t player) {
    const auto eye = rendering::world::latest_camera_eye(sdk::LocalPlayer::from_address(player));
    if (!eye)
        return false;
    const auto self = sdk::entity::identifier_or(sdk::Actor::from_address(player), {}).raw;
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player, targets);
    for (std::size_t index = 0; index < count; ++index) {
        const auto& target = targets[index];
        if (!target.player || target.identifier == self)
            continue;
        bool near = true;
        for (int axis = 0; axis < 3; ++axis)
            near &= eye->position[axis] > target.low[axis] - 0.3F && eye->position[axis] < target.high[axis] + 0.3F;
        if (!near)
            continue;
        const auto pose = pose_of(sdk::Actor::from_address(player), target.identifier);
        float origin[3]{};
        float scale = 0.0F;
        rendering::world::humanoid::frame(target.low, target.high, origin, scale);
        for (int part_index = 0; part_index < rendering::world::humanoid::parts; ++part_index) {
            float corners[8][3]{};
            rendering::world::humanoid::corners(pose, origin, scale, part_index, corners);
            Part found;
            if (inside_part(corners, eye->position.data(), found)) {
                std::lock_guard lock(part_mutex);
                part = found;
                return true;
            }
        }
    }
    return false;
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    const auto now = Clock::now();
    const float elapsed = last_turn == Clock::time_point{}
        ? 0.0F
        : std::min(std::chrono::duration<float>(now - last_turn).count(), 0.1F);
    last_turn = now;
    const auto* chams = client::feature::Manager::instance().find<Chams>();
    const auto style = chams ? chams->style() : Chams::Style{};
    const bool wanted = style.enabled && style.material == kNebula && player != 0 && camera_inside(player);
    const float step = elapsed / kFadeSeconds;
    const float current = strength.load(std::memory_order_relaxed);
    strength.store(std::clamp(current + (wanted ? step : -step), 0.0F, 1.0F), std::memory_order_relaxed);
}

void install() {
    local_player::listen_turn(&on_turn);
}

void remove() {
    strength.store(0.0F, std::memory_order_relaxed);
    last_turn = {};
}

}

Part nebula_part() {
    std::lock_guard lock(part_mutex);
    return part;
}

float nebula_strength() {
    return strength.load(std::memory_order_relaxed);
}

const Registration registration{install, nullptr, remove};

}
