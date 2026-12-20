#pragma once

#include <imgui.h>

#include <string_view>

namespace bigtittes::rendering::ui::java_font {

[[nodiscard]] float width(float pixel, std::string_view text);
void draw(ImDrawList* draw, float pixel, ImVec2 at, ImU32 base, std::string_view text, bool shadow = false);

}
