#include "modules/misc/parkour/Parkour.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

Parkour::Parkour() : Base("misc.parkour", "Parkour", Category::misc) {
    describe("Jumps for you at the edge of blocks");
}

const Registration<Parkour> registration;

}
