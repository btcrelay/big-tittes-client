#include "rendering/ui/hud/Render.hpp"

#include "rendering/ui/Theme.hpp"
#include "rendering/ui/hud/Elements.hpp"

#include <imgui.h>

namespace bigtittes::rendering::ui::hud {

void render() {
    if (ImGui::GetCurrentContext() == nullptr) {
        return;
    }
    theme::sync();
    render_fps();
    render_clock();
    render_coords();
    render_potion_status();
    render_reach_display();
    render_compass();
    render_keystrokes();
    render_inventory();
    render_armor_status();
}

}
