#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"

#include <atomic>

namespace bigtittes::client::feature::impl::game {

class Freelook final : public Base {
public:
    Freelook();

    [[nodiscard]] bool bind_activates() const override {
        return true;
    }
    void bind_input(bool down) override;

    // the bind (key or on-screen button) is held (hold) or was tapped on (toggle) while playing
    [[nodiscard]] bool looking() const {
        return looking_.load();
    }
    [[nodiscard]] bool backward() const {
        return starting_position_.index() == 1;
    }
    // multiplier on the turn the mouse makes, 1 with the game's own sensitivity
    [[nodiscard]] double sensitivity_scale() const;

protected:
    void on_disable() override;

private:
    setting::Mode activate_{*this, "activate", "Activate Freelook", {"Hold", "Toggle"}};
    setting::Mode starting_position_{*this, "starting_position", "Starting Position", {"Forward", "Backward"}};
    setting::Boolean custom_sensitivity_{*this, "custom_sensitivity", "Use Custom Sensitivity", false};
    setting::Number sensitivity_{*this, "sensitivity", "Sensitivity", 0.5, 0.001, 1.0, 0.001};

    std::atomic_bool looking_ = false;
};

}
