#include "modules/movement/noSlow/NoSlow.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::movement {

NoSlow::NoSlow() : Base("movement.no_slow", "NoSlow", Category::movement) {
    describe("Keeps your full speed while using items and inside slowing blocks.");
    items_.describe("No slowdown while eating, drinking, drawing a bow or crossbow, or blocking with a shield.");
    blocks_.describe("No slowdown inside cobwebs and sweet berry bushes.");
}

const Registration<NoSlow> registration;

}
