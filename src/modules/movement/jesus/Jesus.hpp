#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"

namespace bigtittes::client::feature::impl::movement {

class Jesus final : public Base {
public:
    Jesus();

    [[nodiscard]] bool lava() const {
        return lava_.value();
    }

private:
    setting::Boolean lava_{*this, "lava", "Lava", true};
};

}
