#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/freecam/Freecam.hpp"
#include "modules/misc/parkour/Parkour.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"
#include "engine/math/Angle.hpp"
#include "platform/Input.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>

namespace bigtittes::engine::hook::impl::parkour {
namespace {

using client::feature::impl::misc::Freecam;
using client::feature::impl::misc::Parkour;
using Clock = std::chrono::steady_clock;

using namespace sdk::entity::component;
constexpr double kTickMs = 50.0;
constexpr float kRadians = logic::kRadiansPerDegree;
constexpr float kDrop = 0.1F;
constexpr float kAhead = 1.0F;
// the box edges sit exactly on block borders while standing, without this they count the neighbour cell too
constexpr float kEdge = 1.0e-4F;

struct State {
    bool pending = false;
    std::uintptr_t jump_state = 0;
    Clock::time_point ticked_at{};
};

State state;

template <typename Module>
bool enabled() {
    auto* module = client::feature::Manager::instance().find<Module>();
    return module != nullptr && module->is_enabled();
}

// any solid block inside the player box lowered by 0.1 and pushed along x/z
bool collides(std::uintptr_t actor, const float* box, float dx, float dz) {
    const int min_x = static_cast<int>(std::floor(box[0] + dx + kEdge));
    const int max_x = static_cast<int>(std::floor(box[3] + dx - kEdge));
    const int min_y = static_cast<int>(std::floor(box[1] - kDrop + kEdge));
    const int max_y = static_cast<int>(std::floor(box[4] - kDrop - kEdge));
    const int min_z = static_cast<int>(std::floor(box[2] + dz + kEdge));
    const int max_z = static_cast<int>(std::floor(box[5] + dz - kEdge));
    for (int x = min_x; x <= max_x; ++x) {
        for (int y = min_y; y <= max_y; ++y) {
            for (int z = min_z; z <= max_z; ++z) {
                if (sdk::world::solid_or_unknown_at(sdk::LocalPlayer::from_address(actor), x, y, z)) {
                    return true;
                }
            }
        }
    }
    return false;
}

void release_jump() {
    if (state.jump_state != 0) {
        sdk::actor::set_move_input(state.jump_state, sdk::actor::move_jump, false);
        state.jump_state = 0;
    }
    state.pending = false;
}

bool moving_forward(sdk::Actor actor, std::uint32_t raw) {
    float direction[2]{};
    return (sdk::actor::move_direction(actor, direction) && direction[1] > 0.0F) ||
        (raw & sdk::actor::move_forward) != 0;
}

void tick(sdk::Actor actor) {
    if (enabled<Freecam>()) {
        return;
    }
    if (state.pending) {
        release_jump();
        return;
    }
    const std::uintptr_t input = sdk::actor::move_input_state(actor);
    if (input == 0) {
        return;
    }
    const std::uint32_t raw = sdk::actor::move_input(input);
    if (platform::input::held(platform::input::Action::jump) || (raw & sdk::actor::move_jump) != 0) {
        return;
    }
    if (!moving_forward(actor, raw) || !sdk::entity::has_component(actor, kOnGround)) {
        return;
    }
    float box[6]{};
    float rotation[2]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(actor, kShape, kShapeSize), box, 6) ||
        !sdk::entity::read_floats(sdk::entity::find_component(actor, kActorRotation, kActorRotationSize), rotation,
                                  2)) {
        return;
    }
    const float yaw = rotation[1] * kRadians;
    if (collides(actor.address(), box, 0.0F, 0.0F) || collides(actor.address(), box, -std::sin(yaw) * kAhead, std::cos(yaw) * kAhead)) {
        return;
    }
    sdk::actor::set_move_input(input, sdk::actor::move_jump | sdk::actor::move_jump_pressed, true);
    state.jump_state = input;
    state.pending = true;
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    if (!enabled<Parkour>() || player == 0) {
        if (state.pending) {
            release_jump();
        }
        return;
    }
    // the game re-reads the keys every frame, so the jump has to stay down until the next tick lets it go
    if (state.pending && state.jump_state != 0) {
        sdk::actor::set_move_input(state.jump_state, sdk::actor::move_jump, true);
    }
    const auto now = Clock::now();
    if (std::chrono::duration<double, std::milli>(now - state.ticked_at).count() < kTickMs) {
        return;
    }
    state.ticked_at = now;
    tick(sdk::as_actor(local_player_ref));
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install, nullptr, release_jump};

}
