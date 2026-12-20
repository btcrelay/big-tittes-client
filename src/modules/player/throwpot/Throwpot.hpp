#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Range.hpp"

namespace bigtittes::client::feature::impl::player {

class Throwpot final : public Base {
public:
    Throwpot();

    [[nodiscard]] bool soup() const {
        return type_.index() != 1;
    }
    [[nodiscard]] bool pots() const {
        return type_.index() != 2;
    }
    [[nodiscard]] bool single() const {
        return mode_.index() == 1;
    }
    [[nodiscard]] double delay() const {
        return delay_.random();
    }
    [[nodiscard]] bool scroll() const {
        return scroll_.value();
    }
    [[nodiscard]] double scroll_delay() const {
        return scroll_delay_.value();
    }
    [[nodiscard]] bool random() const {
        return random_.value();
    }
    [[nodiscard]] bool throw_bowls() const {
        return throw_bowls_.value();
    }

private:
    setting::Mode type_{*this, "type", "Type", {"Both", "Pots", "Soup"}};
    setting::Mode mode_{*this, "mode", "Mode", {"Dynamic", "Single"}};
    setting::Range delay_{*this, "delay", "Delay", 80.0, 115.0, 0.0, 200.0, 1.0};
    setting::Boolean scroll_{*this, "scroll", "Scroll", false};
    setting::Number scroll_delay_{*this, "scroll_delay", "Scroll delay", 100.0, 0.0, 200.0, 1.0, "ms"};
    setting::Boolean random_{*this, "random", "Random", false};
    setting::Boolean throw_bowls_{*this, "throw_bowls", "Throw bowls", true};
};

}
