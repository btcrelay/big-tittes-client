#include "modules/misc/godmode/Godmode.hpp"

#include "modules/Manager.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/world/Session.hpp"

namespace bigtittes::client::feature::impl::misc {

Godmode::Godmode() : Base("misc.godmode", "Godmode", Category::misc) {
    describe("Cancels every damage you take. Only works in singleplayer worlds");
}

// only listed while a singleplayer world is open: the damage it cancels is dealt by the integrated server
bool Godmode::available() const {
    const auto player = engine::sdk::actor::local_player();
    return player && engine::sdk::world::world_kind(player) == engine::sdk::world::WorldKind::local;
}

const Registration<Godmode> registration;

}
