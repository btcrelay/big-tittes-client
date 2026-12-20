#include "modules/hud/armorStatus/ArmorStatus.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::overlay {

ArmorStatus::ArmorStatus() : Base("overlay.armor_status", "Armor Status", Category::hud) {
    describe("Shows your currently equipped armor, and its durability");
    compact_.describe("Only shows the armor icons with a durability bar");
    background_.describe("Draws a dark background behind the overlay");
}

const Registration<ArmorStatus> registration;

}
