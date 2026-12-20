#include "modules/misc/autoTool/AutoTool.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

AutoTool::AutoTool() : Base("misc.autotool", "AutoTool", Category::misc) {
    describe("Automatically swaps your hand to the appropriate tool");
    instant_swap_.depends_on(swap_weapon_);
    swap_back_delay_.depends_on(swap_back_);
    swap_to_delay_.describe("How long to wait before swapping to tool");
    swap_weapon_.describe("Swaps to the strongest weapon on your hotbar");
    instant_swap_.describe("Swaps to weapon without swap delay");
    swap_back_.describe("Swaps back to your original item when not hovering over blocks");
    swap_back_delay_.describe("How long to wait before swapping back");
    require_mouse_down_.describe("Only swaps tools while holding left click");
    only_while_sneaking_.describe("Only swaps tools while sneaking");
}

const Registration<AutoTool> registration;

}
