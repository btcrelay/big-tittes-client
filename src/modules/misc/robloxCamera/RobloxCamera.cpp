#include "modules/misc/robloxCamera/RobloxCamera.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

RobloxCamera::RobloxCamera() : Base("misc.roblox_camera", "RobloxCamera", Category::misc) {
    describe("Scroll in third person to move the camera away from you, with no limit. The closest it gets is the "
             "normal third person distance.");
    orbit_.describe("Turns the camera around you without turning you. Right Click orbits while the right button is "
                    "held, Always orbits with the mouse all the time and you face the way you walk.");
    scroll_step_.describe("How many blocks the camera moves for each notch of the mouse wheel.");
    smooth_.describe("Eases the camera to the new distance instead of jumping there.");
}

const Registration<RobloxCamera> registration;

}
