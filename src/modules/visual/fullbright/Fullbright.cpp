#include "modules/visual/fullbright/Fullbright.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::visual {
namespace {

constexpr float kBright = 10.0F;
constexpr float kFadeStep = 0.4F;
constexpr auto kFadeInterval = std::chrono::milliseconds(10);

}

Fullbright::Fullbright() : Base("visual.fullbright", "Fullbright", Category::visual) {
    describe("Makes everything fully bright");
    fade_.depends_on(mode_, {1});
    mode_.describe("Night Vision: brightens like the night vision effect\nGamma: raises your gamma to the maximum");
    fade_.describe("Brightness changes will fade in or out");
}

bool Fullbright::gamma_mode() const {
    return mode_.index() == 1;
}

void Fullbright::on_enable() {
    fading_out_ = false;
    fading_in_ = gamma_mode() && fade_.value();
    if (original_gamma_ >= 0.0F) {
        current_gamma_ = original_gamma_;
    }
}

void Fullbright::on_disable() {
    fading_in_ = false;
    fading_out_ = gamma_mode() && fade_.value() && original_gamma_ >= 0.0F;
}

void Fullbright::step_fade() {
    const auto now = Clock::now();
    for (; now - faded_at_ >= kFadeInterval;
         faded_at_ = faded_at_ == Clock::time_point{} ? now : faded_at_ + kFadeInterval) {
        if (fading_in_) {
            current_gamma_ += kFadeStep;
            if (current_gamma_ >= kBright) {
                current_gamma_ = kBright;
                fading_in_ = false;
            }
        }
        if (fading_out_) {
            current_gamma_ -= kFadeStep;
            if (current_gamma_ <= original_gamma_) {
                current_gamma_ = original_gamma_;
                fading_out_ = false;
            }
        }
        if (faded_at_ == Clock::time_point{}) {
            faded_at_ = now;
            break;
        }
    }
}

float Fullbright::gamma(float original) {
    if (!is_enabled() && !fading_out_) {
        original_gamma_ = original;
        current_gamma_ = original;
        return original;
    }
    if (original_gamma_ < 0.0F) {
        original_gamma_ = original;
        current_gamma_ = original;
    }
    if (fading_in_ || fading_out_) {
        step_fade();
        return current_gamma_;
    }
    return kBright;
}

const Registration<Fullbright> registration;

}
