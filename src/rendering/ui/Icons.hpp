#pragma once

#include <imgui.h>

#include <string_view>

namespace bigtittes::rendering::ui::icons {

struct Icon {
    ImVec2 uv0;
    ImVec2 uv1;
    float width = 0.0F;
    float height = 0.0F;
};

void load(ImFontAtlas* atlas);
bool add(std::string_view name, const unsigned char* rgba, int width, int height);
[[nodiscard]] bool has(std::string_view name);
[[nodiscard]] bool find(std::string_view name, Icon& out, float drawn_height = 0.0F);

}
