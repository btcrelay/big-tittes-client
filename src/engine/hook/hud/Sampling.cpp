#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/overlay/inventory/Inventory.hpp"
#include "modules/hud/reachDisplay/ReachDisplay.hpp"
#include "engine/hook/gameMode/Attack.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "engine/sdk/actor/Status.hpp"
#include "engine/math/Angle.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>

namespace bigtittes::engine::hook::impl::hud {
namespace {

using Clock = std::chrono::steady_clock;

using namespace sdk::entity::component;
constexpr auto kInterval = std::chrono::milliseconds(50);
constexpr double kRadians = logic::kDegreesPerRadian;
using sdk::actor::kEyeHeight;
constexpr float kHitboxBorder = 0.1F;

Clock::time_point published_at{};

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto actor = sdk::as_actor(local_player_ref);
    float live[2]{};
    if (actor &&
        sdk::entity::read_floats(sdk::entity::find_component(actor, kActorRotation, kActorRotationSize), live, 2)) {
        sdk::actor::publish_yaw(live[1]);
    }
    const auto now = Clock::now();
    if (now - published_at < kInterval) {
        return;
    }
    published_at = now;
    float position[3]{};
    float box[6]{};
    float rotation[2]{};
    sdk::actor::Status status;
    if (actor &&
        sdk::entity::read_floats(sdk::entity::find_component(actor, kStateVector, kStateVectorSize), position, 3) &&
        sdk::entity::read_floats(sdk::entity::find_component(actor, kShape, kShapeSize), box, 6) &&
        sdk::entity::read_floats(sdk::entity::find_component(actor, kActorRotation, kActorRotationSize), rotation, 2)) {
        status.valid = true;
        status.x = position[0];
        status.y = box[1];
        status.z = position[2];
        status.yaw = rotation[1];
        status.effects = sdk::actor::effects(actor);
        status.move_bits = sdk::actor::move_input(sdk::actor::move_input_state(actor));
        if (!sdk::actor::move_vector(actor, status.move)) {
            status.move[0] = status.move[1] = 0.0F;
        }
        for (int slot = 0; slot < static_cast<int>(status.armor.size()); ++slot) {
            (void)sdk::actor::armor_item(actor, slot, status.armor[static_cast<std::size_t>(slot)]);
        }
        auto* inventory = client::feature::Manager::instance().find<client::feature::impl::overlay::Inventory>();
        if (inventory != nullptr && inventory->is_enabled()) {
            status.has_inventory = true;
            for (int slot = 0; slot < static_cast<int>(status.inventory.size()); ++slot) {
                (void)sdk::actor::inventory_item(actor, slot, status.inventory[static_cast<std::size_t>(slot)]);
            }
        }
    }
    sdk::actor::publish_status(std::move(status));
}

bool intercept(const double origin[3], const double direction[3], const float low[3], const float high[3],
               double& distance) {
    double near = 0.0;
    double far = std::numeric_limits<double>::max();
    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(direction[axis]) < 1e-9) {
            if (origin[axis] < low[axis] || origin[axis] > high[axis]) {
                return false;
            }
            continue;
        }
        double first = (low[axis] - origin[axis]) / direction[axis];
        double second = (high[axis] - origin[axis]) / direction[axis];
        if (first > second) {
            std::swap(first, second);
        }
        near = std::max(near, first);
        far = std::min(far, second);
        if (near > far) {
            return false;
        }
    }
    distance = near;
    return true;
}

void on_attack(std::uintptr_t, std::uintptr_t target) {
    auto* display = client::feature::Manager::instance().find<client::feature::impl::overlay::ReachDisplay>();
    const auto player = sdk::as_actor(sdk::actor::local_player());
    if (display == nullptr || !display->is_enabled() || target == 0 || !player) {
        return;
    }
    float player_box[6]{};
    float target_box[6]{};
    float rotation[2]{};
    float position[3]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player, kShape, kShapeSize), player_box, 6) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player, kStateVector, kStateVectorSize), position, 3) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player, kActorRotation, kActorRotationSize), rotation,
                                  2) ||
        !sdk::entity::read_floats(sdk::entity::find_component(sdk::Actor::from_address(target), kShape, kShapeSize), target_box, 6)) {
        return;
    }
    const double eye[3]{position[0], player_box[1] + kEyeHeight, position[2]};
    const double pitch = rotation[0] / kRadians;
    const double yaw = rotation[1] / kRadians;
    const double direction[3]{-std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    const float low[3]{target_box[0] - kHitboxBorder, target_box[1] - kHitboxBorder, target_box[2] - kHitboxBorder};
    const float high[3]{target_box[3] + kHitboxBorder, target_box[4] + kHitboxBorder, target_box[5] + kHitboxBorder};
    double distance = 0.0;
    if (intercept(eye, direction, low, high, distance)) {
        display->note_reach(static_cast<float>(distance));
    }
}

void install() {
    local_player::listen_turn(&on_turn);
    game_mode::listen_attack(&on_attack);
}

void remove() {
    sdk::actor::publish_status({});
}

}

const Registration registration{install, nullptr, remove};

}
