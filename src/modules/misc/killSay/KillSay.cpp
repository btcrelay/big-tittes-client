#include "modules/misc/killSay/KillSay.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

KillSay::KillSay() : Base("misc.killsay", "KillSay", Category::misc) {
    describe("Sends a message in chat after you kill someone");
    message_.describe("What gets sent after a kill\n{target} is replaced with the name of who you killed");
    delay_.describe("How long to wait after the kill before sending");
    players_only_.describe("Only counts kills on players, not mobs");
}

const Registration<KillSay> registration;

}
