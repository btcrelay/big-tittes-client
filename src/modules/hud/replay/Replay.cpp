#include "modules/hud/replay/Replay.hpp"

#include "modules/Manager.hpp"
#include "modules/hud/replay/Editor.hpp"
#include "modules/hud/replay/Recorder.hpp"
#include "rendering/Overlay.hpp"

#include <imgui.h>

#include <cmath>

namespace bigtittes::client::feature::impl::overlay {

Replay::Replay() : Base("overlay.replay", "Replay", Category::hud) {
    describe("Records a rolling 3D replay. Press the bind to save, or hold Shift to mark a moment.");
    buffer_seconds_.describe("How much recent gameplay Replay keeps");
    default_bind(ImGuiKey_F8);
    replay::set_recording(is_enabled());
}

void Replay::bind_input(bool pressed) {
    if (!pressed || !is_enabled() || rendering::is_menu_visible())
        return;
    if (ImGui::GetIO().KeyShift)
        replay::mark_moment();
    else
        replay::editor::save_recent();
}

void Replay::render() {
    const auto seconds = buffer_seconds_.value();
    replay::set_record_length(std::isfinite(seconds) ? static_cast<replay::Time>(seconds * 1000) : 60000);
}

void Replay::on_enable() {
    replay::set_recording(true);
}

void Replay::on_disable() {
    replay::set_recording(false);
}

void Replay::on_unload() {
    replay::set_recording(false);
    replay::editor::stop();
}

const Registration<Replay> registration;

}
