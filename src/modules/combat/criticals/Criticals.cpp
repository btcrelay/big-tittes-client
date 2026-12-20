#include "modules/combat/criticals/Criticals.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::combat {

Criticals::Criticals() : Base("combat.criticals", "Criticals", Category::combat) {
    describe("Makes your hits critical while you hold attack on the ground, by telling the server you're in a tiny "
             "hop.");
}

const Registration<Criticals> registration;

}
