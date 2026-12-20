#include "modules/visual/trajectories/Trajectories.hpp"

#include "modules/Manager.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/world/View.hpp"

#include <imgui.h>

#include <utility>

namespace bigtittes::client::feature::impl::visual {
namespace {

constexpr float kLineWidth = 1.5F;
constexpr float kMarkerSize = 0.25F;

ImU32 to_u32(const setting::Color::Value& value) {
    return ImGui::ColorConvertFloat4ToU32({value[0], value[1], value[2], value[3]});
}

}

Trajectories::Trajectories() : Base("visual.trajectories", "Trajectories", Category::visual) {
    describe("Shows a path of where your projectile will land\nTarget Color will only be used on the cross if there is "
             "an entity intersecting it");
    aiming_color_.describe("Color of the path and the cross while nothing is in the way");
    trajectory_color_.describe("Color of the path while it runs into an entity");
    target_color_.describe("Color of the cross when it lands on an entity");
    ghost_bow_charge_.describe("Draws a ghost trajectory of a fully charged\nshot when not pulling back bow");
}

void Trajectories::publish(Shown shown) {
    std::lock_guard lock(mutex_);
    shown_ = std::move(shown);
}

void Trajectories::render() {
    if (!is_enabled() || !rendering::world::ready() || rendering::is_menu_visible()) {
        return;
    }
    std::lock_guard lock(mutex_);
    if (!shown_.valid || shown_.points.size() < 2) {
        return;
    }
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const ImU32 path_color = to_u32(shown_.entity_hit_last_frame ? trajectory_color_.value() : aiming_color_.value());
    for (std::size_t index = 1; index < shown_.points.size(); ++index) {
        rendering::world::line(draw, shown_.points[index - 1].data(), shown_.points[index].data(), path_color,
                               kLineWidth);
    }
    // the cross where it ends, flat on the face it hit
    const ImU32 marker_color =
        shown_.hit ? to_u32(shown_.hit_entity ? target_color_.value() : aiming_color_.value()) : path_color;
    const auto& end = shown_.points.back();
    float axes[2][3]{{kMarkerSize, 0.0F, 0.0F}, {0.0F, 0.0F, kMarkerSize}};
    if (shown_.plane == Plane::xy) {
        axes[1][1] = kMarkerSize;
        axes[1][2] = 0.0F;
    } else if (shown_.plane == Plane::yz) {
        axes[0][0] = 0.0F;
        axes[0][1] = kMarkerSize;
    }
    for (const auto& axis : axes) {
        for (const float sign : {-1.0F, 1.0F}) {
            const float tip[3]{end[0] + axis[0] * sign, end[1] + axis[1] * sign, end[2] + axis[2] * sign};
            rendering::world::line(draw, end.data(), tip, marker_color, 1.0F);
        }
    }
}

const Registration<Trajectories> registration;

}
