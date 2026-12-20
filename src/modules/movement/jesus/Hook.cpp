#include "engine/hook/Manager.hpp"

#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"
#include "modules/Manager.hpp"
#include "modules/movement/jesus/Jesus.hpp"
#include "platform/Input.hpp"

#include <cmath>
#include <string>

namespace bigtittes::engine::hook::impl::jesus {
namespace {

using client::feature::impl::movement::Jesus;
using namespace sdk::entity::component;

// how fast a sunk player comes back up to the surface
constexpr float kRise = 0.11F;
// how far under the feet still counts as standing on the surface
constexpr float kSurfaceProbe = 0.05F;
constexpr float kSubmergedProbe = 0.3F;

bool liquid(std::uintptr_t player, double x, double y, double z, bool lava) {
    const std::string name = sdk::world::block_name(sdk::world::block_at(
        sdk::LocalPlayer::from_address(player), static_cast<int>(std::floor(x)), static_cast<int>(std::floor(y)), static_cast<int>(std::floor(z))));
    return name.find("water") != std::string::npos || (lava && name.find("lava") != std::string::npos);
}

// motion is rebuilt every tick, so it's pinned every turn update like Fly does
void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    const auto* jesus = client::feature::Manager::instance().enabled<Jesus>();
    if (jesus == nullptr || !local_player_ref || platform::input::held(platform::input::Action::sneak))
        return;
    sdk::actor::View view;
    if (!sdk::actor::read_view(player_actor, view))
        return;
    const bool lava = jesus->lava();
    const double feet = view.low[1];
    const bool submerged = liquid(player, view.x, feet + kSubmergedProbe, view.z, lava);
    const bool surface = submerged || liquid(player, view.x, feet - kSurfaceProbe, view.z, lava);
    if (!surface)
        return;
    const std::uintptr_t vector = sdk::entity::find_component(player_actor, kStateVector, kStateVectorSize);
    float vertical = 0.0F;
    if (vector == 0 || !sdk::entity::read_floats(vector + kStateVectorDelta + sizeof(float), &vertical, 1))
        return;
    // sunk: float back up; on top: never fall, but a jump still goes through
    const float wanted = submerged ? kRise : (vertical > 0.0F ? vertical : 0.0F);
    if (wanted != vertical)
        sdk::entity::write_bytes(vector + kStateVectorDelta + sizeof(float), &wanted, sizeof(wanted));
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install};

}
