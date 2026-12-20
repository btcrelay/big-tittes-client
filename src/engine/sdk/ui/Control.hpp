#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace bigtittes::engine::sdk::ui {

[[nodiscard]] std::uintptr_t hud_root(std::uintptr_t screen_view);
// the screen's root control name ("hud_screen", "default", ...), empty when unreadable
[[nodiscard]] std::string screen_name(std::uintptr_t screen_view);
[[nodiscard]] std::string name(std::uintptr_t control);
[[nodiscard]] std::vector<std::uintptr_t> children(std::uintptr_t control);
[[nodiscard]] std::uintptr_t child(std::uintptr_t control, std::string_view wanted);
[[nodiscard]] std::uintptr_t find(std::uintptr_t control, std::string_view wanted, int depth = 12);
[[nodiscard]] bool visible(std::uintptr_t control);
void set_visible(std::uintptr_t control, bool visible);
[[nodiscard]] std::uintptr_t label_text(std::uintptr_t control);

}
