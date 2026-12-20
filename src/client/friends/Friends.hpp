#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bigtittes::client::friends {

struct Friend {
    std::string name;
    std::string alias;
    // inactive friends stay listed but get targeted like anyone else
    bool targeted = true;
};

struct Settings {
    bool use_friends = true;
    bool use_alias = true;
    bool recolor_visuals = true;
    std::array<float, 4> color{66.0F / 255.0F, 244.0F / 255.0F, 137.0F / 255.0F, 1.0F};
    int bind = 0;
};

void load();
[[nodiscard]] Settings settings();
void set_use_friends(bool enabled);
void set_use_alias(bool enabled);
void set_recolor_visuals(bool enabled);
void set_color(const std::array<float, 4>& color);
void set_bind(int key);

[[nodiscard]] std::vector<Friend> list();
// "name alias" like the add box; a name already listed is replaced
void add(std::string_view input);
void remove(std::size_t index);
void toggle_targeted(std::size_t index);
// adds the name, or removes it when listed; true when it was added
bool toggle(std::string_view name);
[[nodiscard]] std::string shown_name(const Friend& entry);

// the active friend whose name appears in the name tag
[[nodiscard]] std::optional<Friend> find_friend(std::string_view name_tag);
// true for an active friend whose name appears as a word in the name tag (colour codes and case ignored)
[[nodiscard]] bool is_friend(std::string_view name_tag);

// the add-friend bind asks the game thread to toggle whoever is under the crosshair
void request_crosshair_toggle();
[[nodiscard]] bool take_crosshair_toggle();

}
