#include "modules/Base.hpp"

#include "platform/config/Profile.hpp"

#include <utility>

namespace bigtittes::client::feature {

Base::Base(std::string id, std::string name, Category category)
    : id_(std::move(id)), name_(std::move(name)), category_(category) {
    enabled_ = platform::config::get_bool(id_ + ".enabled", false);
    bind_ = platform::config::get_integer(id_ + ".bind", 0);
    favorite_ = platform::config::get_bool(id_ + ".favorite", false);
}

std::string_view Base::id() const {
    return id_;
}
std::string_view Base::name() const {
    return name_;
}
Category Base::category() const {
    return category_;
}
bool Base::is_enabled() const {
    return enabled_;
}
int Base::bind() const {
    return bind_;
}
bool Base::is_favorite() const {
    return favorite_;
}
std::span<setting::Base* const> Base::settings() const {
    return settings_;
}

void Base::add_setting(setting::Base& setting) {
    setting.bind(id_);
    settings_.push_back(&setting);
}

// off without saving it, so the module comes back on by itself on a build it works with
void Base::mark_broken() {
    broken_ = true;
    enabled_ = false;
}

void Base::set_enabled(bool enabled) {
    if (enabled_ == enabled || (enabled && broken_)) {
        return;
    }

    enabled_ = enabled;
    platform::config::set_bool(id_ + ".enabled", enabled_);

    if (enabled_) {
        on_enable();
    } else {
        on_disable();
    }
}

void Base::set_bind(int key) {
    bind_ = key;
    platform::config::set_number(id_ + ".bind", static_cast<double>(key));
}

void Base::default_enabled(bool enabled) {
    default_enabled_ = enabled;
    enabled_ = platform::config::get_bool(id_ + ".enabled", enabled);
}

void Base::default_bind(int key) {
    default_bind_ = key;
    if (platform::config::get_integer(id_ + ".bind", -1) < 0) {
        bind_ = key;
    }
}

void Base::reload(bool enabled_state) {
    const int stored = platform::config::get_integer(id_ + ".bind", -1);
    bind_ = stored < 0 ? default_bind_ : stored;
    favorite_ = platform::config::get_bool(id_ + ".favorite", false);
    for (auto* setting : settings_) {
        setting->reload();
    }
    if (enabled_state) {
        set_enabled(platform::config::get_bool(id_ + ".enabled", default_enabled_));
    }
}

void Base::set_favorite(bool favorite) {
    favorite_ = favorite;
    platform::config::set_bool(id_ + ".favorite", favorite);
}

}
