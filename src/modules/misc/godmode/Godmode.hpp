#pragma once

#include "modules/Base.hpp"

namespace bigtittes::client::feature::impl::misc {

class Godmode final : public Base {
public:
    Godmode();

    [[nodiscard]] bool available() const override;
};

}
