#include "modules/game/freelook/Freelook.hpp"

#include "modules/Manager.hpp"
#include "rendering/Overlay.hpp"

namespace bigtittes::client::feature::impl::game {

namespace {

// the slider's middle turns like the game's own sensitivity
constexpr double kDefaultSensitivity = 0.5;

}

Freelook::Freelook() : Base("game.freelook", "Freelook", Category::game) {
    describe("Freely rotates your perspective");
    sensitivity_.depends_on(custom_sensitivity_);
    activate_.describe(
        "Hold looks around while the bind is held\nToggle switches looking around on and off with the bind");
    starting_position_.describe("Forward starts looking where you face\nBackward starts looking back at yourself");
    custom_sensitivity_.describe("Enable to set a separate sensitivity from Minecraft using a slider");
    sensitivity_.describe("How fast the camera turns while looking around");
}

void Freelook::bind_input(bool down) {
    if (!is_enabled()) {
        looking_ = false;
        return;
    }
    // a game screen keeps whatever state it opened on
    if (!rendering::is_game_cursor_locked() && !looking_.load()) {
        return;
    }
    if (activate_.index() == 0) {
        looking_ = down;
    } else if (down) {
        looking_ = !looking_.load();
    }
}

double Freelook::sensitivity_scale() const {
    return custom_sensitivity_.value() ? sensitivity_.value() / kDefaultSensitivity : 1.0;
}

void Freelook::on_disable() {
    looking_ = false;
}

const Registration<Freelook> registration;

}
