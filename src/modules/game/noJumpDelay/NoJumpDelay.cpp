#include "modules/game/noJumpDelay/NoJumpDelay.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::game {

NoJumpDelay::NoJumpDelay() : Base("game.no_jump_delay", "NoJumpDelay", Category::game) {
    describe("Removes the delay between jumps when hitting a block above you");
}

const Registration<NoJumpDelay> registration;

}
