#include "rendering/ui/hud/Frame.hpp"

#include "platform/config/Profile.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/Theme.hpp"

#include <algorithm>
#include <string>
#include <unordered_map>

namespace bigtittes::rendering::ui::hud {
namespace {

using namespace canvas;

struct Placement {
    ImVec2 position{};
    bool loaded = false;
    bool dragging = false;
    ImVec2 grab{};
};

std::unordered_map<const client::feature::Base*, Placement> placements;

std::string key(const client::feature::Base& feature, std::string_view field) {
    std::string out("hud.");
    out += feature.id();
    out += '.';
    out += field;
    return out;
}

void outline(ImDrawList* draw, ImVec2 min, ImVec2 max) {
    const ImU32 color = theme::accent().start;
    const int start = draw->VtxBuffer.Size;
    const float step = u(2.0F);
    const float dot = u(1.0F);
    for (float x = min.x - u(2.0F); x < max.x + u(2.0F); x += step) {
        draw->AddRectFilled({x, min.y - u(3.5F)}, {x + dot, min.y - u(3.5F) + dot}, color);
        draw->AddRectFilled({x, max.y + u(3.5F)}, {x + dot, max.y + u(3.5F) + dot}, color);
    }
    for (float y = min.y - u(2.0F); y < max.y + u(2.0F); y += step) {
        draw->AddRectFilled({min.x - u(2.0F), y}, {min.x - u(2.0F) + dot, y + dot}, color);
        draw->AddRectFilled({max.x + u(2.0F), y}, {max.x + u(2.0F) + dot, y + dot}, color);
    }
    theme::shade_accent(draw, start, min.x - u(2.0F), max.x + u(2.0F));
}

}

ImVec2 Frame::at(float x, float y) const {
    return {min.x + u(x), min.y + u(y)};
}

void forget_positions() {
    placements.clear();
}

bool editing() {
    return is_menu_visible();
}

Frame begin(const client::feature::Base& feature, float width, float height, ImVec2 fallback, bool background) {
    fit_to_display();
    auto& placement = placements[&feature];
    if (!placement.loaded) {
        placement.loaded = true;
        placement.position.x = static_cast<float>(platform::config::get_number(key(feature, "x"), fallback.x));
        placement.position.y = static_cast<float>(platform::config::get_number(key(feature, "y"), fallback.y));
    }

    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float scale = unit();
    const float max_x = std::max(0.0F, display.x / scale - width);
    const float max_y = std::max(0.0F, display.y / scale - height);

    Frame frame;
    frame.draw = ImGui::GetBackgroundDrawList();
    frame.width = u(width);
    frame.height = u(height);
    frame.background = background && height > 0.0F;
    frame.editing = editing();

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    auto inside = [&](ImVec2 min) {
        return mouse.x >= min.x && mouse.x <= min.x + frame.width && mouse.y >= min.y &&
            mouse.y <= min.y + std::max(frame.height, u(26.0F));
    };
    ImVec2 min(u(std::clamp(placement.position.x, 0.0F, max_x)), u(std::clamp(placement.position.y, 0.0F, max_y)));
    if (!frame.editing) {
        placement.dragging = false;
    } else if (placement.dragging) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            placement.position = {(mouse.x - placement.grab.x) / scale, (mouse.y - placement.grab.y) / scale};
            placement.position.x = std::clamp(placement.position.x, 0.0F, max_x);
            placement.position.y = std::clamp(placement.position.y, 0.0F, max_y);
            min = {u(placement.position.x), u(placement.position.y)};
        } else {
            placement.dragging = false;
            platform::config::set_number(key(feature, "x"), placement.position.x);
            platform::config::set_number(key(feature, "y"), placement.position.y);
        }
    } else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && inside(min) &&
               !ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow)) {
        placement.dragging = true;
        placement.grab = {mouse.x - min.x, mouse.y - min.y};
    }
    frame.min = min;

    if (frame.background) {
        frame.draw->AddRectFilled(min, {min.x + frame.width, min.y + frame.height}, theme::rgb(26, 25, 26, 102));
    }
    if (frame.editing &&
        (placement.dragging || (inside(min) && !ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow)))) {
        const float edit_height = std::max(frame.height, u(26.0F));
        outline(frame.draw, min, {min.x + frame.width, min.y + edit_height});
        const float label = 0.875F;
        const std::string_view name = feature.name();
        canvas::text(frame.draw, Font::regular, label, {min.x + u(0.5F), min.y - font_size(label) - u(2.5F)},
                     theme::rgb(0, 0, 0, 100), name);
        canvas::text(frame.draw, Font::regular, label, {min.x, min.y - font_size(label) - u(3.0F)}, theme::white, name);
    }
    return frame;
}

void text(const Frame& frame, float scale, float x, float y, ImU32 color, std::string_view value) {
    canvas::text(frame.draw, Font::regular, scale, frame.at(x, y), color, value);
}

void shadow_text(const Frame& frame, float scale, float x, float y, ImU32 color, ImU32 shadow, std::string_view value) {
    canvas::text(frame.draw, Font::regular, scale, frame.at(x + 0.5F, y + 0.5F), shadow, value);
    canvas::text(frame.draw, Font::regular, scale, frame.at(x, y), color, value);
}

float text_width(float scale, std::string_view value) {
    return canvas::text_width(Font::regular, scale, value) / unit();
}

float text_height(float scale) {
    return font_size(scale) / unit();
}

void rect(const Frame& frame, float x, float y, float width, float height, ImU32 color, float radius) {
    frame.draw->AddRectFilled(frame.at(x, y), frame.at(x + width, y + height), color, u(radius));
}

}

namespace bigtittes::rendering::ui::hud {

void line(const Frame& frame, float x1, float y1, float x2, float y2, ImU32 color, float thickness) {
    frame.draw->AddLine(frame.at(x1, y1), frame.at(x2, y2), color, canvas::u(thickness));
}

void triangle(const Frame& frame, ImVec2 a, ImVec2 b, ImVec2 c, ImU32 color) {
    frame.draw->AddTriangleFilled(frame.at(a.x, a.y), frame.at(b.x, b.y), frame.at(c.x, c.y), color);
}

void image(const Frame& frame, std::string_view name, float x, float y, float width, float height, ImU32 tint) {
    canvas::image(frame.draw, name, frame.at(x, y), width, height, tint);
}

}
