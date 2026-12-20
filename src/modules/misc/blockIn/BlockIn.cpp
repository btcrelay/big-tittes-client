#include "modules/misc/blockIn/BlockIn.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

BlockIn::BlockIn() : Base("misc.blockin", "Block-In", Category::misc) {
    describe("Automatically blocks you in by building walls around you");
    keep_sneak_.depends_on(sneak_);
    block_blacklist_.depends_on(use_blacklist_);
    aim_speed_.describe("Speed of aim when placing blocks");
    place_delay_.describe("Delay between each block placement");
    block_priority_.describe("Lowest cost - Prioritizes by block type: Wool > Stone > Wood > Sandstone > Stained Clay "
                             "> End Stone > Obsidian\n"
                             "Hardest - uses the block hardness value.");
    silent_aim_.describe("Uses Silent Aim system");
    sneak_.describe("Sneak when placing blocks");
    keep_sneak_.describe("Keeps sneak held after placing blocks.\nMust press sneak again to release");
    bed_finder_.describe("Finds nearby beds to block in towards");
    return_to_last_slot_.describe("Returns hotbar to previous slot when completed");
    use_blacklist_.describe("BlockIn will not use these blocks");
    block_blacklist_.describe("Blocks BlockIn never places\nAdd block names");
}

const Registration<BlockIn> registration;

}
