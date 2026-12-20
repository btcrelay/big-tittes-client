#include "rendering/ui/TouchButtons.hpp"

#include "modules/Manager.hpp"
#include "platform/config/Profile.hpp"
#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/ClickGui.hpp"
#include "rendering/ui/Theme.hpp"

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <utility>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace bigtittes::rendering::ui::touch_buttons {
namespace {

using namespace canvas;

// glyphs from .dev/tools/glyphs/generate.py, one per module; anything unlisted gets the star
constexpr std::pair<std::string_view, std::string_view> kIcons[]{
    {"combat.killaura", "skull"},      {"combat.autoclicker", "sword"},
    {"combat.aimassist", "crosshair"}, {"combat.triggerbot", "lightning"},
    {"combat.reach", "trident"},       {"combat.velocity", "shield"},
    {"combat.sprint", "speed"},        {"combat.wtap", "wing"},
    {"combat.jumpreset", "jump"},      {"combat.rightclicker", "bow"},
    {"movement.scaffold", "cube"},     {"misc.fastplace", "clock"},
    {"movement.safewalk", "boots"},    {"player.autoarmor", "chestplate"},
    {"misc.autotool", "pickaxe"},      {"misc.cheststeal", "chest"},
    {"misc.xray", "diamond"},          {"visual.fullbright", "sun"},
    {"misc.antibot", "eye"},
};

constexpr float kSize = 30.0F;
constexpr float kIcon = 17.0F;
constexpr float kPadding = 9.0F;
constexpr float kSlop = 4.0F;
constexpr float kOutline = 1.75F;

struct Pin {
    bool loaded = false;
    bool shown = false;
    bool name = false;
    ImVec2 position{-1.0F, -1.0F};
};

std::unordered_map<const client::feature::Base*, Pin> pins;
const client::feature::Base* dragging = nullptr;
bool moved = false;

// hit testing runs on the ui thread between frames
std::mutex rects_mutex;
std::vector<ImVec4> rects;

std::string key(const client::feature::Base& feature, std::string_view field) {
    std::string value("touch.");
    value += feature.id();
    value += '.';
    value += field;
    return value;
}

Pin& pin_of(const client::feature::Base& feature) {
    Pin& pin = pins[&feature];
    if (!pin.loaded) {
        pin.loaded = true;
        pin.shown = platform::config::get_bool(key(feature, "shown"), false);
        pin.name = platform::config::get_bool(key(feature, "name"), false);
        pin.position = {static_cast<float>(platform::config::get_number(key(feature, "x"), -1.0)),
                        static_cast<float>(platform::config::get_number(key(feature, "y"), -1.0))};
    }
    return pin;
}

void save_position(const client::feature::Base& feature, const Pin& pin) {
    platform::config::set_number(key(feature, "x"), pin.position.x);
    platform::config::set_number(key(feature, "y"), pin.position.y);
}

}

bool is_shown(const client::feature::Base& feature) {
    return pin_of(feature).shown;
}

void set_shown(const client::feature::Base& feature, bool shown) {
    pin_of(feature).shown = shown;
    platform::config::set_bool(key(feature, "shown"), shown);
}

bool shows_name(const client::feature::Base& feature) {
    return pin_of(feature).name;
}

void set_shows_name(const client::feature::Base& feature, bool name) {
    pin_of(feature).name = name;
    platform::config::set_bool(key(feature, "name"), name);
}

std::string icon_name(const client::feature::Base& feature) {
    for (const auto& [id, glyph] : kIcons) {
        if (id == feature.id()) {
            return "glyph_" + std::string(glyph);
        }
    }
    return "glyph_star";
}

void render() {
    std::vector<ImVec4> drawn;
    if (!touch_screen()) {
        std::lock_guard lock(rects_mutex);
        rects.clear();
        return;
    }
    fit_to_display(true);
    theme::sync();
    ImGuiIO& io = ImGui::GetIO();
    const float screen_w = io.DisplaySize.x / unit();
    const float screen_h = io.DisplaySize.y / unit();
    // new buttons stack down the right edge until they're placed
    float next_y = 40.0F;

    for (const auto& owned : client::feature::Manager::instance().features()) {
        client::feature::Base& feature = *owned;
        Pin& pin = pin_of(feature);
        if (!pin.shown) {
            continue;
        }
        const std::string_view label = feature.name();
        const float width = pin.name ? text_width(Font::regular, 0.95F, label) / unit() + kPadding * 2.0F : kSize;
        if (pin.position.x < 0.0F) {
            pin.position = {screen_w - width - 10.0F, next_y};
            next_y += kSize + 6.0F;
            save_position(feature, pin);
        }
        pin.position.x = std::clamp(pin.position.x, 0.0F, std::max(0.0F, screen_w - width));
        pin.position.y = std::clamp(pin.position.y, 0.0F, std::max(0.0F, screen_h - kSize));

        const ImVec2 min(u(pin.position.x), u(pin.position.y));
        const ImVec2 size(u(width), u(kSize));
        const ImVec2 max(min.x + size.x, min.y + size.y);
        ImGui::PushID(&feature);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0F, 0.0F});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0F);
        ImGui::SetNextWindowPos({min.x - u(3), min.y - u(3)});
        ImGui::SetNextWindowSize({size.x + u(6), size.y + u(6)});
        std::string window("##touch_");
        window += feature.id();
        ImGui::Begin(window.c_str(), nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
                         ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoFocusOnAppearing |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        ImGui::SetCursorScreenPos(min);
        ImGui::InvisibleButton("button", size);
        const bool pressed = ImGui::IsItemActive();
        // a module the button drives (freelook) hears the press itself; a drag lets go of it
        const bool drives = feature.bind_activates();
        if (drives && ImGui::IsItemActivated()) {
            feature.bind_input(true);
        }
        if (pressed && ImGui::IsMouseDragging(ImGuiMouseButton_Left, u(kSlop))) {
            if (drives && dragging != &feature) {
                feature.bind_input(false);
            }
            dragging = &feature;
            moved = true;
        }
        if (pressed && dragging == &feature) {
            pin.position.x += io.MouseDelta.x / unit();
            pin.position.y += io.MouseDelta.y / unit();
        }
        if (ImGui::IsItemDeactivated()) {
            if (dragging == &feature && moved) {
                save_position(feature, pin);
            } else if (drives) {
                feature.bind_input(false);
            } else if (ImGui::IsItemHovered()) {
                toggle_module(feature);
            }
            dragging = nullptr;
            moved = false;
        }

        const bool enabled = feature.is_enabled();
        const float radius = u(6);
        draw->AddRectFilled(min, max, pressed ? theme::m : theme::rgb(20, 20, 20, 190), radius);
        if (enabled) {
            const int start = draw->VtxBuffer.Size;
            draw->AddRect(min, max, theme::accent().start, radius, 0, u(kOutline));
            theme::shade_accent(draw, start, min.x, max.x);
        } else {
            draw->AddRect(min, max, theme::rgb(255, 255, 255, 40), radius, 0, u(0.75F));
        }
        const ImU32 ink = enabled ? theme::A : theme::rgb(255, 255, 255, 170);
        if (pin.name) {
            text_mid(draw, Font::regular, 0.95F, min.x + (size.x - text_width(Font::regular, 0.95F, label)) * 0.5F,
                     (min.y + max.y) * 0.5F, ink, label);
        } else {
            image_centered(draw, icon_name(feature), {(min.x + max.x) * 0.5F, (min.y + max.y) * 0.5F}, kIcon, kIcon,
                           ink);
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
        ImGui::PopID();
        drawn.push_back({min.x - u(3), min.y - u(3), size.x + u(6), size.y + u(6)});
    }
    std::lock_guard lock(rects_mutex);
    rects = std::move(drawn);
}

bool contains(float x, float y) {
    std::lock_guard lock(rects_mutex);
    return std::any_of(rects.begin(), rects.end(), [x, y](const ImVec4& rect) {
        return x >= rect.x && y >= rect.y && x <= rect.x + rect.z && y <= rect.y + rect.w;
    });
}

void forget() {
    pins.clear();
}

}
