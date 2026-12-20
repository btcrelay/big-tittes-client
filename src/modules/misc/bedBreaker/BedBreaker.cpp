#include "modules/misc/bedBreaker/BedBreaker.hpp"

#include "modules/Manager.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/GameIcons.hpp"
#include "rendering/ui/Theme.hpp"
#include "rendering/world/View.hpp"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>

namespace bigtittes::client::feature::impl::misc {
namespace {

namespace canvas = rendering::ui::canvas;
namespace theme = rendering::ui::theme;
using Clock = std::chrono::steady_clock;

// the marker counts as aimed at while its circle touches this square in the middle of the screen
constexpr float kReticle = 20.0F;
constexpr float kReach = 4.5F;
constexpr float kToolIconRatio = 0.55F;
constexpr float kPi = 3.14159265F;

float distance(const float* a, const float* b) {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

// a circle overlapping an axis-aligned square around the screen centre
bool touches_reticle(ImVec2 center, float radius) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const ImVec2 low{display.x * 0.5F - kReticle * 0.5F, display.y * 0.5F - kReticle * 0.5F};
    const ImVec2 high{low.x + kReticle, low.y + kReticle};
    const float nearest_x = std::clamp(center.x, low.x, high.x);
    const float nearest_y = std::clamp(center.y, low.y, high.y);
    return (center.x - nearest_x) * (center.x - nearest_x) + (center.y - nearest_y) * (center.y - nearest_y) <=
        radius * radius;
}

// the gui accent, a bit dimmer until the marker is aimed at
ImU32 dimmed(ImU32 color, float visibility) {
    return theme::lerp(IM_COL32(0, 0, 0, 255), color, (100.0F + 75.0F * visibility) / 175.0F);
}

// strokes in the accent, shaded across the ring when the gui runs a gradient
template <typename Stroke>
void stroke_accent(ImDrawList* draw, ImVec2 center, float radius, float visibility, Stroke stroke) {
    const auto& accent = theme::accent();
    const int start = draw->VtxBuffer.Size;
    stroke(dimmed(accent.start, visibility));
    if (accent.gradient) {
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(draw, start, draw->VtxBuffer.Size, {center.x - radius, 0.0F},
                                                      {center.x + radius, 0.0F}, dimmed(accent.start, visibility),
                                                      dimmed(accent.end, visibility));
    }
}

}

BedBreaker::BedBreaker() : Base("misc.bedbreaker", "BedBreaker", Category::misc) {
    describe("Allows you to break beds through walls\n\xC2\xA7"
             "cWarning: This behavior is normally impossible and may be detected on servers");
    mode_.describe("Normal breaks the bed itself\nLegit breaks the easiest block covering the bed first, with the best "
                   "tool for it\n"
                   "Aura breaks the nearest bed in reach on its own, even through walls");
    aim_.describe("Looks at the block being broken (Legit and Aura)");
    silent_aim_.describe("Only the server sees the look, your camera stays put");
    silent_aim_.depends_on(aim_);
}

std::string BedBreaker::simple_suffix() const {
    return std::string(mode_.value());
}

void BedBreaker::publish(std::vector<Shown> beds, float progress) {
    std::lock_guard lock(mutex_);
    beds_ = std::move(beds);
    progress_ = progress;
}

std::optional<BedBreaker::Block> BedBreaker::selected() const {
    std::lock_guard lock(mutex_);
    return selected_;
}

void BedBreaker::render() {
    std::lock_guard lock(mutex_);
    float eye[3]{};
    if (!is_enabled() || !rendering::world::ready() || !rendering::is_game_cursor_locked() ||
        !rendering::world::ahead(0.0F, eye)) {
        selected_.reset();
        return;
    }
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    std::optional<Block> chosen;
    for (const Shown& bed : beds_) {
        Marker& marker = markers_[bed.bed];
        draw_marker(draw, bed, selected_ == bed.bed, progress_, eye, marker);
        if (marker.inside_reticle) {
            chosen = bed.bed;
        }
    }
    selected_ = chosen;
    std::erase_if(markers_, [&](const auto& entry) {
        return std::none_of(beds_.begin(), beds_.end(), [&](const Shown& bed) {
            return bed.bed == entry.first;
        });
    });
}

// a ring over the bed: dark, accent rimmed once the click can reach, with the break progress around it and the cover's
// tool in the middle
void BedBreaker::draw_marker(ImDrawList* draw, const Shown& bed, bool selected, float progress, const float* eye,
                             Marker& marker) {
    const auto now = Clock::now();
    if (now - marker.animated_at >= std::chrono::milliseconds(10)) {
        marker.visibility = std::clamp(marker.visibility + (marker.inside_reticle ? 0.05F : -0.05F), 0.0F, 1.0F);
        marker.animated_at = now;
    }
    // the box the marker is sized from: a little inside the block, lifted to about where the bed's top sits
    const float low[3]{bed.bed.x + 0.2F, bed.bed.y + 0.4F, bed.bed.z + 0.2F};
    const float high[3]{bed.bed.x + 0.8F, bed.bed.y + 1.2F, bed.bed.z + 0.8F};
    ImVec2 min{1.0e9F, 1.0e9F};
    ImVec2 max{-1.0e9F, -1.0e9F};
    for (int corner = 0; corner < 8; ++corner) {
        const float point[3]{(corner & 1) ? high[0] : low[0], (corner & 2) ? high[1] : low[1],
                             (corner & 4) ? high[2] : low[2]};
        ImVec2 screen{};
        if (!rendering::world::project(point, screen)) {
            marker.inside_reticle = false;
            return;
        }
        min = {std::min(min.x, screen.x), std::min(min.y, screen.y)};
        max = {std::max(max.x, screen.x), std::max(max.y, screen.y)};
    }
    const ImVec2 center{(min.x + max.x) * 0.5F, (min.y + max.y) * 0.5F};
    float size = std::min(max.x - min.x, max.y - min.y);
    bool inside = touches_reticle(center, size * 0.5F);
    bool reachable = false;
    if (bed.obstruction) {
        reachable = distance(eye, bed.obstruction->data()) < kReach;
        if (!reachable) {
            inside = false;
        }
    }
    const float middle[3]{bed.bed.x + 0.5F, bed.bed.y + 0.5F, bed.bed.z + 0.5F};
    const float away = distance(eye, middle);
    const float fade = away < 20.0F && away > 10.0F ? (20.0F - away) / 10.0F : 1.0F;
    marker.inside_reticle = inside;
    const float visibility = marker.visibility;
    const int background = static_cast<int>((reachable ? 160.0F : 150.0F) * fade);
    const int outline = static_cast<int>((reachable ? 250.0F : 170.0F) * fade);
    size += 20.0F * visibility;
    const float radius = size * 0.5F;
    draw->AddCircleFilled(center, radius, IM_COL32(10, 10, 10, background));
    if (reachable) {
        const float thickness = size * 0.12F;
        stroke_accent(draw, center, radius, visibility, [&](ImU32 color) {
            draw->AddCircle(center, radius - thickness * 0.5F, color, 0, thickness);
        });
    }
    const float rim = size * 0.1F;
    draw->AddCircle(center, radius - rim * 0.5F, IM_COL32(10, 10, 10, outline), 0, rim);
    if (selected && progress > 0.0F && progress < 1.0F) {
        // from the top, running anticlockwise as the block breaks
        const float thickness = size * 0.12F;
        const float start = -kPi * 0.5F;
        draw->PathArcTo(center, radius - thickness * 0.5F, start, start - 2.0F * kPi * progress, 48);
        stroke_accent(draw, center, radius, visibility, [&](ImU32 color) {
            draw->PathStroke(color, 0, thickness);
        });
    }
    if (bed.tool) {
        const auto& stack = *bed.tool;
        const std::string icon = stack.icon_key.empty()
            ? rendering::ui::game_icons::resolve_block(stack.name, stack.aux)
            : rendering::ui::game_icons::resolve(stack.icon_atlas, stack.icon_key, stack.icon_frame);
        if (!icon.empty()) {
            const float icon_size = std::max(1.0F, std::round(size * kToolIconRatio)) / canvas::unit();
            canvas::image_centered(draw, icon, center, icon_size, icon_size,
                                   IM_COL32(255, 255, 255, static_cast<int>(255.0F * fade)));
        }
    }
}

const Registration<BedBreaker> registration;

}
