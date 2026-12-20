#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/movement/airJump/AirJump.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/actor/Effects.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "platform/Input.hpp"
#include "rendering/Overlay.hpp"

#include <cstdint>

namespace bigtittes::engine::hook::impl::air_jump {
namespace {

using client::feature::impl::movement::AirJump;
using platform::input::Action;

using namespace sdk::entity::component;

// vanilla jump velocity, and what each Jump Boost level adds
constexpr float kJumpVelocity = 0.42F;
constexpr float kJumpBoostPerLevel = 0.1F;

bool jump_was_held = false;

// every press of jump off the ground is a fresh vanilla jump: the vertical motion is set like the ground jump sets it
void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    auto* air_jump = client::feature::Manager::instance().find<AirJump>();
    const bool held = platform::input::held(Action::jump);
    const bool pressed = held && !jump_was_held;
    jump_was_held = held;
    if (air_jump == nullptr || !air_jump->is_enabled() || !local_player_ref || !pressed || rendering::is_menu_visible() ||
        !rendering::is_game_cursor_locked() || sdk::entity::has_component(player_actor, kOnGround)) {
        return;
    }
    const std::uintptr_t vector = sdk::entity::find_component(player_actor, kStateVector, kStateVectorSize);
    float motion[3]{};
    if (vector == 0 || !sdk::entity::read_floats(vector + kStateVectorDelta, motion, 3)) {
        return;
    }
    motion[1] = kJumpVelocity;
    if (const auto boost = sdk::actor::effect(player_actor, sdk::actor::Effect::jump_boost)) {
        motion[1] += kJumpBoostPerLevel * static_cast<float>(boost->amplifier + 1);
    }
    sdk::entity::write_bytes(vector + kStateVectorDelta, motion, sizeof(motion));
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install, nullptr, nullptr};

}
