#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Number.hpp"

namespace bigtittes::client::feature::impl::misc {

class LongJump final : public Base {
public:
    LongJump();

    [[nodiscard]] double boost() const {
        return boost_.value();
    }
    [[nodiscard]] bool auto_disable() const {
        return toggle_.value();
    }

private:
    setting::Number boost_{*this, "boost", "Boost", 4.1, 3.0, 5.0, 0.1};
    setting::Boolean toggle_{*this, "toggle", "Toggle", true};
};

}
