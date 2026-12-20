#pragma once

#include "modules/Base.hpp"

#include <imgui.h>

namespace bigtittes::rendering::ui {

void init();
void render();
void tick();
// flips a module the way a click in the menu does, toggle alerts included
void toggle_module(client::feature::Base& feature);

// x, y, width, height in gui units; height is 0 while the menu is closed
[[nodiscard]] ImVec4 overlay_frame_rect(const client::feature::Base& feature);

}
