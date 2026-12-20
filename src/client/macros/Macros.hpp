#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bigtittes::client::macros {

enum class Kind { item, fishing_rod, command };

struct Macro {
    std::string name;
    int bind = 0;
    double delay_low = 100.0;
    double delay_high = 200.0;
    bool double_click = false;
    double double_click_low = 100.0;
    double double_click_high = 200.0;
};

// "/..." sends the line as a command, "fishing rod..." is the rod macro, anything else names a hotbar item
[[nodiscard]] Kind kind_of(std::string_view name);

void load();
[[nodiscard]] std::vector<Macro> list();
[[nodiscard]] bool exists(std::string_view name);
void add(Macro macro);
void update(std::size_t index, const Macro& macro);
void remove(std::size_t index);

// a bound key went off outside the menu; the game thread starts the first macro on it that can run
void trigger(int bind);
[[nodiscard]] std::optional<int> take_trigger();

}
