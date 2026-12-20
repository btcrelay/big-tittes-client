#include "engine/sdk/Offsets.hpp"

#if defined(BIGTITTES_SMOOTH_HOTBAR)

#include "modules/Manager.hpp"
#include "modules/hud/smoothHotbar/SmoothHotbar.hpp"
#include "engine/abi/String.hpp"
#include "engine/hook/Backend.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <string_view>

namespace bigtittes::engine::hook::impl::smooth_hotbar {
namespace {

using client::feature::impl::overlay::SmoothHotbar;
using Clock = std::chrono::steady_clock;
using Milliseconds = std::chrono::duration<float, std::milli>;
namespace image_layout = layout::UIImage;

constexpr std::string_view kSelector = "hotbar_slot_selected_image";
constexpr auto kResetAfter = std::chrono::milliseconds(300);

struct Motion {
    std::uintptr_t grid = 0;
    float from = 0;
    float target = 0;
    float y = 0;
    float width = 0;
    Clock::time_point changed{};
    Clock::time_point seen{};
    Milliseconds duration{1};

    float x_at(Clock::time_point now) const {
        const float t = std::clamp((now - changed) / duration, 0.0F, 1.0F);
        const float remaining = 1.0F - t;
        return std::lerp(target, from, remaining * remaining * remaining);
    }
};

Detour image_hook;
void (*resolve_position)(std::uintptr_t) = nullptr;
thread_local std::array<Motion, 4> motions;

float animated_x(std::uintptr_t grid, float x, float y, float width, Milliseconds duration) {
    const auto now = Clock::now();
    auto entry = std::ranges::find(motions, grid, &Motion::grid);
    if (entry == motions.end())
        entry = std::ranges::min_element(motions, {}, &Motion::seen);

    if (entry->grid != grid || now - entry->seen > kResetAfter || entry->y != y || entry->width != width) {
        *entry = {grid, x, x, y, width, now, now, duration};
    } else if (entry->target != x) {
        entry->from = entry->x_at(now);
        entry->target = x;
        entry->changed = now;
        entry->duration = duration;
    }
    entry->seen = now;
    return entry->x_at(now);
}

void render_image(std::uintptr_t image, void* context) {
    const auto* feature = client::feature::Manager::instance().enabled<SmoothHotbar>();
    if (image == 0 || feature == nullptr) {
        image_hook.call<void>(image, context);
        return;
    }

    const auto control = *reinterpret_cast<const std::uintptr_t*>(image + image_layout::Control);
    if (control == 0 || abi::read_string(control + layout::Control::Name, kSelector.size()) != kSelector) {
        image_hook.call<void>(image, context);
        return;
    }

    const auto slot = *reinterpret_cast<const std::uintptr_t*>(control + image_layout::Parent);
    const auto grid = slot == 0 ? 0 : *reinterpret_cast<const std::uintptr_t*>(slot + image_layout::Parent);
    if (grid == 0) {
        image_hook.call<void>(image, context);
        return;
    }

    if ((*reinterpret_cast<const std::uint8_t*>(control + image_layout::PositionFlags) & image_layout::PositionDirty) !=
        0)
        resolve_position(control);
    auto* position = reinterpret_cast<float*>(control + image_layout::Position);
    const float width = *reinterpret_cast<const float*>(control + image_layout::Size);
    const float original_x = position[0];
    if (std::isfinite(original_x) && std::isfinite(position[1]) && std::isfinite(width) && width > 0) {
        // The image draw copies the coordinates into its batch. Restore the layout right after that draw.
        position[0] = animated_x(grid, original_x, position[1], width, Milliseconds(feature->duration_ms()));
        image_hook.call<void>(image, context);
        position[0] = original_x;
        return;
    }
    image_hook.call<void>(image, context);
}

void install() {
    resolve_position = memory::resolve<void(std::uintptr_t)>(offsets::UIImage::ResolvePosition);
    if (resolve_position && !image_hook)
        image_hook.attach(memory::resolve<void>(offsets::UIImage::Render), reinterpret_cast<void*>(&render_image));
}

void remove() {
    image_hook.detach();
}

}

const Registration registration{install, nullptr, remove};

}

#endif
