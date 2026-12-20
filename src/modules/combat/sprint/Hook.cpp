#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/combat/sprint/Sprint.hpp"
#include "engine/sdk/actor/Flags.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "rendering/Overlay.hpp"

#include <cstdint>

namespace bigtittes::engine::hook::impl::sprint {
namespace {

namespace flag = sdk::actor::flag;

std::uintptr_t held_state = 0;

void release() {
    if (held_state != 0) {
        sdk::actor::set_move_input(held_state, sdk::actor::move_sprint, false);
        held_state = 0;
    }
}

bool should_sprint(const client::feature::impl::combat::Sprint& sprint, std::uintptr_t player) {
    if (rendering::is_menu_visible()) {
        return false;
    }
    const std::uintptr_t flags = sdk::actor::flags_of(sdk::Actor::from_address(player));
    if (sprint.cancel_invisible() && sdk::actor::has_flag_in(flags, flag::invisible)) {
        return false;
    }
    return !sdk::actor::has_flag_in(flags, flag::sneaking) && !sdk::actor::has_flag_in(flags, flag::using_item);
}

void tick() {
    auto* sprint = client::feature::Manager::instance().find<client::feature::impl::combat::Sprint>();
    const std::uintptr_t player = sdk::actor::local_player().address();
    if (sprint == nullptr || !sprint->is_enabled() || player == 0) {
        release();
        return;
    }
    const std::uintptr_t state = sdk::actor::move_input_state(sdk::Actor::from_address(player));
    if (state == 0) {
        release();
        return;
    }
    if (held_state != 0 && held_state != state) {
        release();
    }
    if (should_sprint(*sprint, player)) {
        sdk::actor::set_move_input(state, sdk::actor::move_sprint, true);
        held_state = state;
    }
}

void install() {
}

}

const Registration registration{install, tick, release};

}
