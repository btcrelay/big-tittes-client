#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Number.hpp"

#include <atomic>

namespace bigtittes::client::feature::impl::misc {

class Zoom final : public Base {
public:
    Zoom();

    [[nodiscard]] bool bind_activates() const override {
        return true;
    }
    void bind_input(bool down) override;

    // the bind is held while playing
    [[nodiscard]] bool zooming() const {
        return zooming_.load();
    }
    [[nodiscard]] float amount() const {
        return static_cast<float>(amount_.value());
    }
    [[nodiscard]] float scroll_step() const {
        return static_cast<float>(scroll_step_.value());
    }
    [[nodiscard]] bool smooth() const {
        return smooth_.value();
    }
    [[nodiscard]] bool slow_mouse() const {
        return slow_mouse_.value();
    }

protected:
    void on_disable() override;

private:
    setting::Number amount_{*this, "amount", "Zoom", 4.0, 1.5, 50.0, 0.5};
    setting::Number scroll_step_{*this, "scroll_step", "Scroll Step", 1.25, 1.05, 2.0, 0.05};
    setting::Boolean smooth_{*this, "smooth", "Smooth Zoom", true};
    setting::Boolean slow_mouse_{*this, "slow_mouse", "Slower Mouse", true};

    std::atomic_bool zooming_ = false;
};

}
