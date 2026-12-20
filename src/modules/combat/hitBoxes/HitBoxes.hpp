#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Number.hpp"

namespace bigtittes::client::feature::impl::combat {

class HitBoxes final : public Base {
public:
    HitBoxes();

    [[nodiscard]] float expansion() const;

private:
    setting::Number expand_amount_{*this, "expand_amount", "Expand amount", 0.35, 0.0, 1.0, 0.01};
};

}
