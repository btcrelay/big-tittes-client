#include "engine/sdk/entity/Identifier.hpp"
#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/visual/trajectories/Trajectories.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/Flags.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"
#include "engine/math/Angle.hpp"
#include "rendering/world/View.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace bigtittes::engine::hook::impl::trajectories {
namespace {

using client::feature::impl::visual::Trajectories;
using Clock = std::chrono::steady_clock;

using namespace sdk::entity::component;
constexpr float kRadians = logic::kDegreesPerRadian;
constexpr double kLowestY = -128.0;
constexpr int kMaxSteps = 1000;
// the java bow counts its use down from 72000
constexpr int kUseDuration = 72000;
constexpr int kGhostUseTicks = 40;
constexpr double kEntityExpand = 0.3;

enum class Kind { none, arrow, thrown, potion };

struct Held {
    Kind kind = Kind::none;
    bool crossbow = false;
    bool charged = false;
};

bool was_using = false;
Clock::time_point using_since{};
bool entity_hit_last_frame = false;

Held held_projectile(sdk::Actor player) {
    sdk::actor::HeldItem item;
    if (!sdk::actor::held_item(player, item) || item.name.empty() || item.count == 0) {
        return {};
    }
    const std::string_view name = item.name;
    if (name == "bow") {
        return {Kind::arrow};
    }
    if (name == "crossbow") {
        return {Kind::arrow, true, sdk::actor::slot_has_tag(player, sdk::actor::selected_slot(player), "chargedItem")};
    }
    if (name == "snowball" || name == "ender_pearl" || name == "egg") {
        return {Kind::thrown};
    }
    if (name == "splash_potion" || name == "lingering_potion") {
        return {Kind::potion};
    }
    return {};
}

bool using_item(sdk::Actor player) {
    return sdk::actor::has_flag(player, sdk::actor::flag::using_item);
}

struct BlockHit {
    double point[3]{};
    // the axis whose face the segment entered through: 0 x, 1 y, 2 z
    int axis = 1;
};

// the first solid block the segment passes into, walking the cells it crosses
std::optional<BlockHit> trace_blocks(std::uintptr_t player, const double* from, const double* to) {
    double direction[3]{};
    for (int axis = 0; axis < 3; ++axis) {
        direction[axis] = to[axis] - from[axis];
    }
    int cell[3]{};
    int step[3]{};
    double next[3]{};
    double delta[3]{};
    for (int axis = 0; axis < 3; ++axis) {
        cell[axis] = static_cast<int>(std::floor(from[axis]));
        if (direction[axis] > 0.0) {
            step[axis] = 1;
            delta[axis] = 1.0 / direction[axis];
            next[axis] = (cell[axis] + 1 - from[axis]) * delta[axis];
        } else if (direction[axis] < 0.0) {
            step[axis] = -1;
            delta[axis] = -1.0 / direction[axis];
            next[axis] = (from[axis] - cell[axis]) * delta[axis];
        } else {
            next[axis] = delta[axis] = std::numeric_limits<double>::infinity();
        }
    }
    if (sdk::world::solid_at(sdk::LocalPlayer::from_address(player), cell[0], cell[1], cell[2])) {
        return BlockHit{{from[0], from[1], from[2]}, 1};
    }
    while (true) {
        int axis = 0;
        if (next[1] < next[axis]) {
            axis = 1;
        }
        if (next[2] < next[axis]) {
            axis = 2;
        }
        const double travelled = next[axis];
        if (travelled > 1.0) {
            return std::nullopt;
        }
        cell[axis] += step[axis];
        next[axis] += delta[axis];
        if (sdk::world::solid_at(sdk::LocalPlayer::from_address(player), cell[0], cell[1], cell[2])) {
            BlockHit hit;
            for (int index = 0; index < 3; ++index) {
                hit.point[index] = from[index] + direction[index] * travelled;
            }
            hit.axis = axis;
            return hit;
        }
    }
}

// where the segment enters the box, as a fraction along it
std::optional<double> intercept(const double* from, const double* to, const float* low, const float* high) {
    double enter = 0.0;
    double leave = 1.0;
    for (int axis = 0; axis < 3; ++axis) {
        const double direction = to[axis] - from[axis];
        const double minimum = low[axis] - kEntityExpand;
        const double maximum = high[axis] + kEntityExpand;
        if (std::abs(direction) < 1.0e-9) {
            if (from[axis] < minimum || from[axis] > maximum) {
                return std::nullopt;
            }
            continue;
        }
        double first = (minimum - from[axis]) / direction;
        double second = (maximum - from[axis]) / direction;
        if (first > second) {
            std::swap(first, second);
        }
        enter = std::max(enter, first);
        leave = std::min(leave, second);
        if (enter > leave) {
            return std::nullopt;
        }
    }
    return enter;
}

Trajectories::Shown trace(const Trajectories& trajectories, std::uintptr_t player) {
    const auto player_ref = sdk::Actor::from_address(player);
    Trajectories::Shown shown;
    const Held held = held_projectile(player_ref);
    const bool using_now = using_item(player_ref);
    if (using_now && !was_using) {
        using_since = Clock::now();
    }
    was_using = using_now;
    if (held.kind == Kind::none) {
        return shown;
    }
    const bool bow = held.kind == Kind::arrow;
    const bool drawing = bow && using_now;
    if (held.crossbow && !trajectories.ghost_bow_charge() && !held.charged) {
        return shown;
    }
    if (!(trajectories.ghost_bow_charge() || drawing || !bow || (held.crossbow && held.charged))) {
        return shown;
    }
    int use_ticks = kGhostUseTicks;
    if (drawing || (held.crossbow && held.charged)) {
        const auto drawn = drawing
            ? std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - using_since).count() / 50
            : 0;
        use_ticks = kUseDuration - static_cast<int>(drawn);
        if (!drawing) {
            use_ticks = 0;
        }
    }
    const int charge_ticks = kUseDuration - use_ticks;
    float power = static_cast<float>(charge_ticks) / 20.0F;
    power = (power * power + power * 2.0F) / 3.0F;
    if (power < 0.1F) {
        return shown;
    }
    power = std::min(power, 1.0F);

    float vector[6]{};
    float rotation[2]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player_ref, kStateVector, kStateVectorSize), vector, 6) ||
        !sdk::entity::read_floats(
            sdk::entity::find_component(player_ref, sdk::entity::type_hash("ActorRotationComponent"), 16), rotation, 2)) {
        return shown;
    }
    // from the eye where the frame draws it
    const float partial = rendering::world::partial_tick();
    double position[3]{};
    for (int axis = 0; axis < 3; ++axis) {
        position[axis] = vector[axis + 3] + (vector[axis] - vector[axis + 3]) * partial;
    }
    const double pitch = rotation[0] / kRadians;
    const double yaw = rotation[1] / kRadians;
    double motion[3]{-std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    const double speed = (bow ? power * 2.0 : 1.0) * 1.5;
    for (double& axis : motion) {
        axis *= speed;
    }
    const double gravity = bow || held.kind == Kind::potion ? 0.05 : 0.03;

    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player, targets);
    const std::uint32_t self = sdk::entity::identifier_or(sdk::Actor::from_address(player), {}).raw;
    const bool hit_before = entity_hit_last_frame;
    entity_hit_last_frame = false;
    bool collided = false;
    for (int step = 0; step < kMaxSteps && !collided; ++step) {
        const double end[3]{position[0] + motion[0], position[1] + motion[1], position[2] + motion[2]};
        double stop = 1.0;
        if (const auto block = trace_blocks(player, position, end)) {
            collided = true;
            shown.hit = true;
            shown.plane = block->axis == 2 ? Trajectories::Plane::xy
                : block->axis == 0         ? Trajectories::Plane::yz
                                           : Trajectories::Plane::xz;
            const double length = std::hypot(end[0] - position[0], end[1] - position[1], end[2] - position[2]);
            stop = length > 0.0 ? std::hypot(block->point[0] - position[0], block->point[1] - position[1],
                                             block->point[2] - position[2]) /
                    length
                                : 0.0;
        }
        for (std::size_t index = 0; index < count; ++index) {
            if (targets[index].identifier == self) {
                continue;
            }
            const auto entered = intercept(position, end, targets[index].low, targets[index].high);
            if (!entered || *entered > stop) {
                continue;
            }
            stop = *entered;
            collided = true;
            shown.hit = true;
            shown.hit_entity = true;
            entity_hit_last_frame = true;
            // the cross lies on the box face closest to where it went in
            const double point[3]{position[0] + motion[0] * stop, position[1] + motion[1] * stop,
                                  position[2] + motion[2] * stop};
            double face[3]{};
            for (int axis = 0; axis < 3; ++axis) {
                face[axis] = std::min(std::abs(point[axis] - (targets[index].low[axis] - kEntityExpand)),
                                      std::abs(point[axis] - (targets[index].high[axis] + kEntityExpand)));
            }
            const double nearest = std::min(face[1], std::min(face[0], face[2]));
            shown.plane = nearest == face[0] ? Trajectories::Plane::yz
                : nearest == face[2]         ? Trajectories::Plane::xy
                                             : Trajectories::Plane::xz;
        }
        for (int axis = 0; axis < 3; ++axis) {
            position[axis] += motion[axis] * (collided ? stop : 1.0);
        }
        shown.points.push_back(
            {static_cast<float>(position[0]), static_cast<float>(position[1]), static_cast<float>(position[2])});
        for (double& axis : motion) {
            axis *= 0.99;
        }
        motion[1] -= gravity;
        if (position[1] < kLowestY) {
            break;
        }
    }
    shown.entity_hit_last_frame = hit_before;
    shown.valid = true;
    return shown;
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    auto* trajectories = client::feature::Manager::instance().find<Trajectories>();
    if (trajectories == nullptr || !trajectories->is_enabled() || player == 0) {
        return;
    }
    trajectories->publish(trace(*trajectories, player));
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install, nullptr, nullptr};

}
