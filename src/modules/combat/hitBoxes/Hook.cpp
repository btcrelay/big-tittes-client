#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/combat/hitBoxes/HitBoxes.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <array>
#include <cmath>
#include <cstdint>

namespace bigtittes::engine::hook::impl::hitboxes {
namespace {

using client::feature::impl::combat::HitBoxes;

constexpr std::uint32_t kMobBody = sdk::entity::type_hash("MobBodyRotationComponent");
using sdk::entity::component::kShape;
using sdk::entity::component::kShapeSize;
constexpr std::size_t kMaxEntities = 256;

float applied = 0.0F;

// the box is rebuilt around its own centre from the width/height the game keeps beside it, so an expanded box the
// game hasn't refreshed yet never gets expanded twice and turning it off puts back exactly the vanilla size
void resize(sdk::Actor local, float expansion) {
    std::array<sdk::entity::Found, kMaxEntities> found{};
    const std::size_t count = sdk::entity::each_with(local, kMobBody, kShape, kShapeSize, found);
    for (std::size_t index = 0; index < count; ++index) {
        float shape[8]{};
        if (!sdk::entity::read_floats(found[index].component, shape, 8)) {
            continue;
        }
        const float width = shape[6];
        const float height = shape[7];
        if (!std::isfinite(width) || !std::isfinite(height) || width <= 0.0F || height <= 0.0F || width > 16.0F ||
            height > 16.0F) {
            continue;
        }
        const float half[3]{width * 0.5F + expansion, height * 0.5F + expansion, width * 0.5F + expansion};
        float box[6]{};
        for (int axis = 0; axis < 3; ++axis) {
            const float centre = (shape[axis] + shape[axis + 3]) * 0.5F;
            box[axis] = centre - half[axis];
            box[axis + 3] = centre + half[axis];
        }
        sdk::entity::write_bytes(found[index].component, box, sizeof(box));
    }
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    auto* hitboxes = client::feature::Manager::instance().find<HitBoxes>();
    const float expansion = hitboxes == nullptr ? 0.0F : hitboxes->expansion();
    if (expansion == 0.0F && applied == 0.0F) {
        return;
    }
    // each_with also hands back the local player; its box drives our own collision, so it keeps the vanilla size
    const std::uintptr_t self = sdk::entity::find_component(player_actor, kShape, kShapeSize);
    float self_box[6]{};
    const bool have_self = self != 0 && sdk::entity::read_bytes(self, self_box, sizeof(self_box));
    resize(player_actor, expansion);
    if (have_self) {
        sdk::entity::write_bytes(self, self_box, sizeof(self_box));
    }
    applied = expansion;
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install, nullptr, nullptr};

}
