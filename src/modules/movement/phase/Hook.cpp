#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/movement/phase/Phase.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <cmath>
#include <cstdint>

namespace bigtittes::engine::hook::impl::phase {
namespace {

using client::feature::impl::movement::Phase;

using sdk::entity::component::kShape;
using sdk::entity::component::kShapeSize;

bool flattened = false;

// the reference's packet clip needs a server that teleports you to the sent position, bedrock never does that.
// a box with no height still lands on the floor, but block overlap is strict so it never touches a wall beside it.
// the game only moves the box by the frame's delta, so the flat box sticks until we put the height back
void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    auto* phase = client::feature::Manager::instance().find<Phase>();
    const bool enabled = phase != nullptr && phase->is_enabled();
    if (!enabled && !flattened) {
        return;
    }
    const std::uintptr_t shape = sdk::entity::find_component(sdk::as_actor(local_player_ref), kShape, kShapeSize);
    float values[8]{};
    if (shape == 0 || !sdk::entity::read_floats(shape, values, 8) || !std::isfinite(values[7]) || values[7] <= 0.0F) {
        return;
    }
    const float top = enabled ? values[1] : values[1] + values[7];
    sdk::entity::write_bytes(shape + 4 * sizeof(float), &top, sizeof(top));
    flattened = enabled;
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install, nullptr, nullptr};

}
