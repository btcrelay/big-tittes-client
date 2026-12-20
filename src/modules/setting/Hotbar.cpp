#include "modules/setting/Hotbar.hpp"

#include "platform/config/Profile.hpp"

#include <charconv>
#include <string_view>
#include <utility>

namespace bigtittes::client::feature::setting {
namespace {

// "selected;name:aux,name:aux,...;..." with nine slots a layout, an empty name for an empty slot
constexpr char kLayoutSeparator = ';';
constexpr char kSlotSeparator = ',';
constexpr char kAuxSeparator = ':';

std::vector<std::string_view> split(std::string_view text, char separator) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = std::min(text.find(separator, start), text.size());
        parts.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return parts;
}

int to_int(std::string_view text, int fallback) {
    int value = fallback;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc() ? value : fallback;
}

}

Hotbar::Hotbar(feature::Base& owner, std::string id, std::string name)
    : Base(owner, std::move(id), std::move(name), Kind::hotbar) {
    register_setting();
}

Hotbar::Layout Hotbar::active() const {
    std::lock_guard lock(mutex_);
    return selected_ < layouts_.size() ? layouts_[selected_] : Layout{};
}

void Hotbar::add_layout() {
    std::lock_guard lock(mutex_);
    layouts_.emplace_back();
    if (layouts_.size() == 1) {
        selected_ = 0;
    }
    save();
}

void Hotbar::remove_layout(std::size_t index) {
    std::lock_guard lock(mutex_);
    if (index >= layouts_.size()) {
        return;
    }
    // removing the selected one falls back to the first, like the original
    if (index == selected_) {
        selected_ = 0;
    } else if (index < selected_) {
        --selected_;
    }
    layouts_.erase(layouts_.begin() + static_cast<std::ptrdiff_t>(index));
    save();
}

void Hotbar::select(std::size_t index) {
    std::lock_guard lock(mutex_);
    if (index < layouts_.size()) {
        selected_ = index;
        save();
    }
}

void Hotbar::set_rule(std::size_t layout, std::size_t slot, Rule rule) {
    std::lock_guard lock(mutex_);
    if (layout < layouts_.size() && slot < 9) {
        layouts_[layout][slot] = std::move(rule);
        save();
    }
}

void Hotbar::load() {
    std::lock_guard lock(mutex_);
    const std::string stored = platform::config::get_string(config_key(), "\x01");
    if (stored == "\x01") {
        return;
    }
    layouts_.clear();
    const auto parts = split(stored, kLayoutSeparator);
    selected_ = static_cast<std::size_t>(std::max(0, to_int(parts.front(), 0)));
    for (std::size_t index = 1; index < parts.size(); ++index) {
        Layout layout{};
        const auto slots = split(parts[index], kSlotSeparator);
        for (std::size_t slot = 0; slot < slots.size() && slot < layout.size(); ++slot) {
            const auto fields = split(slots[slot], kAuxSeparator);
            layout[slot].name = std::string(fields.front());
            layout[slot].aux = fields.size() > 1 ? to_int(fields[1], -1) : -1;
        }
        layouts_.push_back(layout);
    }
    if (selected_ >= layouts_.size()) {
        selected_ = 0;
    }
}

void Hotbar::save() const {
    std::string stored = std::to_string(selected_);
    for (const Layout& layout : layouts_) {
        stored += kLayoutSeparator;
        for (std::size_t slot = 0; slot < layout.size(); ++slot) {
            if (slot > 0) {
                stored += kSlotSeparator;
            }
            stored += layout[slot].name;
            stored += kAuxSeparator;
            stored += std::to_string(layout[slot].aux);
        }
    }
    platform::config::set_string(config_key(), stored);
}

}
