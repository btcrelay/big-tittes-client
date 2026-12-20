#include "modules/game/noHurtCam/NoHurtCam.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::game {

NoHurtCam::NoHurtCam() : Base("game.no_hurt_cam", "NoHurtCam", Category::game) {
    describe("Disables the hurt camera shaking effect");
}

const Registration<NoHurtCam> registration;

}
