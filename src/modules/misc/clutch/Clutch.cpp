#include "modules/misc/clutch/Clutch.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

Clutch::Clutch() : Base("misc.clutch", "Clutch", Category::misc) {
    describe("Saves yourself from falling");
    blocks_.depends_on(on_more_than_x_blocks_);
    return_delay_.depends_on(return_to_last_slot_);
    max_blocks_.depends_on(limit_blocks_);
    block_blacklist_.depends_on(blacklist_);
    held_block_whitelist_.depends_on(held_whitelist_);
    on_void_.describe("Catches the player if they are about to fall into the void");
    on_lethal_fall_.describe("Catches the player if they are about to die due to fall damage");
    on_more_than_x_blocks_.describe("Catches the player if their landing block is more than x amount of blocks");
    auto_ladder_.describe("When the platform would be unreachable in time, quickly extends blocks and places a ladder "
                          "to catch the fall");
    speed_.describe("Maximum flick speed when placing blocks");
    silent_aim_.describe("Silent aim when placing blocks");
    reset_angle_.describe("Looks back to your original angle after clutching\nNOTE: Only affects non silent aim.");
    reset_angle_delay_.describe("Delay before resetting your angles after clutching");
    return_to_last_slot_.describe("Selects previously selected slot when clutch is completed");
    return_delay_.describe("Delay before returning to the last slot");
    clutch_move_delay_.describe("Freezes movement for a few ticks after completing a long clutch\nNOTE: Only affects "
                                "clutches related to high velocity.");
    fail_delay_.describe("Delay before retrying to find a clutch path");
    allow_staircase_up_.describe("Allows clutch to staircase on repeat jumps");
    limit_blocks_.describe("Only clutch if it requires fewer than the max number of blocks");
    max_blocks_.describe("Maximum blocks allowed for a clutch");
    blacklist_.describe("Clutch will not use these blocks");
    held_whitelist_.describe("Only activates clutch when a whitelisted block is held\nWill only use held block for "
                             "Clutching");
}

std::string Clutch::simple_suffix() const {
    if (!show_block_count_.value()) {
        return {};
    }
    return std::to_string(block_count_.load(std::memory_order_relaxed));
}

const Registration<Clutch> registration;

}
