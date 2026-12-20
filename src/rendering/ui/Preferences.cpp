#include "rendering/ui/Preferences.hpp"

#include "platform/config/Profile.hpp"

#include <algorithm>
#include <cmath>

namespace bigtittes::rendering::ui::preferences {
namespace {

Values values;

std::array<float, 4> to_array(ImU32 color) {
    const ImVec4 value = ImGui::ColorConvertU32ToFloat4(color);
    return {value.x, value.y, value.z, value.w};
}

ImU32 from_array(const std::array<float, 4>& value) {
    return ImGui::ColorConvertFloat4ToU32({value[0], value[1], value[2], value[3]});
}

}

void load() {
    const Values fallback;
    values.gradient = platform::config::get_bool("gui.gradient", fallback.gradient);
    values.accent = from_array(platform::config::get_color("gui.accent", to_array(fallback.accent)));
    values.gradient_end = from_array(platform::config::get_color("gui.gradient_end", to_array(fallback.gradient_end)));
    const int language = platform::config::get_integer("gui.language", 0);
    values.language = std::clamp(language, 0, static_cast<int>(language_codes.size()) - 1);
    const int bind = platform::config::get_integer("gui.bind", fallback.bind);
    values.notifications = platform::config::get_bool("gui.notifications", fallback.notifications);
    values.toggle_alerts = platform::config::get_bool("gui.toggle_alerts", fallback.toggle_alerts);
    values.show_tooltips = platform::config::get_bool("gui.show_tooltips", fallback.show_tooltips);
    values.show_legit_mode = platform::config::get_bool("gui.show_legit_mode", fallback.show_legit_mode);
    values.bind = bind >= ImGuiKey_NamedKey_BEGIN && bind < ImGuiKey_NamedKey_END ? static_cast<ImGuiKey>(bind) : fallback.bind;
}

const Values& get() {
    return values;
}

void set_gradient(bool gradient) {
    values.gradient = gradient;
    platform::config::set_bool("gui.gradient", gradient);
}

void set_accent(ImU32 color) {
    values.accent = color;
    platform::config::set_color("gui.accent", to_array(color));
}

void set_gradient_end(ImU32 color) {
    values.gradient_end = color;
    platform::config::set_color("gui.gradient_end", to_array(color));
}

void set_language(int index) {
    values.language = std::clamp(index, 0, static_cast<int>(language_codes.size()) - 1);
    platform::config::set_number("gui.language", values.language);
}

void set_bind(ImGuiKey key) {
    values.bind = key;
    platform::config::set_number("gui.bind", static_cast<double>(key));
}

void set_notifications(bool enabled) {
    values.notifications = enabled;
    platform::config::set_bool("gui.notifications", enabled);
}

void set_toggle_alerts(bool enabled) {
    values.toggle_alerts = enabled;
    platform::config::set_bool("gui.toggle_alerts", enabled);
}

void set_show_legit_mode(bool enabled) {
    values.show_legit_mode = enabled;
    platform::config::set_bool("gui.show_legit_mode", enabled);
}

void set_show_tooltips(bool enabled) {
    values.show_tooltips = enabled;
    platform::config::set_bool("gui.show_tooltips", enabled);
}

}
