#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"

namespace bigtittes::client::feature::impl::overlay {

class Fps final : public Base {
public:
    Fps();

    [[nodiscard]] bool background() const {
        return background_.value();
    }

private:
    setting::Boolean background_{*this, "background", "Render background", true};
};

}
