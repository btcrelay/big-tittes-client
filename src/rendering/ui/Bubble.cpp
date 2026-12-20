#include "rendering/ui/Bubble.hpp"

#include "rendering/Overlay.hpp"
#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/Icons.hpp"
#include "rendering/ui/Theme.hpp"

#include <imgui_internal.h>

#include <algorithm>

namespace bigtittes::rendering::ui {
namespace {

using namespace canvas;

constexpr float desktop_size = 26.0F;
// a fingertip is ~44pt; the bubble is the only way in, so it gets a proper target on touch
constexpr float touch_size = 32.0F;
constexpr float slop = 4.0F;

float bubble_size() {
    return touch_screen() ? touch_size : desktop_size;
}

ImVec2 position(-1.0F, -1.0F);
bool dragging = false;
// hit testing runs between frames, after other ui may have changed the unit
float drawn_unit = 1.0F;

}

void render_bubble() {
    fit_to_display(true);
    theme::sync();
    ImGuiIO& io = ImGui::GetIO();
    const float size = bubble_size();
    drawn_unit = unit();

    const float max_x = io.DisplaySize.x / unit() - size;
    const float max_y = io.DisplaySize.y / unit() - size;
    if (position.x < 0.0F) {
        position = {8.0F, max_y - 12.0F};
    }
    position.x = std::clamp(position.x, 0.0F, std::max(0.0F, max_x));
    position.y = std::clamp(position.y, 0.0F, std::max(0.0F, max_y));

    const ImVec2 min(u(position.x), u(position.y));
    const ImVec2 extent(u(size), u(size));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0F, 0.0F});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0F);
    ImGui::SetNextWindowPos({min.x - u(6), min.y - u(6)});
    ImGui::SetNextWindowSize({extent.x + u(12), extent.y + u(12)});
    ImGui::Begin("##bigtittes_bubble", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
                     ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoFocusOnAppearing |
                     ImGuiWindowFlags_NoSavedSettings);
    ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    ImDrawList* draw = ImGui::GetWindowDrawList();

    ImGui::SetCursorScreenPos(min);
    ImGui::InvisibleButton("bubble", extent);
    const bool pressed = ImGui::IsItemActive();
    if (pressed && ImGui::IsMouseDragging(ImGuiMouseButton_Left, u(slop))) {
        dragging = true;
    }
    if (pressed && dragging) {
        position.x += io.MouseDelta.x / unit();
        position.y += io.MouseDelta.y / unit();
    }
    if (ImGui::IsItemDeactivated()) {
        if (!dragging && ImGui::IsItemHovered()) {
            set_menu_visible(!is_menu_visible());
        }
        dragging = false;
    }

    const ImVec2 center(min.x + extent.x * 0.5F, min.y + extent.y * 0.5F);
    const float radius = extent.x * 0.5F;
    for (int ring = 3; ring >= 1; --ring) {
        draw->AddCircleFilled(center, radius + u(1.5F * static_cast<float>(ring)), theme::rgb(0, 0, 0, 40 / ring), 48);
    }
    draw->AddCircleFilled(center, radius, pressed ? theme::m : theme::i, 48);

    const int start = draw->VtxBuffer.Size;
    const float grow = pressed && !dragging ? 0.94F : 1.0F;
    const ImVec2 half(extent.x * 0.5F * grow, extent.y * 0.5F * grow);
    icons::Icon icon;
    if (icons::find("bigtittes_bubble", icon, half.y * 2.0F)) {
        draw->AddImage(io.Fonts->TexRef, {center.x - half.x, center.y - half.y}, {center.x + half.x, center.y + half.y},
                       icon.uv0, icon.uv1, theme::accent().start);
    }
    theme::shade_accent(draw, start, center.x - half.x, center.x + half.x);
    ImGui::End();
    ImGui::PopStyleVar(2);
}

BubbleBounds bubble_bounds() {
    return {position.x * drawn_unit, position.y * drawn_unit, bubble_size() * drawn_unit};
}

bool bubble_contains(float x, float y) {
    if (position.x < 0.0F) {
        return false;
    }
    const float left = (position.x - 6.0F) * drawn_unit;
    const float top = (position.y - 6.0F) * drawn_unit;
    const float extent = (bubble_size() + 12.0F) * drawn_unit;
    return x >= left && x <= left + extent && y >= top && y <= top + extent;
}

}
