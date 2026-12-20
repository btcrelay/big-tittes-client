#pragma once

#include <imgui.h>

#include <array>
#include <span>
#include <string_view>

namespace bigtittes::rendering::ui::preferences {

inline constexpr std::array<std::string_view, 5> language_codes{"en", "fr", "zh", "es", "pt"};
inline constexpr std::array<std::string_view, 5> language_names{"English", "Français", "中文", "Español", "Português"};
inline constexpr std::array<std::string_view, 2> accent_modes{"Solid", "Gradient"};

struct Values {
    bool gradient = true;
    ImU32 accent = IM_COL32(252, 196, 25, 255);
    ImU32 gradient_end = IM_COL32(226, 50, 190, 255);
    int language = 0;
    ImGuiKey bind = ImGuiKey_RightShift;
    bool notifications = true;
    bool toggle_alerts = false;
    bool show_tooltips = true;
    bool show_legit_mode = true;
};

void load();
[[nodiscard]] const Values& get();

void set_gradient(bool gradient);
void set_accent(ImU32 color);
void set_gradient_end(ImU32 color);
void set_language(int index);
void set_bind(ImGuiKey key);
void set_notifications(bool enabled);
void set_toggle_alerts(bool enabled);
void set_show_tooltips(bool enabled);
void set_show_legit_mode(bool enabled);

}
