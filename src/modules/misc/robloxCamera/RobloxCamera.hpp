#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"

namespace bigtittes::client::feature::impl::misc {

class RobloxCamera final : public Base {
public:
    RobloxCamera();

    // blocks per wheel notch
    [[nodiscard]] float scroll_step() const {
        return static_cast<float>(scroll_step_.value());
    }
    enum class Orbit { off, right_click, always };
    [[nodiscard]] Orbit orbit() const {
        return static_cast<Orbit>(orbit_.index());
    }
    [[nodiscard]] bool smooth() const {
        return smooth_.value();
    }

private:
    setting::Mode orbit_{*this, "orbit", "Orbit", {"Off", "Right Click", "Always"}};
    setting::Number scroll_step_{*this, "scroll_step", "Scroll Step", 1.0, 0.25, 5.0, 0.25};
    setting::Boolean smooth_{*this, "smooth", "Smooth", true};
};

}
