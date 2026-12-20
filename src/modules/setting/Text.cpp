#include "modules/setting/Text.hpp"

#include "platform/config/Profile.hpp"

#include <utility>

namespace bigtittes::client::feature::setting {

Text::Text(feature::Base& owner, std::string id, std::string name, std::string fallback)
    : Base(owner, std::move(id), std::move(name), Kind::text), fallback_(std::move(fallback)), value_(fallback_) {
    register_setting();
}

void Text::load() {
    value_ = platform::config::get_string(config_key(), fallback_);
}

void Text::set_value(std::string value) {
    value_ = std::move(value);
    platform::config::set_string(config_key(), value_);
}

}
