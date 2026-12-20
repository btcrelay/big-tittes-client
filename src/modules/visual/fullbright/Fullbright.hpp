#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Mode.hpp"

#include <chrono>

namespace bigtittes::client::feature::impl::visual {

class Fullbright final : public Base {
public:
    Fullbright();

    [[nodiscard]] float gamma(float original);
    void on_enable() override;
    void on_disable() override;

private:
    using Clock = std::chrono::steady_clock;

    [[nodiscard]] bool gamma_mode() const;
    void step_fade();

    setting::Mode mode_{*this, "mode", "Mode", {"Night Vision", "Gamma"}};
    setting::Boolean fade_{*this, "fade", "Fade", false};

    float original_gamma_ = -1.0F;
    float current_gamma_ = 0.0F;
    bool fading_in_ = false;
    bool fading_out_ = false;
    Clock::time_point faded_at_{};
};

}
