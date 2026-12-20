#include "modules/misc/nuker/Nuker.hpp"

#include "engine/hook/blockBreak/Progress.hpp"
#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

Nuker::Nuker() : Base("misc.nuker", "Nuker", Category::misc) {
    describe("Breaks the blocks around you one after another, nearest first. Pairs well with InstaBreak.");
    filter_.describe("All breaks every block it can, Whitelist only the blocks in the list.");
    blocks_.describe("Blocks Whitelist breaks, by name without the minecraft: prefix.");
    blocks_.depends_on(filter_, {1});
    range_.describe("How far from your eyes a block can be.");
    flatten_.describe("Only breaks blocks at your feet level or higher, so you never dig yourself down.");
    silent_.describe("Turns your head only for the server instead of moving your camera.");
}

bool Nuker::wanted(std::string_view block) const {
    if (filter_.index() == 0)
        return true;
    for (const auto& entry : blocks_.entries()) {
        if (entry.enabled && entry.name == block)
            return true;
    }
    return false;
}

void Nuker::on_disable() {
    engine::hook::impl::block_break::release(engine::hook::impl::block_break::Owner::nuker);
}

const Registration<Nuker> registration;

}
