#include "modules/setting/Mode.hpp"

#include "platform/config/Profile.hpp"

#include <algorithm>
#include <utility>

namespace bigtittes::client::feature::setting {

Mode::Mode(feature::Base& owner, std::string id, std::string name, std::vector<std::string_view> options, int fallback)
    : Base(owner, std::move(id), std::move(name), Kind::mode),
      options_(std::move(options)),
      fallback_(fallback),
      index_(fallback) {
    register_setting();
}

void Mode::load() {
    index_ = normalize(platform::config::get_integer(config_key(), fallback_));
}

int Mode::index() const {
    return index_;
}
std::string_view Mode::value() const {
    return options_.empty() ? std::string_view{} : options_[static_cast<std::size_t>(index_)];
}
std::span<const std::string_view> Mode::options() const {
    return options_;
}

void Mode::set_index(int index) {
    index_ = normalize(index);
    platform::config::set_number(config_key(), index_);
}

bool Mode::enables(const std::vector<int>& modes) const {
    return modes.empty() || std::find(modes.begin(), modes.end(), index_) != modes.end();
}

int Mode::normalize(int index) const {
    return options_.empty() ? 0 : std::clamp(index, 0, static_cast<int>(options_.size()) - 1);
}

}
