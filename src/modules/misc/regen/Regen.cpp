#include "modules/misc/regen/Regen.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

Regen::Regen() : Base("misc.regen", "Regen", Category::misc) {
    describe("Mines nearby redstone ore for absorption (The Hive)");
    through_walls_.depends_on(mode_, {1});
    mode_.describe("Legit - Only visible ore, your view turns to it\nNormal - Only the server sees you turn");
    through_walls_.describe("Also mines ore hidden behind blocks");
    stop_absorption_.describe("Stops once you have this many absorption hearts");
    below_health_.describe("Only mines while your health is at or under this many hearts");
}

const Registration<Regen> registration;

}
