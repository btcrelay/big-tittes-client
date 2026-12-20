#include "modules/combat/reach/Shift.hpp"
#include "engine/hook/nameTag/Render.hpp"

#include "modules/Manager.hpp"
#include "modules/combat/reach/Reach.hpp"
#include "engine/sdk/actor/Players.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <algorithm>
#include <cmath>

namespace bigtittes::engine::hook::impl::misplace {
namespace {

constexpr float kMaxDistance = 256.0F;
constexpr float kNameTagTolerance = 0.05F;
constexpr std::uint32_t kPlayer = sdk::entity::type_hash("PlayerComponent");
constexpr std::uint32_t kLocalPlayer = sdk::entity::type_hash("LocalPlayerComponent");

bool finite(float value) {
    return std::isfinite(value) && std::abs(value) < 3.0e7F;
}

}

void shift_toward_viewer(std::uintptr_t actor, float* position, const float* viewer) {
    const auto actor_ref = sdk::Actor::from_address(actor);
    if (actor == 0 || position == nullptr || !sdk::entity::has_component(actor_ref, kPlayer) ||
        sdk::entity::has_component(actor_ref, kLocalPlayer)) {
        return;
    }
    if (!finite(position[0]) || !finite(position[1]) || !finite(position[2])) {
        return;
    }
    sdk::actor::Seen seen{actor_ref, position[0], position[1], position[2]};
    sdk::actor::record_seen_player(seen);

    auto* reach = client::feature::Manager::instance().find<client::feature::impl::combat::Reach>();
    const float amount = reach == nullptr ? 0.0F : static_cast<float>(reach->misplace_amount());
    if (amount == 0.0F || viewer == nullptr || !finite(viewer[0]) || !finite(viewer[1]) || !finite(viewer[2])) {
        return;
    }
    const float dx = viewer[0] - position[0];
    const float dz = viewer[2] - position[2];
    const float distance = std::sqrt(dx * dx + dz * dz);
    if (distance <= 0.001F || distance >= kMaxDistance || std::abs(viewer[1] - position[1]) >= kMaxDistance) {
        return;
    }
    const float shift = amount > 0.0F ? std::min(std::max(distance - 0.5F, 0.0F), amount) : amount;
    seen.shift_x = dx / distance * shift;
    seen.shift_z = dz / distance * shift;
    sdk::actor::record_seen_player(seen);
    position[0] += seen.shift_x;
    position[2] += seen.shift_z;
}

void shift_name_tag(std::uintptr_t object) {
    auto* tag = reinterpret_cast<float*>(object + name_tag::tag_position);
    float x = 0.0F;
    float z = 0.0F;
    if (!sdk::entity::read_floats(object + name_tag::tag_position, &x, 1) ||
        !sdk::entity::read_floats(object + name_tag::tag_position + 8, &z, 1)) {
        return;
    }
    float shift_x = 0.0F;
    float shift_z = 0.0F;
    if (sdk::actor::shift_at(x, z, kNameTagTolerance, shift_x, shift_z) && (shift_x != 0.0F || shift_z != 0.0F)) {
        tag[0] = x + shift_x;
        tag[2] = z + shift_z;
    }
}

}
