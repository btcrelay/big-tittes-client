#include "modules/misc/cameraClip/CameraClip.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

CameraClip::CameraClip() : Base("misc.camera_clip", "CameraClip", Category::misc) {
    describe("Lets the third person camera pass through blocks instead of moving closer to you.");
}

const Registration<CameraClip> registration;

}
