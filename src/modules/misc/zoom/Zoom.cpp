#include "modules/misc/zoom/Zoom.hpp"

#include "modules/Manager.hpp"
#include "rendering/Overlay.hpp"

namespace bigtittes::client::feature::impl::misc {

namespace {

// ImGuiKey_C, what binds are stored as
constexpr int kKeyC = 548;

}

Zoom::Zoom() : Base("misc.zoom", "Zoom", Category::misc) {
    describe("Zooms in while the bind or the on-screen button is held, scroll to zoom further in or out");
    default_bind(kKeyC);
    amount_.describe("How far it zooms in when pressed");
    // mobile zooms with its on-screen button only, there is no wheel to scroll
    scroll_step_.desktop_only();
    scroll_step_.describe("How much each scroll notch zooms in or out while zooming");
    smooth_.describe("Eases in and out of the zoom instead of snapping");
    slow_mouse_.describe("Turns slower while zoomed in, matching the narrower view");
}

void Zoom::bind_input(bool down) {
    if (!is_enabled()) {
        zooming_ = false;
        return;
    }
    // no zooming from inside a game screen
    if (down && !rendering::is_game_cursor_locked()) {
        return;
    }
    zooming_ = down;
}

void Zoom::on_disable() {
    zooming_ = false;
}

const Registration<Zoom> registration;

}
