#include "modules/setting/Range.hpp"
#include "modules/setting/Number.hpp"

#include "platform/config/Profile.hpp"
#include "engine/math/Random.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <utility>

namespace bigtittes::client::feature::setting {

Range::Range(feature::Base& owner, std::string id, std::string name, double fallback_low, double fallback_high,
             double minimum, double maximum, double step)
    : Base(owner, std::move(id), std::move(name), Kind::range),
      fallback_low_(fallback_low),
      fallback_high_(fallback_high),
      low_(fallback_low),
      high_(fallback_high),
      minimum_(minimum),
      maximum_(maximum),
      step_(step) {
    register_setting();
}

void Range::load() {
    const std::string key(config_key());
    const double low = normalize(platform::config::get_number(key + ".low", fallback_low_));
    const double high = normalize(platform::config::get_number(key + ".high", fallback_high_));
    low_ = std::min(low, high);
    high_ = std::max(low, high);
}

double Range::low() const {
    return low_;
}
double Range::high() const {
    return high_;
}

std::string Range::display() const {
    return display_number(low_, step_) + "-" + display_number(high_, step_);
}
double Range::minimum() const {
    return minimum_;
}
double Range::maximum() const {
    return maximum_;
}
double Range::step() const {
    return step_;
}

double Range::random() const {
    if (high_ <= low_) {
        return low_;
    }
    std::mt19937& engine = bigtittes::engine::logic::random_engine();
    return std::uniform_real_distribution<double>(low_, high_)(engine);
}

void Range::set_values(double low, double high) {
    low = normalize(low);
    high = normalize(high);
    low_ = std::min(low, high);
    high_ = std::max(low, high);
    const std::string key(config_key());
    platform::config::set_number(key + ".low", low_);
    platform::config::set_number(key + ".high", high_);
}

double Range::normalize(double value) const {
    value = std::clamp(value, minimum_, maximum_);
    if (step_ <= 0.0) {
        return value;
    }

    const auto steps = std::round((value - minimum_) / step_);
    return std::clamp(minimum_ + steps * step_, minimum_, maximum_);
}

}
