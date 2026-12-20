#include "modules/hud/keystrokes/Keystrokes.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::overlay {

Keystrokes::Keystrokes() : Base("overlay.keystrokes", "Keystrokes", Category::hud) {
    describe("Shows when your movement keys or mouse buttons are pressed\nAs well as mouse clicks per second");
    key_style_.describe("Keyboard: shows the key letters\nArrow: shows arrows instead");
    mouse_style_.describe("Button: LMB and RMB keys\nIcon: mouse icons beside the keys");
    show_spacebar_.describe("Shows the spacebar under the movement keys");
    show_cps_only_.describe("Only shows your clicks per second");
    background_.describe("Draws a dark background behind the overlay");
}

const Registration<Keystrokes> registration;

}
