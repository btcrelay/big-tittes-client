#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Number.hpp"

namespace bigtittes::client::feature::impl::movement {

class SpearLunge final : public Base {
public:
    SpearLunge();
    [[nodiscard]] bool return_slot() const { return return_slot_.value(); }
    [[nodiscard]] int return_delay() const { return static_cast<int>(return_delay_.value()); }

private:
    setting::Boolean return_slot_{*this, "return_to_last_slot", "Return to last slot", true};
    setting::Number return_delay_{*this, "return_delay", "Return delay", 100.0, 0.0, 500.0, 10.0, " ms"};
};

}
