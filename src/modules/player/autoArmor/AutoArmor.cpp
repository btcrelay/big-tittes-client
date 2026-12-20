#include "modules/player/autoArmor/AutoArmor.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::player {

AutoArmor::AutoArmor() : Base("player.autoarmor", "AutoArmor", Category::player) {
    describe("Automatically equips armor when needed.");
    open_inventory_.describe("Opens your inventory when you can equip armor");
    silent_open_.describe("Silently opens your inventory to equip armor");
    silent_move_delay_.describe("Delay before preventing movement keys after silently opening the inventory");
    silent_open_.depends_on(open_inventory_);
    silent_move_delay_.depends_on(silent_open_);
    inventory_only_.describe("Only equip armor when in inventory");
    check_durability_.describe("Always puts on the armor with the highest durability");
    combat_check_.describe("Won't equip armor while in combat");
    delay_.describe("Delay between each armor click");
}

std::string AutoArmor::detailed_suffix() const {
    return combat_check() && in_combat_ ? "\xC2\xA7"
                                          "c[In Combat]"
                                        : std::string{};
}

const Registration<AutoArmor> registration;

}
