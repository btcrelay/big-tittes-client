#include "modules/player/armorSwitch/ArmorSwitch.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::player {
namespace {

// bedrock armour names: diamond_helmet, golden_chestplate, chainmail_boots, ...
constexpr std::string_view kMaterials[]{"diamond_", "golden_", "iron_", "leather_", "chainmail_"};

}

ArmorSwitch::ArmorSwitch() : Base("player.armorswitch", "ArmorSwitch", Category::player) {
    describe("Switches between armor sets");
    set_one_.describe("One of the two armor sets to switch between");
    set_two_.describe("The other armor set to switch between");
    delay_.describe("Delay between each click");
}

std::string_view ArmorSwitch::set_one() const {
    return kMaterials[set_one_.index()];
}

std::string_view ArmorSwitch::set_two() const {
    return kMaterials[set_two_.index()];
}

const Registration<ArmorSwitch> registration;

}
