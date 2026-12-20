#pragma once

#include <imgui.h>

#include <span>
#include <string_view>

namespace bigtittes::rendering::ui::widgets {

inline constexpr float toggle_height = 15.0F;
inline constexpr float slider_height = 25.0F;
inline constexpr float mode_height = 20.0F;
[[nodiscard]] constexpr float color_height(bool expanded) {
    return expanded ? 104.0F : 25.0F;
}

struct ColorState {
    float hue = 0.0F;
    float saturation = 1.0F;
    float brightness = 1.0F;
    float alpha = 1.0F;
    bool expanded = false;

    void set(ImU32 color);
    [[nodiscard]] ImU32 rgb() const;
};

void render_switch(ImDrawList* draw, ImVec2 track_min, float anim, float hover, ImU32 knob);
void render_switch(ImDrawList* draw, ImVec2 track_min, float anim, bool hovered, ImU32 knob);

// touch screens have no wheel: a vertical drag that started inside [min, max] scrolls it, and cancels the tap it began
bool touch_scroll(ImVec2 min, ImVec2 max, float& offset);
bool toggle(ImDrawList* draw, std::string_view label, bool& value, float& anim, ImVec2 min, float width,
            ImU32 background);
bool slider(ImDrawList* draw, std::string_view label, double& value, double minimum, double maximum, double step,
            std::string_view suffix, ImVec2 min, float width, ImU32 background);
bool range_slider(ImDrawList* draw, std::string_view label, double& low, double& high, double minimum, double maximum,
                  double step, ImVec2 min, float width, ImU32 background);
bool color(ImDrawList* draw, std::string_view label, ColorState& state, ImVec2 min, float width, ImU32 background);
bool bind(ImDrawList* draw, std::string_view label, std::string_view description, ImGuiKey key, bool capturing,
          ImVec2 min, float width, ImU32 background);
bool mode(ImDrawList* draw, std::string_view label, std::span<const std::string_view> options, int& index, ImVec2 min,
          float width, ImU32 background);

}
