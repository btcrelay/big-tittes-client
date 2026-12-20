#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/zoom/Zoom.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/Options.hpp"
#include "platform/Input.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace bigtittes::engine::hook::impl::zoom {
namespace {

using client::feature::impl::misc::Zoom;
using Clock = std::chrono::steady_clock;

constexpr float kMinFactor = 1.0F;
constexpr float kMaxFactor = 50.0F;
// How fast the field of view approaches its target, per second.
constexpr float kEaseRate = 14.0F;

// the slider value the zoom started from, put back when it ends
float saved_fov = 0.0F;
// Zoom amount is a factor. Interpolate the angle so narrowing the view starts smoothly even at large factors.
float wanted = 1.0F;
float shown_fov = 0.0F;
bool active = false;
bool was_zooming = false;
Clock::time_point last_turn{};

void finish() {
    if (saved_fov > 0.0F) {
        sdk::options::set_field_of_view(saved_fov);
    }
    platform::input::capture_wheel(false);
    saved_fov = 0.0F;
    wanted = 1.0F;
    shown_fov = 0.0F;
    active = false;
    was_zooming = false;
}

void on_turn(sdk::LocalPlayer local_player_ref, float* delta) {
    const auto player = local_player_ref.address();
    const auto now = Clock::now();
    float elapsed = std::min(std::chrono::duration<float>(now - last_turn).count(), 0.1F);
    last_turn = now;
    const Zoom* zoom = client::feature::Manager::instance().enabled<Zoom>();
    const bool zooming = zoom != nullptr && player != 0 && zoom->zooming();
    if (zooming && !active) {
        saved_fov = sdk::options::field_of_view();
        shown_fov = saved_fov;
        elapsed = 0.0F;
        active = true;
    }
    if (zooming && !was_zooming) {
        wanted = zoom->amount();
        platform::input::capture_wheel(true);
    } else if (!zooming && was_zooming) {
        platform::input::capture_wheel(false);
    }
    was_zooming = zooming;
    if (!active) {
        return;
    }
    if (zooming) {
        // each notch multiplies the zoom, so it feels the same at 2x and at 30x
        const float notches = platform::input::take_wheel();
        if (notches != 0.0F) {
            wanted = std::clamp(wanted * std::pow(zoom->scroll_step(), notches), kMinFactor, kMaxFactor);
        }
    } else {
        wanted = 1.0F;
    }
    const bool smooth = zoom != nullptr && zoom->smooth();
    const float target_fov = saved_fov / wanted;
    shown_fov = smooth ? std::lerp(shown_fov, target_fov, -std::expm1(-elapsed * kEaseRate)) : target_fov;
    if (!zooming && (!smooth || std::abs(shown_fov - saved_fov) < 0.1F)) {
        finish();
        return;
    }
    sdk::options::set_field_of_view(shown_fov);
    if (delta != nullptr && zoom != nullptr && zoom->slow_mouse()) {
        const float sensitivity = shown_fov / saved_fov;
        delta[0] *= sensitivity;
        delta[1] *= sensitivity;
    }
}

void install() {
    local_player::listen_turn(&on_turn);
}

void remove() {
    if (active) {
        finish();
    }
}

}

const Registration registration{install, nullptr, remove};

}
