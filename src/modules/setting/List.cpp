#include "modules/setting/List.hpp"

#include "platform/config/Profile.hpp"

#include <cctype>
#include <utility>

namespace bigtittes::client::feature::setting {
namespace {

constexpr char kEntrySeparator = ',';
constexpr char kStateSeparator = '|';

}

List::List(feature::Base& owner, std::string id, std::string name, std::vector<std::string> fallback)
    : Base(owner, std::move(id), std::move(name), Kind::list), fallback_(std::move(fallback)) {
    for (const auto& entry : fallback_) {
        entries_.push_back({entry, true});
    }
    register_setting();
}

std::string List::display_title() const {
    std::string lower;
    for (const char c : name()) {
        lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    if (lower.find("whitelist") != std::string::npos) {
        return "Whitelist";
    }
    if (lower.find("blacklist") != std::string::npos) {
        return "Blacklist";
    }
    if (lower.find("allowed") != std::string::npos) {
        return "Allowed Items";
    }
    if (lower.find("blocked") != std::string::npos) {
        return "Blocked Items";
    }
    if (!lower.empty()) {
        lower[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(lower[0])));
    }
    return lower;
}

bool List::blocked() const {
    std::string lower;
    for (const char c : name()) {
        lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return lower.find("blacklist") != std::string::npos || lower.find("blocked") != std::string::npos;
}

std::string List::enabled_names() const {
    std::string names;
    for (const auto& entry : entries_) {
        if (entry.enabled) {
            names += names.empty() ? "" : ",";
            names += entry.name;
        }
    }
    return names;
}

void List::add(std::string_view name) {
    while (!name.empty() && name.front() == ' ') {
        name.remove_prefix(1);
    }
    while (!name.empty() && name.back() == ' ') {
        name.remove_suffix(1);
    }
    if (name.empty() || name.find(kEntrySeparator) != std::string_view::npos ||
        name.find(kStateSeparator) != std::string_view::npos) {
        return;
    }
    for (const auto& entry : entries_) {
        if (entry.name == name) {
            return;
        }
    }
    entries_.push_back({std::string(name), true});
    save();
}

void List::remove(std::size_t index) {
    if (index < entries_.size()) {
        entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(index));
        save();
    }
}

void List::toggle(std::size_t index) {
    if (index < entries_.size()) {
        entries_[index].enabled = !entries_[index].enabled;
        save();
    }
}

void List::load() {
    const std::string stored = platform::config::get_string(config_key(), "\x01");
    if (stored == "\x01") {
        return;
    }
    entries_.clear();
    std::size_t start = 0;
    while (start < stored.size()) {
        const std::size_t end = std::min(stored.find(kEntrySeparator, start), stored.size());
        const std::string_view item = std::string_view(stored).substr(start, end - start);
        start = end + 1;
        std::string_view name = item;
        bool enabled = true;
        if (const std::size_t state = item.rfind(kStateSeparator); state != std::string_view::npos) {
            name = item.substr(0, state);
            enabled = item.substr(state + 1) != "0";
        }
        while (!name.empty() && name.front() == ' ') {
            name.remove_prefix(1);
        }
        if (!name.empty()) {
            entries_.push_back({std::string(name), enabled});
        }
    }
}

void List::save() const {
    std::string stored;
    for (const auto& entry : entries_) {
        stored += stored.empty() ? "" : ",";
        stored += entry.name;
        stored += kStateSeparator;
        stored += entry.enabled ? '1' : '0';
    }
    platform::config::set_string(config_key(), stored);
}

}
