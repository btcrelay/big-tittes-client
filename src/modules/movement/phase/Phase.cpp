#include "modules/movement/phase/Phase.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::movement {

Phase::Phase() : Base("movement.phase", "Phase", Category::movement) {
    describe("Phase/Clip through walls.");
}

const Registration<Phase> registration;

}
