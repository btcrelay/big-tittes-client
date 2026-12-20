#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Range.hpp"

namespace bigtittes::client::feature::impl::combat {

class JumpReset final : public Base {
public:
    JumpReset();

    [[nodiscard]] std::string detailed_suffix() const override;

    [[nodiscard]] double chance() const {
        return chance_.value();
    }
    [[nodiscard]] double accuracy() const {
        return accuracy_.random();
    }
    [[nodiscard]] bool only_when_targeting() const {
        return only_when_targeting_.value();
    }
    [[nodiscard]] bool water_check() const {
        return water_check_.value();
    }

private:
    setting::Number chance_{*this, "chance", "Chance", 40.0, 0.0, 100.0, 1.0, "%"};
    setting::Range accuracy_{*this, "accuracy", "Accuracy", 40.0, 60.0, 0.0, 100.0, 1.0};
    setting::Boolean only_when_targeting_{*this, "only_when_targeting", "Only when targeting", false};
    setting::Boolean water_check_{*this, "water_check", "Water check", false};
};

}
