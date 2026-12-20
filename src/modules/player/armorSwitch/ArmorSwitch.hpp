#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"

#include <string_view>

namespace bigtittes::client::feature::impl::player {

class ArmorSwitch final : public Base {
public:
    ArmorSwitch();

    // the item name prefix of each set's material
    [[nodiscard]] std::string_view set_one() const;
    [[nodiscard]] std::string_view set_two() const;
    [[nodiscard]] double delay() const {
        return delay_.value();
    }

private:
    setting::Mode set_one_{*this, "set_one", "Set 1", {"Diamond", "Gold", "Iron", "Leather", "Chain"}};
    setting::Mode set_two_{*this, "set_two", "Set 2", {"Diamond", "Gold", "Iron", "Leather", "Chain"}, 1};
    setting::Number delay_{*this, "delay", "Delay", 100.0, 0.0, 200.0, 1.0};
};

}
