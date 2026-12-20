#include "modules/player/backTrack/BackTrack.hpp"

#include "modules/Manager.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/world/View.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace bigtittes::client::feature::impl::player {
namespace {

// java's Color.darker(): each channel to 70%, alpha untouched
std::array<float, 4> darker(std::array<float, 4> color) {
    for (int channel = 0; channel < 3; ++channel) {
        color[channel] = std::floor(color[channel] * 255.0F * 0.7F) / 255.0F;
    }
    return color;
}

ImU32 to_u32(const std::array<float, 4>& color) {
    return ImGui::ColorConvertFloat4ToU32({color[0], color[1], color[2], color[3]});
}

}

BackTrack::BackTrack() : Base("player.backtrack", "BackTrack", Category::player) {
    describe("Holds back the packets that move your target away from you\nso you keep hitting where it was");
    latency_.describe("How long each held packet waits before it reaches the game");
    target_distance_.describe("Stops the effect beyond this distance. Zero disables the distance limit.");
    cooldown_.describe("Minimum time between BackTrack effects on the same target");
    render_server_position_.describe("Shows your target's server position while BackTrack is active");
#ifdef _WIN32
    render_style_.depends_on(render_server_position_);
    color_.depends_on(render_style_, {0});
#endif
    color_.describe("Color of the server position box");
    color_.depends_on(render_server_position_);
}

std::string BackTrack::detailed_suffix() const {
    return latency_.display();
}

void BackTrack::publish(std::optional<Shown> shown) {
    std::lock_guard lock(mutex_);
    shown_ = shown;
    outline_actor_.store(outline_ && shown_ ? shown_->actor : 0, std::memory_order_relaxed);
}

bool BackTrack::outlines(std::uintptr_t actor) const {
    if (actor == 0 || outline_actor_.load(std::memory_order_relaxed) != actor) {
        return false;
    }
    std::lock_guard lock(mutex_);
    return outline_ && shown_ && shown_->actor == actor && std::chrono::steady_clock::now() < shown_->visible_until;
}

std::optional<BackTrack::Silhouette> BackTrack::silhouette() const {
    std::lock_guard lock(mutex_);
    const auto now = std::chrono::steady_clock::now();
    if (!outline_ || !shown_ || now >= shown_->visible_until) {
        return std::nullopt;
    }
    const auto& shown = *shown_;
    const auto elapsed = std::chrono::duration<float, std::milli>(now - shown.sampled_at).count();
    const float partial = std::clamp(elapsed / 50.0F, 0.0F, 1.0F);
    Silhouette result{shown.actor, shown.live_center, {}};
    for (int axis = 0; axis < 3; ++axis) {
        const float previous = (shown.previous_low[axis] + shown.previous_high[axis]) * 0.5F;
        const float current = (shown.low[axis] + shown.high[axis]) * 0.5F;
        result.server_center[axis] = std::lerp(previous, current, partial);
    }
    return result;
}

void BackTrack::render() {
    const bool show = is_enabled() && render_server_position_.value();
    bool outline = false;
#ifdef _WIN32
    outline = show && render_style_.index() == 1;
#endif
    std::optional<Shown> shown;
    {
        std::lock_guard lock(mutex_);
        outline_ = outline;
        outline_actor_.store(outline_ && shown_ ? shown_->actor : 0, std::memory_order_relaxed);
        shown = shown_;
    }
    if (!show || outline || !shown || std::chrono::steady_clock::now() >= shown->visible_until ||
        !rendering::world::ready()) {
        return;
    }
    const float partial = rendering::world::partial_tick();
    float low[3]{};
    float high[3]{};
    for (int axis = 0; axis < 3; ++axis) {
        low[axis] = shown->previous_low[axis] + (shown->low[axis] - shown->previous_low[axis]) * partial;
        high[axis] = shown->previous_high[axis] + (shown->high[axis] - shown->previous_high[axis]) * partial;
    }
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const auto& color = color_.value();
    rendering::world::box_filled(draw, low, high, to_u32(color));
    rendering::world::box_outline(draw, low, high, to_u32(darker(darker(color))), 1.0F);
}

void BackTrack::on_disable() {
    std::lock_guard lock(mutex_);
    outline_ = false;
    shown_.reset();
    outline_actor_.store(0, std::memory_order_relaxed);
}

const Registration<BackTrack> registration;

}
