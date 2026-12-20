#pragma once

#include "modules/Base.hpp"

#include <string>

namespace bigtittes::client::feature::impl::misc {

class Disabler final : public Base {
public:
    Disabler();

    [[nodiscard]] std::string simple_suffix() const override;
};

}
