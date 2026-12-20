#include "client/friends/Friends.hpp"

#include "platform/config/Profile.hpp"

#include <algorithm>
#include <optional>
#include <atomic>
#include <cctype>
#include <mutex>

namespace bigtittes::client::friends {
namespace {

constexpr std::string_view kSection = "\xC2\xA7";
constexpr std::size_t kMaxFriends = 100;

std::mutex mutex;
Settings current;
std::vector<Friend> entries;
std::atomic_bool crosshair_toggle = false;

std::string lower(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

// one friend per line, tab separated, so names never need escaping
void save_locked() {
    std::string text;
    for (const Friend& entry : entries) {
        text += entry.name + '\t' + entry.alias + '\t' + (entry.targeted ? '1' : '0') + '\n';
    }
    platform::config::set_string("friends.list", text);
}

// walks the tag's words (colour codes dropped, letters, digits and _ kept) and compares each one against the name as it
// goes, ignoring case; this runs per player per tick and per target per frame, so it builds no strings
bool has_word(std::string_view tag, std::string_view name) {
    if (name.empty()) {
        return false;
    }
    std::size_t matched = 0;
    bool mismatch = false;
    bool in_word = false;
    for (std::size_t at = 0; at < tag.size(); ++at) {
        if (tag.substr(at, kSection.size()) == kSection) {
            at += kSection.size();
            continue;
        }
        const unsigned char c = static_cast<unsigned char>(tag[at]);
        if (std::isalnum(c) || c == '_') {
            in_word = true;
            if (!mismatch && matched < name.size() &&
                std::tolower(c) == std::tolower(static_cast<unsigned char>(name[matched]))) {
                ++matched;
            } else {
                mismatch = true;
            }
        } else if (in_word) {
            if (!mismatch && matched == name.size()) {
                return true;
            }
            matched = 0;
            mismatch = false;
            in_word = false;
        }
    }
    return in_word && !mismatch && matched == name.size();
}

void add_locked(std::string name, std::string alias) {
    const std::string key = lower(name);
    std::erase_if(entries, [&key](const Friend& entry) {
        return lower(entry.name) == key;
    });
    if (entries.size() < kMaxFriends) {
        entries.push_back({std::move(name), std::move(alias), true});
    }
    save_locked();
}

}

void load() {
    std::lock_guard lock(mutex);
    current.use_friends = platform::config::get_bool("friends.use_friends", true);
    current.use_alias = platform::config::get_bool("friends.use_alias", true);
    current.recolor_visuals = platform::config::get_bool("friends.recolor_visuals", true);
    current.color = platform::config::get_color("friends.color", Settings{}.color);
    current.bind = platform::config::get_integer("friends.bind", 0);
    entries.clear();
    const std::string text = platform::config::get_string("friends.list", "");
    std::size_t start = 0;
    while (start < text.size() && entries.size() < kMaxFriends) {
        const std::size_t end = std::min(text.find('\n', start), text.size());
        const std::string_view line(text.data() + start, end - start);
        const std::size_t first = line.find('\t');
        const std::size_t second = first == std::string_view::npos ? first : line.find('\t', first + 1);
        if (second != std::string_view::npos && first > 0) {
            entries.push_back({std::string(line.substr(0, first)),
                               std::string(line.substr(first + 1, second - first - 1)),
                               line.substr(second + 1) != "0"});
        }
        start = end + 1;
    }
}

Settings settings() {
    std::lock_guard lock(mutex);
    return current;
}

void set_use_friends(bool enabled) {
    std::lock_guard lock(mutex);
    current.use_friends = enabled;
    platform::config::set_bool("friends.use_friends", enabled);
}

void set_use_alias(bool enabled) {
    std::lock_guard lock(mutex);
    current.use_alias = enabled;
    platform::config::set_bool("friends.use_alias", enabled);
}

void set_recolor_visuals(bool enabled) {
    std::lock_guard lock(mutex);
    current.recolor_visuals = enabled;
    platform::config::set_bool("friends.recolor_visuals", enabled);
}

void set_color(const std::array<float, 4>& color) {
    std::lock_guard lock(mutex);
    current.color = color;
    platform::config::set_color("friends.color", color);
}

void set_bind(int key) {
    std::lock_guard lock(mutex);
    current.bind = key;
    platform::config::set_number("friends.bind", key);
}

std::vector<Friend> list() {
    std::lock_guard lock(mutex);
    return entries;
}

void add(std::string_view input) {
    const std::size_t begin = input.find_first_not_of(' ');
    if (begin == std::string_view::npos) {
        return;
    }
    input.remove_prefix(begin);
    const std::size_t space = input.find(' ');
    std::string name(input.substr(0, space));
    std::string alias = name;
    if (space != std::string_view::npos) {
        const std::string_view rest = input.substr(space + 1);
        const std::size_t alias_begin = rest.find_first_not_of(' ');
        if (alias_begin != std::string_view::npos) {
            alias = std::string(rest.substr(alias_begin, rest.find(' ', alias_begin) - alias_begin));
        }
    }
    std::lock_guard lock(mutex);
    add_locked(std::move(name), std::move(alias));
}

void remove(std::size_t index) {
    std::lock_guard lock(mutex);
    if (index < entries.size()) {
        entries.erase(entries.begin() + static_cast<std::ptrdiff_t>(index));
        save_locked();
    }
}

void toggle_targeted(std::size_t index) {
    std::lock_guard lock(mutex);
    if (index < entries.size()) {
        entries[index].targeted = !entries[index].targeted;
        save_locked();
    }
}

bool toggle(std::string_view name) {
    std::lock_guard lock(mutex);
    const std::string key = lower(name);
    const auto found = std::find_if(entries.begin(), entries.end(), [&key](const Friend& entry) {
        return lower(entry.name) == key;
    });
    if (found != entries.end()) {
        entries.erase(found);
        save_locked();
        return false;
    }
    add_locked(std::string(name), std::string(name));
    return true;
}

std::string shown_name(const Friend& entry) {
    const bool alias = settings().use_alias && entry.alias != entry.name && !entry.alias.empty();
    return alias ? "*" + entry.alias : entry.name;
}

std::optional<Friend> find_friend(std::string_view name_tag) {
    std::lock_guard lock(mutex);
    if (!current.use_friends || entries.empty() || name_tag.empty()) {
        return std::nullopt;
    }
    for (const Friend& entry : entries) {
        if (entry.targeted && has_word(name_tag, entry.name)) {
            return entry;
        }
    }
    return std::nullopt;
}

bool is_friend(std::string_view name_tag) {
    std::lock_guard lock(mutex);
    if (!current.use_friends || entries.empty() || name_tag.empty()) {
        return false;
    }
    for (const Friend& entry : entries) {
        if (entry.targeted && has_word(name_tag, entry.name)) {
            return true;
        }
    }
    return false;
}

void request_crosshair_toggle() {
    crosshair_toggle = true;
}

bool take_crosshair_toggle() {
    return crosshair_toggle.exchange(false);
}

}
