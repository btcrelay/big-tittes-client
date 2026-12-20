#include "modules/setting/Boolean.hpp"

#include "modules/setting/List.hpp"
#include "platform/config/Profile.hpp"

#include <utility>

namespace bigtittes::client::feature::setting {

Boolean::Boolean(feature::Base& owner, std::string id, std::string name, bool fallback)
    : Base(owner, std::move(id), std::move(name), Kind::boolean), fallback_(fallback), value_(fallback) {
    register_setting();
}

void Boolean::load() {
    value_ = platform::config::get_bool(config_key(), fallback_);
}

bool Boolean::value() const {
    return value_;
}

void Boolean::set_value(bool value) {
    value_ = value;
    platform::config::set_bool(config_key(), value_);
}

void Boolean::set_compact_list(List& list) {
    compact_list_ = &list;
    list.set_compact(true);
    list.depends_on(*this);
}

}
