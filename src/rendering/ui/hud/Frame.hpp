#pragma once

#include "modules/Base.hpp"

#include <imgui.h>

#include <string_view>

namespace bigtittes::rendering::ui::hud {

struct Frame {
    ImDrawList* draw = nullptr;
    ImVec2 min{};
    float width = 0.0F;
    float height = 0.0F;
    bool background = false;
    bool editing = false;

    [[nodiscard]] ImVec2 at(float x, float y) const;
};

[[nodiscard]] Frame begin(const client::feature::Base& feature, float width, float height, ImVec2 fallback,
                          bool background);
[[nodiscard]] bool editing();

// drops cached positions so the next frame re-reads them from the active profile
void forget_positions();
void text(const Frame& frame, float scale, float x, float y, ImU32 color, std::string_view value);
void shadow_text(const Frame& frame, float scale, float x, float y, ImU32 color, ImU32 shadow, std::string_view value);
[[nodiscard]] float text_width(float scale, std::string_view value);
[[nodiscard]] float text_height(float scale);
void line(const Frame& frame, float x1, float y1, float x2, float y2, ImU32 color, float thickness);
void triangle(const Frame& frame, ImVec2 a, ImVec2 b, ImVec2 c, ImU32 color);
void image(const Frame& frame, std::string_view name, float x, float y, float width, float height, ImU32 tint);
void rect(const Frame& frame, float x, float y, float width, float height, ImU32 color, float radius = 0.0F);

}
