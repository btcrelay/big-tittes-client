#include "modules/setting/Color.hpp"

#include "platform/config/Profile.hpp"

#include <algorithm>
#include <utility>

namespace bigtittes::client::feature::setting {

Color::Color(feature::Base& owner, std::string id, std::string name, Value fallback)
    : Base(owner, std::move(id), std::move(name), Kind::color), fallback_(fallback), value_(fallback) {
    register_setting();
}

void Color::load() {
    value_ = platform::config::get_color(config_key(), fallback_);
}

const Color::Value& Color::value() const {
    return value_;
}

void Color::set_value(Value value) {
    for (auto& channel : value) {
        channel = std::clamp(channel, 0.0F, 1.0F);
    }
    value_ = value;
    platform::config::set_color(config_key(), value_);
}

}
