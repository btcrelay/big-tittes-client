#include "modules/combat/sprint/Sprint.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::combat {

Sprint::Sprint() : Base("combat.sprint", "Sprint", Category::combat) {
    describe("Sets your sprinting to true.");
    cancel_invis_.describe("Does not sprint when you are invisible.\nUseful to prevent sprint particles.");
}

bool Sprint::cancel_invisible() const {
    return cancel_invis_.value();
}

const Registration<Sprint> registration;

}
