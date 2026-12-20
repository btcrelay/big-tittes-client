#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/movement/speed/Speed.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/actor/Effects.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "engine/math/Angle.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <cmath>
#include <cstdint>

namespace bigtittes::engine::hook::impl::speed {
namespace {

using client::feature::impl::movement::Speed;

using namespace sdk::entity::component;
constexpr float kRadians = logic::kRadiansPerDegree;

// written every turn update, the game rebuilds horizontal motion from input each tick and would eat a slower write
void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto actor = local_player_ref.address();
    auto* speed = client::feature::Manager::instance().find<Speed>();
    if (speed == nullptr || !speed->is_enabled() || actor == 0) {
        return;
    }
    float input[2]{};
    float rotation[2]{};
    const std::uintptr_t vector = sdk::entity::find_component(player_actor, kStateVector, kStateVectorSize);
    if (vector == 0 || !sdk::actor::move_direction(player_actor, input) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player_actor, kActorRotation, kActorRotationSize), rotation,
                                  2)) {
        return;
    }
    const float strafe = input[0];
    const float forward = input[1];
    const float length = std::hypot(strafe, forward);
    if (length < 0.01F) {
        return;
    }
    // same convention as the game: yaw 0 faces +z, forward is (-sin, cos), left is (cos, sin)
    const float yaw = rotation[1] * kRadians;
    const float value = static_cast<float>(speed->speed()) / length;
    const float motion[2]{(strafe * std::cos(yaw) - forward * std::sin(yaw)) * value,
                          (strafe * std::sin(yaw) + forward * std::cos(yaw)) * value};
    sdk::entity::write_bytes(vector + kStateVectorDelta, &motion[0], sizeof(float));
    sdk::entity::write_bytes(vector + kStateVectorDelta + 2 * sizeof(float), &motion[1], sizeof(float));
    if (speed->bhop() && sdk::entity::has_component(player_actor, kOnGround)) {
        float jump = 0.42F;
        if (const auto boost = sdk::actor::effect(player_actor, sdk::actor::Effect::jump_boost)) {
            jump += static_cast<float>(boost->amplifier + 1) * 0.1F;
        }
        sdk::entity::write_bytes(vector + kStateVectorDelta + sizeof(float), &jump, sizeof(jump));
    }
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install, nullptr, nullptr};

}
