#pragma once

#include "modules/setting/Hotbar.hpp"

#include <imgui.h>

namespace bigtittes::rendering::ui::hotbar_editor {

// the settings row: an add button and one strip of nine icons per saved layout, in menu units
[[nodiscard]] float height(const client::feature::setting::Hotbar& hotbar);
void render_rows(ImDrawList* draw, client::feature::setting::Hotbar& hotbar, ImVec2 min, float width);
// the item picker the selected layout opens, drawn above the menu while it's up
void render_picker();
void close();

}
