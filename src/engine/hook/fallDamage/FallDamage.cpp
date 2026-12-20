#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/disabler/Disabler.hpp"
#include "modules/movement/noFall/NoFall.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/entity/Lookup.hpp"

namespace bigtittes::engine::hook::impl::fall_damage {
namespace {

using client::feature::impl::misc::Disabler;
using client::feature::impl::movement::NoFall;

constexpr std::uint32_t kPlayer = sdk::entity::type_hash("PlayerComponent");

Detour hook;

// in singleplayer the damage is dealt by the integrated server to its own copy of the player, which never sees our
// packet edits. landing with distance 0 keeps the game's own result and sound handling but hurts for nothing.
// any player gets it: in a local world that's us (and whoever joined over lan)
bool spare(void* actor) {
    auto& manager = client::feature::Manager::instance();
    const auto* nofall = manager.find<NoFall>();
    const auto* disabler = manager.find<Disabler>();
    const bool wanted = (nofall != nullptr && nofall->is_enabled() && !nofall->anti_cheat()) ||
        (disabler != nullptr && disabler->is_enabled());
    return wanted && sdk::entity::has_component(sdk::Actor::from_address(reinterpret_cast<std::uintptr_t>(actor)), kPlayer);
}

// windows passes distance and multiplier in xmm1/xmm2 and the source in r9, arm64 the source in x1 and the floats in
// s0/s1; both line up with this one prototype
void on_cause(void* actor, float distance, float multiplier, const void* source) {
    hook.call<void>(actor, spare(actor) ? 0.0F : distance, multiplier, source);
}

void install() {
    if (!hook) {
        hook.attach(memory::resolve<void>(offsets::FallDamage::Cause), reinterpret_cast<void*>(&on_cause));
    }
}

void remove() {
    hook.detach();
}

}

const Registration registration{install, nullptr, remove};

}
