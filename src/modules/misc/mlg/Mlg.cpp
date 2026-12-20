#include "modules/misc/mlg/Mlg.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

Mlg::Mlg() : Base("misc.mlg", "MLG", Category::misc) {
    describe("Automatically places water under you when you fall");
    use_buckets_.describe("Allow use of water buckets to save from fall damage");
    pick_up_water_.describe("Pick up placed water back into the bucket");
    use_cobwebs_.describe("Allow use of cobwebs to save from fall damage");
    check_inventory_.describe("Retrieves MLG Item to use from Inventory if not in Hotbar");
    click_delay_.describe("Delay used between inv clicks");
    silent_aim_.describe("Uses Silent Aim system");
    aim_speed_.describe("How quickly MLG will change your look angles");
    on_lethal_fall_.describe("Activate MLG when the fall would deal enough damage to kill you");
    on_x_damage_.describe("Activate MLG when the fall will do at least X health");
    health_.describe("Min amount of fall damage for activation");
    pick_up_water_.depends_on(use_buckets_);
    click_delay_.depends_on(check_inventory_);
    health_.depends_on(on_x_damage_);
}

const Registration<Mlg> registration;

}
