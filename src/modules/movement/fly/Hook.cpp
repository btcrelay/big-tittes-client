#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/movement/fly/Fly.hpp"
#include "engine/hook/authInput/AuthInput.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/actor/Effects.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/math/Angle.hpp"
#include "platform/Input.hpp"
#include "rendering/Overlay.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace bigtittes::engine::hook::impl::fly {
namespace {

using client::feature::impl::movement::Fly;
using platform::input::Action;

using namespace sdk::entity::component;
constexpr float kRadians = logic::kRadiansPerDegree;
constexpr double kBaseMoveSpeed = 0.2873;
constexpr std::uint64_t kVerticalCollision = 1ULL << 50;

Fly* motion_fly() {
    auto* fly = client::feature::Manager::instance().find<Fly>();
    return fly != nullptr && fly->is_enabled() && !fly->bds() ? fly : nullptr;
}

double base_move_speed(sdk::Actor actor) {
    double speed = kBaseMoveSpeed;
    if (const auto boost = sdk::actor::effect(actor, sdk::actor::Effect::speed)) {
        speed *= 1.0 + 0.2 * static_cast<double>(boost->amplifier + 1);
    }
    return speed;
}

// the reference's move: diagonals turn the yaw by 45 degrees and run at full forward speed, no input stops dead.
// yaw 0 faces +z, so forward is (-sin, cos) and strafe (left) is (cos, sin) like its yaw + 90 maths
void horizontal(float yaw_degrees, float forward, float strafe, double speed, float& x, float& z) {
    if (forward == 0.0F && strafe == 0.0F) {
        x = z = 0.0F;
        return;
    }
    if (forward != 0.0F) {
        if (strafe > 0.0F) {
            yaw_degrees += forward > 0.0F ? -45.0F : 45.0F;
        } else if (strafe < 0.0F) {
            yaw_degrees += forward > 0.0F ? 45.0F : -45.0F;
        }
        strafe = 0.0F;
        forward = forward > 0.0F ? 1.0F : -1.0F;
    }
    const float yaw = yaw_degrees * kRadians;
    x = static_cast<float>(forward * speed * -std::sin(yaw) + strafe * speed * std::cos(yaw));
    z = static_cast<float>(forward * speed * std::cos(yaw) + strafe * speed * std::sin(yaw));
}

bool menu_open() {
    return rendering::is_menu_visible() || !rendering::is_game_cursor_locked();
}

void hold_altitude(std::uintptr_t vector) {
    constexpr float zero = 0.0F;
    if (vector != 0)
        sdk::entity::write_bytes(vector + kStateVectorDelta + sizeof(float), &zero, sizeof(zero));
}

// written every turn update like speed: the game rebuilds motion from input each tick
void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto actor = local_player_ref.address();
    Fly* fly = motion_fly();
    if (fly == nullptr || actor == 0) {
        return;
    }
    const std::uintptr_t vector = sdk::entity::find_component(player_actor, kStateVector, kStateVectorSize);
    if (menu_open()) {
        hold_altitude(vector);
        return;
    }
    float rotation[2]{};
    float input[2]{};
    if (vector == 0 ||
        !sdk::entity::read_floats(sdk::entity::find_component(player_actor, kActorRotation, kActorRotationSize), rotation,
                                  2) ||
        !sdk::actor::move_direction(player_actor, input)) {
        return;
    }
    const double vertical = fly->vertical_speed();
    const float y = platform::input::held(Action::jump) ? static_cast<float>(vertical)
        : platform::input::held(Action::sneak)          ? -static_cast<float>(vertical)
                                                        : 0.0F;
    float motion[3]{0.0F, y, 0.0F};
    horizontal(rotation[1], input[1], input[0], std::max(fly->speed(), base_move_speed(player_actor)), motion[0], motion[2]);
    sdk::entity::write_bytes(vector + kStateVectorDelta, motion, sizeof(motion));
}

// the reference tells the server it's never on the ground while flying
void on_write(std::uintptr_t packet) {
    if (motion_fly() == nullptr) {
        return;
    }
    // Screens can suspend turn updates while the world keeps ticking.
    if (local_player::on_game_thread() && menu_open()) {
        if (const auto actor = sdk::actor::local_player().address())
            hold_altitude(sdk::entity::find_component(sdk::Actor::from_address(actor), kStateVector, kStateVectorSize));
    }
    std::uint64_t input = 0;
    if (sdk::entity::read_bytes(packet + auth_input::input_data, &input, sizeof(input))) {
        input &= ~kVerticalCollision;
        sdk::entity::write_bytes(packet + auth_input::input_data, &input, sizeof(input));
    }
}

void install() {
    local_player::listen_turn(&on_turn);
    auth_input::listen_write(&on_write);
}

}

const Registration registration{install, nullptr, nullptr};

}
