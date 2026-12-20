#include "modules/movement/scaffold/Scaffold.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::movement {

Scaffold::Scaffold() : Base("movement.scaffold", "Scaffold", Category::movement) {
    describe("Helps you make bridges/scaffold walk.");
    sneak_delay_.depends_on(mode_, {0});
    require_sneak_.depends_on(mode_, {0});
    prevent_double_shift_.depends_on(mode_, {0, 1});
    prevent_double_shift_.describe("Keeps your physical sneak input from being released and pressed again at an edge.");
    activation_blocks_.depends_on(mode_, {1});
    pitch_.depends_on(pitch_check_);
    block_blacklist_.depends_on(blacklist_);
    block_whitelist_.depends_on(whitelist_);
    mode_.describe("Legit - Automatically shifts at edge of block when backwards (fastbridge/ninja/eagle)\n"
                   "GodBridge - Places while walking at full speed diagonally without needing to shift\n"
                   "Blatant - Places blocks under you wherever you walk, without looking at them");
    sneak_delay_.describe("Delay until standing after sneaking");
    require_sneak_.describe("Must be holding sneak to scaffold");
    activation_blocks_.describe("Manual blocks placed before bridging");
    auto_switch_.describe("Switches to a block in your hotbar while bridging or towering");
    tower_.describe("Builds a tower upwards when you're standing still and holding jump");
    block_count_.describe("Renders your block count on the center of your screen");
    pitch_check_.describe("Scaffold will not activate unless you are aiming lower than this angle");
    pitch_.describe("Lowest pitch Scaffold activates at");
    blacklist_.describe("Scaffold will not use these blocks for scaffolding");
    block_blacklist_.describe("Blocks Scaffold never uses");
    whitelist_.describe("Only activates scaffold when\nwhitelisted blocks are held.");
    block_whitelist_.describe("Scaffold will not function unless you are currently holding an item whitelisted here");
}

std::string Scaffold::simple_suffix() const {
    return std::string(mode_.value());
}

const Registration<Scaffold> registration;

}
