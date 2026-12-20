#include "modules/movement/spearLunge/SpearLunge.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::movement {

SpearLunge::SpearLunge() : Base("movement.spear_lunge", "SpearLunge", Category::movement) {
    describe("Jabs once with a Lunge spear each time the module is activated.");
    return_delay_.depends_on(return_slot_);
}

const Registration<SpearLunge> registration;

}
