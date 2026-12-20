#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"

namespace bigtittes::client::feature::impl::combat {

class Sprint final : public Base {
public:
    Sprint();

    [[nodiscard]] bool cancel_invisible() const;

private:
    setting::Boolean cancel_invis_{*this, "cancel_invis", "Cancel Invis", false};
};

}
