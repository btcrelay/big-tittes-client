#include "engine/hook/Manager.hpp"
#include "engine/hook/gameMode/Attack.hpp"

#include "modules/Manager.hpp"
#include "modules/combat/wTap/WTap.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "rendering/Overlay.hpp"

namespace bigtittes::engine::hook::impl::w_tap {
namespace {

using client::feature::impl::combat::WTap;

constexpr std::uint32_t kPlayer = sdk::entity::type_hash("PlayerComponent");
constexpr std::uint32_t kHurtTime = sdk::entity::type_hash("MobHurtTimeComponent");
constexpr std::size_t kHurtTimeSize = 4;

bool vulnerable(std::uintptr_t target) {
    std::int32_t hurt_time = 0;
    const std::uintptr_t component = sdk::entity::find_component(sdk::Actor::from_address(target), kHurtTime, kHurtTimeSize);
    return component == 0 || !sdk::entity::read_bytes(component, &hurt_time, sizeof(hurt_time)) || hurt_time <= 0;
}

void on_attack(std::uintptr_t, std::uintptr_t target) {
    auto* w_tap = client::feature::Manager::instance().find<WTap>();
    if (w_tap == nullptr || !w_tap->is_enabled() || target == 0 || !sdk::entity::has_component(sdk::Actor::from_address(target), kPlayer)) {
        return;
    }
    w_tap->on_hit(vulnerable(target));
}

void tick() {
    auto* w_tap = client::feature::Manager::instance().find<WTap>();
    if (w_tap == nullptr || !w_tap->is_enabled()) {
        return;
    }
    if (rendering::is_menu_visible()) {
        w_tap->on_disable();
        return;
    }
    const bool released = w_tap->forward_released();
    const std::uintptr_t state = sdk::actor::move_input_state(sdk::as_actor(sdk::actor::local_player()));
    if (released && state != 0) {
        sdk::actor::set_move_input(state, sdk::actor::move_forward, false);
    }
}

void install() {
    game_mode::listen_attack(&on_attack);
}

}

const Registration registration{install, tick};

}
