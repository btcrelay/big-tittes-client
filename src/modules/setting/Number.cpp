#include "modules/setting/Number.hpp"

#include "platform/config/Profile.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace bigtittes::client::feature::setting {

Number::Number(feature::Base& owner, std::string id, std::string name, double fallback, double minimum, double maximum,
               double step, std::string suffix)
    : Base(owner, std::move(id), std::move(name), Kind::number),
      fallback_(fallback),
      value_(fallback),
      minimum_(minimum),
      maximum_(maximum),
      step_(step),
      suffix_(std::move(suffix)) {
    register_setting();
}

void Number::load() {
    value_ = normalize(platform::config::get_number(config_key(), fallback_));
}

std::string display_number(double value, double step) {
    int decimals = 0;
    for (double scaled = step; decimals < 4 && std::abs(scaled - std::round(scaled)) > 1e-6; scaled *= 10.0) {
        ++decimals;
    }
    char buffer[32]{};
    std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, value);
    std::string text = buffer;
    if (text.find('.') != std::string::npos) {
        text.erase(text.find_last_not_of('0') + 1);
        if (text.back() == '.') {
            text.pop_back();
        }
    }
    return text;
}

std::string Number::display() const {
    return display_number(value_, step_);
}

double Number::value() const {
    return value_;
}
double Number::minimum() const {
    return minimum_;
}
double Number::maximum() const {
    return maximum_;
}
double Number::step() const {
    return step_;
}

void Number::set_value(double value) {
    value_ = normalize(value);
    platform::config::set_number(config_key(), value_);
}

double Number::normalize(double value) const {
    value = std::clamp(value, minimum_, maximum_);
    if (step_ <= 0.0) {
        return value;
    }

    const auto steps = std::round((value - minimum_) / step_);
    return std::clamp(minimum_ + steps * step_, minimum_, maximum_);
}

}
