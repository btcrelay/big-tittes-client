#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "modules/Manager.hpp"
#include "modules/movement/safeWalk/SafeWalk.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/actor/Flags.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "engine/sdk/actor/Movement.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"
#include "rendering/Overlay.hpp"
#include "platform/Input.hpp"
#include "engine/math/Angle.hpp"

#include <cmath>
#include <cstdint>
#include <string>

namespace bigtittes::engine::hook::impl::safe_walk {
namespace {

using client::feature::impl::movement::SafeWalk;

using namespace sdk::entity::component;
constexpr float kLookahead = 2.0F;
constexpr float kShrink = 0.05F;

std::uintptr_t forced_state = 0;

bool leaving_ground(sdk::Actor actor, float margin, int depth, float (&motion)[3]) {
    float box[6]{};
    const std::uintptr_t state = sdk::entity::find_component(actor, kStateVector, kStateVectorSize);
    if (state == 0 || !sdk::entity::read_floats(state + kStateVectorDelta, motion, 3) ||
        !sdk::entity::read_floats(sdk::entity::find_component(actor, kShape, kShapeSize), box, 6)) {
        return false;
    }
    if (std::hypot(motion[0], motion[2]) < 1.0e-3F) {
        return false;
    }
    const float min_x = box[0] + margin + motion[0] * kLookahead;
    const float max_x = box[3] - margin + motion[0] * kLookahead;
    const float min_z = box[2] + margin + motion[2] * kLookahead;
    const float max_z = box[5] - margin + motion[2] * kLookahead;
    const int y = static_cast<int>(std::floor(box[1] - 0.5F));
    for (int x = static_cast<int>(std::floor(min_x)); x <= static_cast<int>(std::floor(max_x)); ++x) {
        for (int z = static_cast<int>(std::floor(min_z)); z <= static_cast<int>(std::floor(max_z)); ++z) {
            for (int drop = 0; drop < depth; ++drop) {
                if (sdk::world::solid_or_unknown_at(sdk::LocalPlayer::from_address(actor.address()), x, y - drop, z)) {
                    return false;
                }
            }
        }
    }
    return true;
}

void release() {
    if (forced_state != 0) {
        if (!platform::input::held(platform::input::Action::sneak)) {
            sdk::actor::set_move_input(forced_state, sdk::actor::move_sneak | sdk::actor::move_sneak_pressed, false);
        }
        forced_state = 0;
    }
}

bool counter_step(sdk::Actor actor, const float* motion) {
    sdk::actor::View view;
    if (!sdk::actor::read_view(actor, view)) {
        return false;
    }
    const float yaw = view.yaw / logic::kDegreesPerRadian;
    const float left = -motion[0] * std::cos(yaw) - motion[2] * std::sin(yaw);
    const float forward = motion[0] * std::sin(yaw) - motion[2] * std::cos(yaw);
    return sdk::actor::set_move_direction(actor, left, forward);
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    auto* safe_walk = client::feature::Manager::instance().find<SafeWalk>();
    const std::uintptr_t actor = player;
    const std::uintptr_t state = sdk::actor::move_input_state(sdk::Actor::from_address(actor));
    if (forced_state != state) {
        forced_state = 0;
    }
    if (safe_walk == nullptr || !safe_walk->is_enabled() || state == 0 || rendering::is_menu_visible() ||
        !sdk::entity::has_component(sdk::Actor::from_address(actor), kOnGround) || sdk::actor::is_flying()) {
        release();
        return;
    }
    const std::uint32_t raw = sdk::actor::move_input(state);
    if (forced_state == 0 && (raw & sdk::actor::move_sneak) != 0) {
        return;
    }
    const bool strafing = (raw & (sdk::actor::move_left | sdk::actor::move_right)) != 0;
    const bool forward_only = (raw & sdk::actor::move_forward) != 0 && (raw & sdk::actor::move_back) == 0 && !strafing;
    const bool legit = safe_walk->legit();
    if (!legit && safe_walk->direction_check() && !sdk::actor::has_flag(sdk::Actor::from_address(actor), sdk::actor::flag::sneaking) &&
        forward_only) {
        release();
        return;
    }
    float motion[3]{};
    if (leaving_ground(sdk::Actor::from_address(actor), legit ? safe_walk->margin() : kShrink, legit ? safe_walk->minimum_drop() : 1, motion)) {
        if (legit && safe_walk->jump_protection()) {
            sdk::actor::set_move_input(state, sdk::actor::move_jump | sdk::actor::move_jump_pressed, false);
        }
        if (legit && safe_walk->counter_motion() && counter_step(sdk::Actor::from_address(actor), motion)) {
            release();
            return;
        }
        if (legit && !safe_walk->sneak_fallback()) {
            release();
            sdk::actor::clear_walk_input(sdk::Actor::from_address(actor));
            return;
        }
        if ((raw & sdk::actor::move_sneak) == 0) {
            sdk::actor::set_move_input(state, sdk::actor::move_sneak | sdk::actor::move_sneak_pressed, true);
        }
        forced_state = state;
        return;
    }
    release();
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install, nullptr, release};

}
