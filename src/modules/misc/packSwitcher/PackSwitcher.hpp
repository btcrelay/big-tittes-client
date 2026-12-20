#pragma once

#include "modules/Base.hpp"

namespace bigtittes::client::feature::impl::misc {

class PackSwitcher final : public Base {
public:
    PackSwitcher();
    [[nodiscard]] bool available() const override;
};

}
