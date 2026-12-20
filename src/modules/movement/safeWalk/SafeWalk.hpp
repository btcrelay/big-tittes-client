#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"

namespace bigtittes::client::feature::impl::movement {

class SafeWalk final : public Base {
public:
    SafeWalk();

    [[nodiscard]] bool direction_check() const {
        return direction_check_.value();
    }
    [[nodiscard]] bool legit() const { return mode_.index() == 1; }
    [[nodiscard]] bool counter_motion() const { return counter_motion_.value(); }
    [[nodiscard]] float margin() const { return static_cast<float>(margin_.value()); }
    [[nodiscard]] int minimum_drop() const { return static_cast<int>(minimum_drop_.value()); }
    [[nodiscard]] bool sneak_fallback() const { return sneak_fallback_.value(); }
    [[nodiscard]] bool jump_protection() const { return jump_protection_.value(); }

private:
    setting::Mode mode_{*this, "mode", "Mode", {"Sneak", "Legit"}};
    setting::Boolean direction_check_{*this, "direction_check", "Direction Check", true};
    setting::Boolean counter_motion_{*this, "counter_motion", "Counter motion", true};
    setting::Number margin_{*this, "margin", "Margin", 0.1, 0.0, 0.25, 0.01};
    setting::Number minimum_drop_{*this, "min_drop", "Min drop", 2.0, 1.0, 6.0, 1.0, " blocks"};
    setting::Boolean sneak_fallback_{*this, "sneak_fallback", "Sneak fallback", true};
    setting::Boolean jump_protection_{*this, "jump_protection", "Jump protection", true};
};

}
