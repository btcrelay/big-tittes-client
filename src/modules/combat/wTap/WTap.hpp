#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Number.hpp"

#include <chrono>

namespace bigtittes::client::feature::impl::combat {

class WTap final : public Base {
public:
    WTap();

    [[nodiscard]] std::string detailed_suffix() const override;

    void on_hit(bool vulnerable);
    [[nodiscard]] bool forward_released();
    void on_disable() override;

private:
    using Clock = std::chrono::steady_clock;

    [[nodiscard]] bool should_trigger() const;

    setting::Number chance_{*this, "chance", "Chance", 90.0, 0.0, 100.0, 1.0, "%"};
    setting::Number release_delay_{*this, "release_delay", "Release delay", 0.0, 0.0, 500.0, 50.0};
    setting::Number repress_delay_{*this, "repress_delay", "Re-press delay", 0.0, 0.0, 500.0, 50.0};
    setting::Boolean select_hits_{*this, "select_hits", "Select hits", true};

    bool release_pending_ = false;
    bool repress_pending_ = false;
    Clock::time_point release_timer_{};
    Clock::time_point repress_timer_{};
};

}
