#include "modules/misc/instaBreak/InstaBreak.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

InstaBreak::InstaBreak() : Base("misc.insta_break", "InstaBreak", Category::misc) {
    describe("Breaks any block the moment you start mining it.");
}

const Registration<InstaBreak> registration;

}
