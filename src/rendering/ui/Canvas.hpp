#pragma once

#include <imgui.h>

#include <string_view>

namespace bigtittes::rendering::ui::canvas {

enum class Font {
    regular,
    bold,
};

void load_fonts(ImFontAtlas* atlas);
void set_unit(float unit);
// interactive = menus, the floating button and notifications; on touch screens they get bigger than the hud
void fit_to_display(bool interactive = false);
[[nodiscard]] bool touch_screen();
void set_shadows(bool enabled);

[[nodiscard]] float unit();
// what fit_to_display(interactive) would pick, without switching to it
[[nodiscard]] float unit_for(bool interactive);
[[nodiscard]] inline float u(float value) {
    return value * unit();
}
[[nodiscard]] inline ImVec2 at(ImVec2 origin, float x, float y) {
    return {origin.x + u(x), origin.y + u(y)};
}

[[nodiscard]] float approach(float current, float target, float seconds);

[[nodiscard]] float font_size(float scale);
[[nodiscard]] ImFont* font(Font font);
[[nodiscard]] float text_width(Font font, float scale, std::string_view text);
void text(ImDrawList* draw, Font font, float scale, ImVec2 position, ImU32 tint, std::string_view text);
void text_mid(ImDrawList* draw, Font font, float scale, float x, float mid, ImU32 tint, std::string_view text);

[[nodiscard]] ImVec2 image_size(std::string_view name, float w, float h);
void image(ImDrawList* draw, std::string_view name, ImVec2 min, float w, float h, ImU32 tint);
void image_centered(ImDrawList* draw, std::string_view name, ImVec2 center, float w, float h, ImU32 tint);
void image_scaled(ImDrawList* draw, std::string_view name, ImVec2 min, float divisor, ImU32 tint);
[[nodiscard]] ImVec2 scaled_size(std::string_view name, float divisor);

bool button(const char* id, ImVec2 min, ImVec2 size, bool* right_clicked = nullptr);

void frame_body(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 fill, float radius);
void tooltip(std::string_view text);

ImVec2 logo(ImDrawList* draw, ImVec2 min, float height);

}
