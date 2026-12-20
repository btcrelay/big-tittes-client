#include "modules/visual/explosions/Explosions.hpp"

#include "modules/Manager.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/world/View.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace bigtittes::client::feature::impl::visual {
namespace {

// blocks break inside 4, entities get hurt inside 8
constexpr float kBlockDamageRadius = 4.0F;
constexpr float kEntityDamageRadius = 8.0F;
constexpr int kRingDivisions = 24;
constexpr int kSphereDivisions = 32;
constexpr float kPi = 3.14159265F;

struct Sphere {
    int divisions = 0;
    std::vector<float> points;
    std::vector<ImVec2> screen;
    std::vector<bool> shown;

    [[nodiscard]] int index(int stack, int slice) const {
        return stack * (divisions + 1) + slice;
    }
    [[nodiscard]] const float* point(int stack, int slice) const {
        return &points[static_cast<std::size_t>(index(stack, slice)) * 3];
    }
};

// a lat/long sphere like the glu one: `divisions` stacks from pole to pole, `divisions` slices around
Sphere build(const float* center, float radius, int divisions) {
    Sphere sphere;
    sphere.divisions = divisions;
    const int count = (divisions + 1) * (divisions + 1);
    sphere.points.resize(static_cast<std::size_t>(count) * 3);
    sphere.screen.resize(count);
    sphere.shown.resize(count);
    for (int stack = 0; stack <= divisions; ++stack) {
        const float polar = kPi * static_cast<float>(stack) / divisions;
        for (int slice = 0; slice <= divisions; ++slice) {
            const float around = 2.0F * kPi * static_cast<float>(slice) / divisions;
            const int at = sphere.index(stack, slice);
            float* point = &sphere.points[static_cast<std::size_t>(at) * 3];
            point[0] = center[0] + radius * std::sin(polar) * std::cos(around);
            point[1] = center[1] + radius * std::cos(polar);
            point[2] = center[2] + radius * std::sin(polar) * std::sin(around);
            ImVec2 screen;
            sphere.shown[at] = rendering::world::project(point, screen);
            sphere.screen[at] = screen;
        }
    }
    return sphere;
}

void wire(ImDrawList* draw, const Sphere& sphere, ImU32 color) {
    for (int stack = 0; stack <= sphere.divisions; ++stack) {
        for (int slice = 0; slice <= sphere.divisions; ++slice) {
            const int at = sphere.index(stack, slice);
            if (!sphere.shown[at]) {
                continue;
            }
            if (slice < sphere.divisions && sphere.shown[at + 1]) {
                draw->AddLine(sphere.screen[at], sphere.screen[at + 1], color, 1.0F);
            }
            if (stack < sphere.divisions) {
                const int below = sphere.index(stack + 1, slice);
                if (sphere.shown[below]) {
                    draw->AddLine(sphere.screen[at], sphere.screen[below], color, 1.0F);
                }
            }
        }
    }
}

// outside the sphere only the half facing the camera is drawn; inside, every face is around you
void fill(ImDrawList* draw, const Sphere& sphere, const float* center, const float* camera, bool inside, ImU32 color) {
    for (int stack = 0; stack < sphere.divisions; ++stack) {
        for (int slice = 0; slice < sphere.divisions; ++slice) {
            const int corners[4]{sphere.index(stack, slice), sphere.index(stack, slice + 1),
                                 sphere.index(stack + 1, slice + 1), sphere.index(stack + 1, slice)};
            if (!sphere.shown[corners[0]] || !sphere.shown[corners[1]] || !sphere.shown[corners[2]] ||
                !sphere.shown[corners[3]]) {
                continue;
            }
            if (!inside) {
                const float* point = sphere.point(stack, slice);
                float facing = 0.0F;
                for (int axis = 0; axis < 3; ++axis) {
                    facing += (point[axis] - center[axis]) * (camera[axis] - point[axis]);
                }
                if (facing <= 0.0F) {
                    continue;
                }
            }
            draw->AddQuadFilled(sphere.screen[corners[0]], sphere.screen[corners[1]], sphere.screen[corners[2]],
                                sphere.screen[corners[3]], color);
        }
    }
}

}

Explosions::Explosions() : Base("visual.explosions", "Explosions", Category::visual) {
    describe("Shows the explosion radius of TNT");
    blast_ring_.describe("Shows the blast radius where blocks will be broken");
}

void Explosions::publish(std::vector<Shown> tnt, const float* feet) {
    std::lock_guard lock(mutex_);
    tnt_ = std::move(tnt);
    std::copy(feet, feet + 3, feet_);
}

void Explosions::render() {
    if (!is_enabled() || !rendering::world::ready() || rendering::is_menu_visible()) {
        return;
    }
    float camera[3]{};
    if (!rendering::world::ahead(0.0F, camera)) {
        return;
    }
    std::lock_guard lock(mutex_);
    const float partial = rendering::world::partial_tick();
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    for (const Shown& tnt : tnt_) {
        float center[3]{};
        for (int axis = 0; axis < 3; ++axis) {
            center[axis] = tnt.previous[axis] + (tnt.position[axis] - tnt.previous[axis]) * partial;
        }
        // flashes every 5 ticks like the fuse: full, then fading back in
        const float pulse_progress = (static_cast<float>(tnt.age_ticks % 5) - partial + 1.0F) / 5.0F;
        const float pulse_alpha = tnt.age_ticks / 5 % 2 == 0 ? 1.0F : pulse_progress * pulse_progress;
        const int alpha = std::clamp(static_cast<int>(255.0F * pulse_alpha), 0, 255);
        if (blast_ring_.value()) {
            wire(draw, build(center, kBlockDamageRadius, kRingDivisions),
                 IM_COL32(255, 255, 0, static_cast<int>(alpha * 0.75F)));
        }
        const float gap = std::sqrt((feet_[0] - center[0]) * (feet_[0] - center[0]) +
                                    (feet_[1] - center[1]) * (feet_[1] - center[1]) +
                                    (feet_[2] - center[2]) * (feet_[2] - center[2]));
        fill(draw, build(center, kEntityDamageRadius, kSphereDivisions), center, camera, gap < kEntityDamageRadius,
             IM_COL32(255, 0, 0, static_cast<int>(alpha * 0.4F)));
    }
}

const Registration<Explosions> registration;

}
