#include "rendering/ui/Widgets.hpp"

#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/Language.hpp"
#include "rendering/ui/Theme.hpp"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

namespace bigtittes::rendering::ui::widgets {
namespace {

using namespace canvas;
using language::tr;

constexpr float kHoverSeconds = 0.15F;
constexpr float kHandleTravelSeconds = 0.05F;

int decimals_for(double step) {
    return step >= 1.0 ? 0 : (step >= 0.1 ? 1 : 2);
}

std::string format_number(double value, double step) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.*f", decimals_for(step), value);
    return buffer;
}

double snap(double t, double minimum, double maximum, double step) {
    double value = minimum + std::clamp(t, 0.0, 1.0) * (maximum - minimum);
    if (step > 0.0) {
        value = minimum + std::round((value - minimum) / step) * step;
    }
    return std::clamp(value, minimum, maximum);
}

double floor_snap(double t, double minimum, double maximum, double step) {
    double value = minimum + std::clamp(t, 0.0, 1.0) * (maximum - minimum);
    if (step > 0.0) {
        value = minimum + std::floor((value - minimum) / step + 1e-6) * step;
    }
    return std::clamp(value, minimum, maximum);
}

float animate(ImGuiID id, float target, float seconds) {
    ImGuiStorage* storage = ImGui::GetStateStorage();
    float* value = storage->GetFloatRef(id, target);
    *value = approach(*value, target, seconds);
    return *value;
}

float animate_to(ImGuiID id, float target, float seconds, float span) {
    ImGuiStorage* storage = ImGui::GetStateStorage();
    float* value = storage->GetFloatRef(id, target);
    const float step = span * ImGui::GetIO().DeltaTime / seconds;
    *value = *value < target ? std::min(target, *value + step) : std::max(target, *value - step);
    return *value;
}

void handle(ImDrawList* draw, ImVec2 center, float diameter, ImU32 fill) {
    draw->AddCircleFilled(center, u(diameter * 0.5F), fill, 20);
    draw->AddCircle(center, u(diameter * 0.5F), theme::rgb(0, 0, 0, 60), 20, u(0.5F));
}

std::string truncate(std::string_view value, Font face, float scale, float limit) {
    std::string shown(value);
    if (text_width(face, scale, shown) <= limit) {
        return shown;
    }
    while (!shown.empty() && text_width(face, scale, shown + "...") > limit) {
        shown.pop_back();
    }
    return shown + "...";
}

}

void ColorState::set(ImU32 color) {
    const ImVec4 value = ImGui::ColorConvertU32ToFloat4(color);
    float hue_out = hue;
    ImGui::ColorConvertRGBtoHSV(value.x, value.y, value.z, hue_out, saturation, brightness);
    if (saturation > 0.0F && brightness > 0.0F) {
        hue = hue_out;
    }
    alpha = value.w;
}

ImU32 ColorState::rgb() const {
    float r = 0.0F;
    float g = 0.0F;
    float b = 0.0F;
    ImGui::ColorConvertHSVtoRGB(hue, saturation, brightness, r, g, b);
    return ImGui::ColorConvertFloat4ToU32({r, g, b, alpha});
}

void render_switch(ImDrawList* draw, ImVec2 track_min, float anim, float hover, ImU32 knob) {
    const ImU32 off = theme::lerp(theme::K, theme::W, std::clamp(hover, 0.0F, 1.0F));
    const ImVec2 track_max(track_min.x + u(12.5F), track_min.y + u(7.0F));
    const int start = draw->VtxBuffer.Size;
    draw->AddRectFilled(track_min, track_max, theme::lerp(off, theme::accent().start, anim), u(3.5F));
    if (anim >= 1.0F) {
        theme::shade_accent(draw, start, track_min.x, track_max.x);
    }
    draw->AddCircleFilled({track_min.x + u(3.0F + anim * 5.0F), track_min.y + u(3.0F)}, u(2.0F), knob, 16);
}

void render_switch(ImDrawList* draw, ImVec2 track_min, float anim, bool hovered, ImU32 knob) {
    render_switch(draw, track_min, anim, hovered ? 1.0F : 0.0F, knob);
}

bool touch_scroll(ImVec2 min, ImVec2 max, float& offset) {
    const ImGuiIO& io = ImGui::GetIO();
    if ((io.ConfigFlags & ImGuiConfigFlags_IsTouchScreen) == 0 || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        return false;
    }
    const ImVec2 start = io.MouseClickedPos[ImGuiMouseButton_Left];
    if (start.x < min.x || start.y < min.y || start.x > max.x || start.y > max.y ||
        !ImGui::IsMouseDragging(ImGuiMouseButton_Left, canvas::u(6))) {
        return false;
    }
    const ImVec2 drag = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0F);
    if (std::abs(drag.y) <= std::abs(drag.x)) {
        return false;
    }
    offset -= io.MouseDelta.y;
    // the finger lifts over whatever row it started on; dropping the active item keeps that from counting as a tap
    ImGui::ClearActiveID();
    return true;
}

bool toggle(ImDrawList* draw, std::string_view label, bool& value, float& anim, ImVec2 min, float width,
            ImU32 background) {
    const float height = u(toggle_height);
    const ImVec2 max(min.x + width, min.y + height);
    draw->AddRectFilled(min, max, background);

    const bool clicked = button("toggle", min, {width, height});
    const bool hovered = ImGui::IsItemHovered();
    const float hover = animate(ImGui::GetItemID() + 1, hovered ? 1.0F : 0.0F, kHoverSeconds);
    if (clicked) {
        value = !value;
    }
    anim = approach(anim, value ? 1.0F : 0.0F, 0.15F);

    const float mid = min.y + height * 0.5F;
    const std::string_view translated = tr(label);
    const float label_width = text_width(Font::regular, 0.9F, translated);
    const float available = std::max(1.0F, width - u(24));
    const float label_scale = 0.9F * std::min(1.0F, available / std::max(1.0F, label_width));
    text_mid(draw, Font::regular, label_scale, min.x + u(5), mid, theme::Z, translated);
    render_switch(draw, {max.x - u(16), mid - u(3.5F)}, anim, hover, theme::i);
    return clicked;
}

bool slider(ImDrawList* draw, std::string_view label, double& value, double minimum, double maximum, double step,
            std::string_view suffix, ImVec2 min, float width, ImU32 background) {
    const float height = u(slider_height);
    const ImVec2 max(min.x + width, min.y + height);
    draw->AddRectFilled(min, max, background);

    const float left = min.x + u(5);
    const float right = max.x - u(5);
    const float label_h = font_size(0.75F);
    const float track_y = min.y + u(12.5F) + label_h;
    const float travel_left = left + u(4);
    const float travel_right = right - u(4);

    button("slider", {min.x, track_y - u(4)}, {width, u(8)});
    const ImGuiID id = ImGui::GetItemID();
    const bool hovered = ImGui::IsItemHovered();
    bool changed = false;
    if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left) && maximum > minimum) {
        const double next = snap((ImGui::GetIO().MousePos.x - travel_left) / std::max(1.0F, travel_right - travel_left),
                                 minimum, maximum, step);
        changed = next != value;
        value = next;
    }

    text(draw, Font::regular, 0.75F, {left, min.y + u(5)}, theme::Z, tr(label));
    std::string shown = format_number(value, step);
    if (!hovered && suffix.size() > 1) {
        shown += " ";
        shown += suffix;
    }
    const float shown_w = text_width(Font::regular, 0.75F, shown);
    text(draw, Font::regular, 0.75F, {right - shown_w, min.y + u(5)}, theme::Z, shown);
    draw->AddRectFilled({right - shown_w, min.y + u(5) + label_h}, {right, min.y + u(5.5F) + label_h}, theme::l);

    const float t = maximum > minimum ? static_cast<float>((value - minimum) / (maximum - minimum)) : 0.0F;
    const float target_x = travel_left + t * (travel_right - travel_left);
    const float knob_x = animate_to(id + 2, target_x, kHandleTravelSeconds, std::max(1.0F, travel_right - travel_left));
    const float diameter = 7.0F + animate(id + 1, hovered ? 1.0F : 0.0F, kHoverSeconds);
    const float half = u(diameter * 0.5F);

    const float fill_end = knob_x - half - u(0.5F);
    if (fill_end - left >= u(2)) {
        const int start = draw->VtxBuffer.Size;
        draw->AddRectFilled({left, track_y - u(1)}, {fill_end, track_y + u(1)}, theme::accent().start, u(1));
        theme::shade_accent(draw, start, left, right);
    }
    const float rest_start = knob_x - half + u(8.5F);
    if (right - rest_start >= u(2)) {
        draw->AddRectFilled({rest_start, track_y - u(1)}, {right, track_y + u(1)}, theme::l, u(1));
    }
    handle(draw, {knob_x, track_y}, diameter, theme::accent().start);
    return changed;
}

bool color(ImDrawList* draw, std::string_view label, ColorState& state, ImVec2 min, float width, ImU32 background) {
    const ImVec2 max(min.x + width, min.y + u(color_height(state.expanded)));
    draw->AddRectFilled(min, max, background);

    const float label_w = text_width(Font::regular, 0.75F, tr(label));
    const ImVec2 arrow_min(min.x + u(5) + label_w + u(5), min.y + u(0.5F));
    bool changed = false;

    const auto channel_slider = [&](int channel, float top, std::string_view name) {
        const float left = min.x + u(5);
        const float right = max.x - u(5);
        const float label_h = font_size(0.75F);
        const float track_y = top + u(12.5F) + label_h;
        const float travel_left = min.x + u(9);
        const float travel_right = max.x - u(9);
        float* channels[] = {&state.hue, &state.saturation, &state.brightness, &state.alpha};

        ImGui::PushID(channel);
        button("channel", {min.x, track_y - u(4)}, {width, u(8)});
        const bool hovered = ImGui::IsItemHovered();
        const float hover = animate(ImGui::GetItemID() + 1, hovered ? 1.0F : 0.0F, kHoverSeconds);
        if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            const float next = std::clamp(
                (ImGui::GetIO().MousePos.x - travel_left) / std::max(1.0F, travel_right - travel_left), 0.0F, 1.0F);
            changed |= next != *channels[channel];
            *channels[channel] = next;
        }
        ImGui::PopID();
        text(draw, Font::regular, 0.75F, {left, top + u(5)}, theme::Z, tr(name));

        const auto at_t = [&](float t) {
            float hue = state.hue;
            float saturation = state.saturation;
            float brightness = state.brightness;
            float alpha = 1.0F;
            if (channel == 0) {
                hue = t;
                saturation = brightness = 1.0F;
            } else if (channel == 1) {
                saturation = t;
            } else if (channel == 2) {
                brightness = t;
            } else {
                alpha = t;
            }
            float r = 0.0F;
            float g = 0.0F;
            float b = 0.0F;
            ImGui::ColorConvertHSVtoRGB(hue, saturation, brightness, r, g, b);
            return ImGui::ColorConvertFloat4ToU32({r, g, b, alpha});
        };

        const float diameter = 7.0F + hover;
        const float knob_x = travel_left + (travel_right - travel_left) * *channels[channel];
        const float gap = u(diameter * 0.5F + 0.5F);
        const int steps = channel == 0 ? 12 : 1;
        for (int step = 0; step < steps; ++step) {
            const float t0 = static_cast<float>(step) / static_cast<float>(steps);
            const float t1 = static_cast<float>(step + 1) / static_cast<float>(steps);
            const float x0 = left + (right - left) * t0;
            const float x1 = left + (right - left) * t1;
            const ImU32 a = at_t(t0);
            const ImU32 b = at_t(t1);
            const float cut0 = std::min(x1, knob_x - gap);
            if (cut0 > x0) {
                draw->AddRectFilledMultiColor({x0, track_y - u(1)}, {cut0, track_y + u(1)}, a,
                                              at_t(t0 + (t1 - t0) * (cut0 - x0) / (x1 - x0)),
                                              at_t(t0 + (t1 - t0) * (cut0 - x0) / (x1 - x0)), a);
            }
            const float cut1 = std::max(x0, knob_x + gap);
            if (x1 > cut1) {
                const ImU32 c = at_t(t0 + (t1 - t0) * (cut1 - x0) / (x1 - x0));
                draw->AddRectFilledMultiColor({cut1, track_y - u(1)}, {x1, track_y + u(1)}, c, b, b, c);
            }
        }
        handle(draw, {knob_x, track_y}, diameter, theme::A);
    };

    channel_slider(0, min.y, label);
    if (button("color_expand", arrow_min, {u(10), u(10)})) {
        state.expanded = !state.expanded;
    }
    image_centered(draw, state.expanded ? "upcollapse" : "downexpand",
                   {arrow_min.x + u(5), arrow_min.y + u(5) + u(4.5F)}, 4, 2,
                   ImGui::IsItemHovered() ? theme::A : theme::W);
    const ImVec2 swatch(max.x - u(11), min.y + u(5));
    draw->AddRectFilled(swatch, {swatch.x + u(6), swatch.y + u(6)}, state.rgb(), u(1.5F));
    draw->AddRect(swatch, {swatch.x + u(6), swatch.y + u(6)}, theme::y, u(1.5F), 0, u(0.5F));

    if (state.expanded) {
        channel_slider(1, min.y + u(25), "Saturation");
        channel_slider(2, min.y + u(50), "Vibrance");
        channel_slider(3, min.y + u(75), "Opacity");
    }
    return changed;
}

bool bind(ImDrawList* draw, std::string_view label, std::string_view description, ImGuiKey key, bool capturing,
          ImVec2 min, float width, ImU32 background) {
    const float height = u(toggle_height);
    const ImVec2 max(min.x + width, min.y + height);
    draw->AddRectFilled(min, max, background);

    const bool clicked = button("bind", min, {width, height});
    const bool hovered = ImGui::IsItemHovered();
    if (hovered && !description.empty()) {
        tooltip(tr(description));
    }

    const float mid = min.y + height * 0.5F;
    text_mid(draw, Font::regular, 0.9F, min.x + u(5), mid, theme::Z, tr(label));

    const std::string name =
        key == ImGuiKey_None ? std::string() : truncate(ImGui::GetKeyName(key), Font::regular, 0.8F, u(50));
    const bool iconic = hovered || capturing || name.empty();
    const float chip_w = iconic || name.size() <= 1 ? u(10) : text_width(Font::regular, 0.8F, name) + u(5);
    const ImVec2 chip_max(max.x - u(5), mid + u(5));
    const ImVec2 chip_min(chip_max.x - chip_w, mid - u(5));
    draw->AddRectFilled(chip_min, chip_max, theme::rgb(255, 255, 255, capturing ? 40 : 17), u(1.5F));
    const ImU32 ink = capturing ? theme::accent().start : theme::h;
    const ImVec2 center((chip_min.x + chip_max.x) * 0.5F, mid);
    if (capturing) {
        image_centered(draw, "newclose", center, 5, 5, ink);
    } else if (hovered) {
        image_centered(draw, "newedit", center, 5, 5, theme::A);
    } else if (name.empty()) {
        image_centered(draw, "newbind", center, 5, 5, ink);
    } else {
        text_mid(draw, Font::regular, 0.8F, chip_min.x + (chip_w - text_width(Font::regular, 0.8F, name)) * 0.5F, mid,
                 ink, name);
    }
    return clicked;
}

bool range_slider(ImDrawList* draw, std::string_view label, double& low, double& high, double minimum, double maximum,
                  double step, ImVec2 min, float width, ImU32 background) {
    const float height = u(slider_height);
    const ImVec2 max(min.x + width, min.y + height);
    draw->AddRectFilled(min, max, background);

    const float left = min.x + u(5);
    const float right = max.x - u(5);
    const float label_h = font_size(0.75F);
    const float track_y = min.y + u(12.5F) + label_h;
    const float track_w = right - left;
    const float span = std::max(u(1), track_w - u(8) - u(5));
    const auto ratio = [&](double value) {
        return maximum > minimum ? static_cast<float>((value - minimum) / (maximum - minimum)) : 0.0F;
    };
    const float min_x = left + u(4) + ratio(low) * span;
    const float max_x = min_x + u(5) + (ratio(high) - ratio(low)) * span;

    button("range", {min.x, track_y - u(4)}, {width, u(8)});
    const ImGuiID id = ImGui::GetItemID();
    const bool hovered = ImGui::IsItemHovered();
    ImGuiStorage* storage = ImGui::GetStateStorage();
    const float mouse_x = ImGui::GetIO().MousePos.x;
    if (ImGui::IsItemActivated()) {
        storage->SetBool(id, mouse_x > (min_x + max_x) * 0.5F);
    }
    bool changed = false;
    if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left) && maximum > minimum) {
        if (storage->GetBool(id)) {
            const double next =
                std::max(low, floor_snap((mouse_x - left - u(4) - u(5)) / span, minimum, maximum, step));
            changed = next != high;
            high = next;
        } else {
            const double next = std::min(high, floor_snap((mouse_x - left - u(4)) / span, minimum, maximum, step));
            changed = next != low;
            low = next;
        }
    }

    text(draw, Font::regular, 0.75F, {left, min.y + u(5)}, theme::Z, tr(label));
    const std::string high_text = format_number(high, step);
    const std::string low_text = format_number(low, step);
    const float high_w = text_width(Font::regular, 0.75F, high_text);
    const float low_w = text_width(Font::regular, 0.75F, low_text);
    const float value_y = min.y + u(5);
    text(draw, Font::regular, 0.75F, {right - high_w, value_y}, theme::Z, high_text);
    const float icon_right = right - high_w - u(3);
    image(draw, "newrangeindicator", {icon_right - u(5), value_y + label_h * 0.5F - u(1.4F)}, 5, 2.8F, theme::W);
    text(draw, Font::regular, 0.75F, {icon_right - u(8) - low_w, value_y}, theme::Z, low_text);
    draw->AddRectFilled({right - high_w, value_y + label_h}, {right, value_y + label_h + u(0.5F)}, theme::l);
    draw->AddRectFilled({icon_right - u(8) - low_w, value_y + label_h},
                        {icon_right - u(8), value_y + label_h + u(0.5F)}, theme::l);

    const float min_grow = animate(id + 1, hovered && mouse_x <= (min_x + max_x) * 0.5F ? 1.0F : 0.0F, kHoverSeconds);
    const float max_grow = animate(id + 2, hovered && mouse_x > (min_x + max_x) * 0.5F ? 1.0F : 0.0F, kHoverSeconds);
    if (min_x - u(4) - left >= u(2)) {
        draw->AddRectFilled({left, track_y - u(1)}, {min_x - u(4), track_y + u(1)}, theme::l, u(1));
    }
    const float accent_start = min_x + u(5) + u(min_grow) - u(4);
    const float accent_end = max_x - u(4);
    if (accent_end - accent_start >= u(2)) {
        const int start = draw->VtxBuffer.Size;
        draw->AddRectFilled({accent_start, track_y - u(1)}, {accent_end, track_y + u(1)}, theme::accent().start, u(1));
        theme::shade_accent(draw, start, left, right);
    }
    const float rest_start = max_x + u(6) + u(max_grow) - u(4);
    if (right - rest_start >= u(2)) {
        draw->AddRectFilled({rest_start, track_y - u(1)}, {right, track_y + u(1)}, theme::l, u(1));
    }
    const float min_h = 8.0F + min_grow;
    const float max_h = 8.0F + max_grow;
    image_centered(draw, "rangemin", {min_x, track_y}, min_h * 14.0F / 24.0F, min_h, theme::accent().start);
    image_centered(draw, "rangemax", {max_x, track_y}, max_h * 14.0F / 24.0F, max_h, theme::accent().start);
    return changed;
}

bool mode(ImDrawList* draw, std::string_view label, std::span<const std::string_view> options, int& index, ImVec2 min,
          float width, ImU32 background) {
    const ImVec2 max(min.x + width, min.y + u(mode_height));
    draw->AddRectFilled(min, max, background);
    if (options.empty()) {
        return false;
    }
    index = std::clamp(index, 0, static_cast<int>(options.size()) - 1);

    const ImVec2 box_min(min.x + u(5), min.y + u(3));
    const ImVec2 box_max(max.x - u(6), min.y + u(3) + u(14));
    const bool was_open = ImGui::IsPopupOpen("options");
    const bool clicked = button("mode", box_min, {box_max.x - box_min.x, box_max.y - box_min.y});
    const ImGuiID id = ImGui::GetItemID();
    const bool hovered = ImGui::IsItemHovered();
    ImGuiStorage* storage = ImGui::GetStateStorage();
    const bool closed_by_click = storage->GetBool(id + 3);
    storage->SetBool(id + 3, false);
    if (clicked && !was_open && !closed_by_click) {
        ImGui::OpenPopup("options");
    }
    if (ImGui::IsItemActivated() && was_open) {
        storage->SetBool(id + 3, true);
    }
    const bool popup_open = ImGui::IsPopupOpen("options");
    const float border = animate(id + 1, hovered || popup_open ? 1.0F : 0.0F, kHoverSeconds);

    const float popup_width = box_max.x - box_min.x;
    const float popup_height = std::min(u(120), u(12) * static_cast<float>(options.size()) + u(0.5F));
    const float extended = popup_open ? popup_height : 0.0F;
    draw->AddRectFilled(box_min, {box_max.x, box_max.y + extended}, theme::i, u(2));
    draw->AddRect({box_min.x, box_min.y - u(0.5F)}, {box_max.x, box_max.y + extended},
                  theme::lerp(theme::l, theme::y, border), u(3), 0, u(0.75F));
    const float mid = (box_min.y + box_max.y) * 0.5F + u(0.625F);
    std::string caption(tr(label));
    caption += " - ";
    caption += tr(options[static_cast<std::size_t>(index)]);
    draw->PushClipRect(box_min, {box_max.x - u(10), box_max.y}, true);
    text_mid(draw, Font::regular, 0.85F, min.x + u(10), mid, theme::Z, caption);
    draw->PopClipRect();
    image_centered(draw, popup_open ? "upcollapse" : "downexpand", {max.x - u(14), mid - u(0.625F)}, 2, 2, theme::W);

    bool changed = false;
    ImGui::SetNextWindowPos({box_min.x, box_max.y});
    ImGui::SetNextWindowSize({popup_width, popup_height});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0F, 0.0F});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0F);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, u(3));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, theme::R);
    if (ImGui::BeginPopup("options", ImGuiWindowFlags_NoDecoration)) {
        ImDrawList* popup = ImGui::GetWindowDrawList();
        const ImVec2 origin = ImGui::GetWindowPos();
        const float content = u(12) * static_cast<float>(options.size());
        float scroll = storage->GetFloat(id + 4, 0.0F);
        if (ImGui::IsWindowHovered() && ImGui::GetIO().MouseWheel != 0.0F) {
            scroll -= ImGui::GetIO().MouseWheel * u(12);
        }
        touch_scroll(origin, {origin.x + popup_width, origin.y + popup_height}, scroll);
        scroll = std::clamp(scroll, 0.0F, std::max(0.0F, content - popup_height));
        storage->SetFloat(id + 4, scroll);
        popup->PushClipRect(origin, {origin.x + popup_width, origin.y + popup_height}, true);
        for (int option = 0; option < static_cast<int>(options.size()); ++option) {
            const ImVec2 row_min(origin.x, origin.y + u(12) * static_cast<float>(option) - scroll);
            if (row_min.y + u(12) < origin.y || row_min.y > origin.y + popup_height) {
                continue;
            }
            ImGui::PushID(option);
            if (button("option", row_min, {popup_width - u(1), u(12)})) {
                changed = option != index;
                index = option;
                ImGui::CloseCurrentPopup();
            }
            const bool option_hovered = ImGui::IsItemHovered();
            ImGui::PopID();
            if (option_hovered) {
                popup->AddRectFilled({row_min.x + u(0.5F), row_min.y},
                                     {row_min.x + popup_width - u(1), row_min.y + u(12)}, theme::m);
            }
            text_mid(popup, Font::regular, 0.85F, row_min.x + u(5), row_min.y + u(6),
                     option_hovered ? theme::A : theme::Z, tr(options[static_cast<std::size_t>(option)]));
        }
        popup->PopClipRect();
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
    return changed;
}

}
