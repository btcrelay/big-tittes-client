#include "engine/sdk/Offsets.hpp"

#if defined(BIGTITTES_SMOOTH_HOTBAR)

#include "modules/hud/smoothHotbar/SmoothHotbar.hpp"

#include "modules/Manager.hpp"

#include <cmath>

namespace bigtittes::client::feature::impl::overlay {

SmoothHotbar::SmoothHotbar()
    : Base("overlay.smooth_hotbar", "Smooth Hotbar", Category::hud) {
    describe("Slides the hotbar outline to the selected slot");
    duration_.describe("Time the outline takes to reach the next slot");
}

void SmoothHotbar::render() {
    const auto value = static_cast<float>(duration_.value());
    render_duration_ms_.store(std::isfinite(value) ? value : kDefaultDurationMs, std::memory_order_relaxed);
}

const Registration<SmoothHotbar> registration;

}

#endif
