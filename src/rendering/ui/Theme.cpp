#include "rendering/ui/Theme.hpp"

#include "rendering/ui/Preferences.hpp"

#include <imgui_internal.h>

#include <algorithm>

namespace bigtittes::rendering::ui::theme {
namespace {

Accent current;

}

const Accent& accent() {
    return current;
}

void sync() {
    const auto& prefs = preferences::get();
    current.gradient = prefs.gradient;
    current.start = prefs.accent;
    current.end = prefs.gradient ? prefs.gradient_end : prefs.accent;

    const ImVec4 a = ImGui::ColorConvertU32ToFloat4(current.start);
    const ImVec4 b = ImGui::ColorConvertU32ToFloat4(current.end);
    const float luminance = 0.299F * (a.x + b.x) * 0.5F + 0.587F * (a.y + b.y) * 0.5F + 0.114F * (a.z + b.z) * 0.5F;
    current.text = luminance > 0.62F ? rgb(45, 45, 45) : rgb(240, 240, 240);
}

ImU32 lerp(ImU32 from, ImU32 to, float t) {
    const ImVec4 a = ImGui::ColorConvertU32ToFloat4(from);
    const ImVec4 b = ImGui::ColorConvertU32ToFloat4(to);
    return ImGui::ColorConvertFloat4ToU32({
        a.x + (b.x - a.x) * t,
        a.y + (b.y - a.y) * t,
        a.z + (b.z - a.z) * t,
        a.w + (b.w - a.w) * t,
    });
}

ImU32 accent_at(float t) {
    return current.gradient ? lerp(current.start, current.end, std::clamp(t, 0.0F, 1.0F)) : current.start;
}

void shade_accent(ImDrawList* draw, int start, float x0, float x1) {
    if (!current.gradient || x1 <= x0) {
        return;
    }
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(draw, start, draw->VtxBuffer.Size, {x0, 0.0F}, {x1, 0.0F},
                                                  current.start, current.end);
}

}
