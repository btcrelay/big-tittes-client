#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace bigtittes::client::profiles {

struct Profile {
    std::string id;
    std::string name;
    int bind = 0;
    bool visible = true;
    // ms since the epoch, last time its state was saved
    std::int64_t updated = 0;
};

inline constexpr std::size_t kMaxName = 48;

// after the features exist: the first run makes the preset profiles, later runs keep the live state as the active one
void init();

[[nodiscard]] std::vector<Profile> list();
[[nodiscard]] Profile active();
[[nodiscard]] bool is_active(std::string_view id);
[[nodiscard]] bool name_taken(std::string_view name);

// saves the active profile, then loads id into the live settings
void select(std::string_view id);
void rename(std::string_view id, std::string_view name);
void set_bind(std::string_view id, int key);
void set_visible(std::string_view id, bool visible);
void move(std::string_view id, std::size_t index);
// the active profile can't be removed
void remove(std::string_view id);

// non-hud modules the profile has switched on, by name
[[nodiscard]] std::vector<std::string> enabled_modules(std::string_view id);
// switches those modules back on
void enable_modules(std::string_view id);

// creating copies the current setup into a draft that is active until it gets a name or gets dropped
void begin_draft();
[[nodiscard]] bool drafting();
// false when the name is blank or already used
bool commit_draft(std::string_view name);
void discard_draft();

[[nodiscard]] bool auto_load();
void set_auto_load(bool enabled);
[[nodiscard]] bool frames_per_profile();
void set_frames_per_profile(bool enabled);

// bumps every time a profile gets loaded, so cached frame state knows to re-read it
[[nodiscard]] std::uint64_t generation();

}
