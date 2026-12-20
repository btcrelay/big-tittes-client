#include "modules/movement/scaffold/Blatant.hpp"

#include "engine/math/Angle.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <algorithm>
#include <atomic>
#include <array>
#include <cmath>

namespace bigtittes::engine::logic::scaffold {
namespace {

constexpr double kLookahead = 3.0;
constexpr double kRetryMs = 250.0;
constexpr double kRadians = kDegreesPerRadian;
constexpr double kHeadMinDistance = 0.15;
constexpr double kWalkSpeed = 0.03;
constexpr double kHeadStep = 20.0;
// the server checks the look ray against the clicked face, so a block is only placed once the head is this close to it
constexpr double kAimTolerance = 10.0;
// closer than this horizontally the yaw towards the face swings wildly and barely changes the ray, so it isn't aimed
constexpr double kYawFreeDistance = 0.6;
constexpr std::uint32_t kHeadRotation = sdk::entity::type_hash("ActorHeadRotationComponent");
constexpr std::size_t kHeadRotationSize = 8;

struct Support {
    int x = 0;
    int y = 0;
    int z = 0;
    int face = -1;
};

struct State {
    bool placed = false;
    Support last;
    Timer retry;
    bool looking = false;
    bool has_target = false;
    Support look;
    float smoothed = 0.0F;
    float pitch = 0.0F;
    bool smoothed_valid = false;
};

State state;
std::atomic<std::uintptr_t> head_actor{0};
std::atomic<float> head_yaw{0.0F};
std::atomic<float> head_pitch{0.0F};

bool air(std::uintptr_t actor, int x, int y, int z) {
    return is_air(actor, x, y, z);
}

bool find_support(const sdk::actor::View& player, int x, int y, int z, Support& out) {
    struct Neighbor {
        int dx;
        int dy;
        int dz;
        int face;
    };
    std::array<Neighbor, 5> neighbors{{{-1, 0, 0, 5}, {1, 0, 0, 4}, {0, 0, -1, 3}, {0, 0, 1, 2}, {0, -1, 0, 1}}};
    const double motion_x = player.motion[0];
    const double motion_z = player.motion[2];
    std::stable_sort(neighbors.begin(), neighbors.begin() + 4, [&](const Neighbor& left, const Neighbor& right) {
        return left.dx * motion_x + left.dz * motion_z < right.dx * motion_x + right.dz * motion_z;
    });
    for (const Neighbor& neighbor : neighbors) {
        if (!air(player.actor.address(), x + neighbor.dx, y + neighbor.dy, z + neighbor.dz)) {
            out = {x + neighbor.dx, y + neighbor.dy, z + neighbor.dz, neighbor.face};
            return true;
        }
    }
    return false;
}

bool placement_target(const sdk::actor::View& player, Support& support) {
    const int y = static_cast<int>(placement_y(player));
    const int x = static_cast<int>(std::floor(player.x));
    const int z = static_cast<int>(std::floor(player.z));
    if (air(player.actor.address(), x, y, z)) {
        return find_support(player, x, y, z, support);
    }
    const int ahead_x = static_cast<int>(std::floor(player.x + player.motion[0] * kLookahead));
    const int ahead_z = static_cast<int>(std::floor(player.z + player.motion[2] * kLookahead));
    if ((ahead_x != x || ahead_z != z) && air(player.actor.address(), ahead_x, y, ahead_z)) {
        return find_support(player, ahead_x, y, ahead_z, support);
    }
    return false;
}

// yaw and pitch from the eye to the centre of the face being clicked, not the block that will appear beyond it;
// false when the face is nearly under the eye and only the pitch means anything
bool aim_at(const sdk::actor::View& player, const Support& support, float& yaw, float& pitch) {
    double point[3]{support.x + 0.5, support.y + 0.5, support.z + 0.5};
    switch (support.face) {
    case 0:
        point[1] -= 0.5;
        break;
    case 1:
        point[1] += 0.5;
        break;
    case 2:
        point[2] -= 0.5;
        break;
    case 3:
        point[2] += 0.5;
        break;
    case 4:
        point[0] -= 0.5;
        break;
    case 5:
        point[0] += 0.5;
        break;
    default:
        break;
    }
    const double dx = point[0] - player.x;
    const double dz = point[2] - player.z;
    const double flat = std::max(std::hypot(dx, dz), kHeadMinDistance);
    pitch = static_cast<float>(-std::atan2(point[1] - (player.y + 1.62), flat) * kRadians);
    if (std::hypot(dx, dz) < kYawFreeDistance) {
        return false;
    }
    yaw = static_cast<float>(std::atan2(-dx, dz) * kRadians);
    return true;
}

void ensure_block(const Scaffold& scaffold, const sdk::actor::View& player) {
    if (valid_block(scaffold, player.actor.address(), sdk::actor::selected_slot(player.actor)) || !scaffold.auto_switch()) {
        return;
    }
    const int slot = find_block_slot(scaffold, player.actor.address());
    if (slot != -1) {
        select_slot(player.actor.address(), slot);
    }
}

}

void blatant_frame(const sdk::actor::View& player) {
    if (!state.looking) {
        head_actor = 0;
        return;
    }
    const double speed = std::hypot(player.motion[0], player.motion[2]);
    float desired = speed > kWalkSpeed ? static_cast<float>(std::atan2(-player.motion[0], player.motion[2]) * kRadians)
                                       : player.yaw;
    const double point[3]{player.x + player.motion[0] * kLookahead, placement_y(player) + 0.5,
                          player.z + player.motion[2] * kLookahead};
    const double flat = std::max(std::hypot(point[0] - player.x, point[2] - player.z), kHeadMinDistance);
    float desired_pitch = static_cast<float>(-std::atan2(point[1] - (player.y + 1.62), flat) * kRadians);
    if (state.has_target) {
        aim_at(player, state.look, desired, desired_pitch);
    }
    if (!state.smoothed_valid) {
        state.pitch = player.pitch;
        state.smoothed = desired;
        state.smoothed_valid = true;
    }
    const float step = static_cast<float>(
        std::clamp(wrap_degrees(static_cast<double>(desired - state.smoothed)), -kHeadStep, kHeadStep));
    state.smoothed = static_cast<float>(wrap_degrees(static_cast<double>(state.smoothed + step)));
    state.pitch += static_cast<float>(std::clamp<double>(desired_pitch - state.pitch, -kHeadStep, kHeadStep));
    head_yaw = state.smoothed;
    head_pitch = state.pitch;
    head_actor = player.actor.address();
}

bool head_override(std::uintptr_t& actor, float& yaw, float& pitch) {
    actor = head_actor.load();
    yaw = head_yaw.load();
    pitch = head_pitch.load();
    return actor != 0;
}

void blatant_reset() {
    state = {};
    head_actor = 0;
}

void blatant_tick(const Scaffold& scaffold, const sdk::actor::View& player) {
    ensure_block(scaffold, player);
    Support support;
    state.looking = valid_block(scaffold, player.actor.address(), sdk::actor::selected_slot(player.actor));
    if (!state.looking) {
        state.has_target = false;
        state.smoothed_valid = false;
        return;
    }
    if (!placement_target(player, support)) {
        state.has_target = false;
        return;
    }
    state.has_target = true;
    state.look = support;
    if (state.placed && state.last.x == support.x && state.last.y == support.y && state.last.z == support.z &&
        state.last.face == support.face && !state.retry.passed(kRetryMs)) {
        return;
    }
    float yaw = 0.0F;
    float pitch = 0.0F;
    const bool aims_yaw = aim_at(player, support, yaw, pitch);
    if (!state.smoothed_valid ||
        (aims_yaw && std::abs(wrap_degrees(static_cast<double>(yaw - state.smoothed))) > kAimTolerance) ||
        std::abs(pitch - state.pitch) > kAimTolerance) {
        return;
    }
    if (build_block(player.actor.address(), support.x, support.y, support.z, support.face)) {
        state.placed = true;
        state.last = support;
        state.retry.reset();
    }
}

}
