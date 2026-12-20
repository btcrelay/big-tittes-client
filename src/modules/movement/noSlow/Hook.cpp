#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "modules/Manager.hpp"
#include "modules/movement/noSlow/NoSlow.hpp"

namespace bigtittes::engine::hook::impl::no_slow {
namespace {

using client::feature::impl::movement::NoSlow;

Detour item_tick;
Detour item_single;
Detour block_tick;
Detour block_single;

bool skip_items() {
    const auto* no_slow = client::feature::Manager::instance().enabled<NoSlow>();
    return no_slow != nullptr && no_slow->items();
}

bool skip_blocks() {
    const auto* no_slow = client::feature::Manager::instance().enabled<NoSlow>();
    return no_slow != nullptr && no_slow->blocks();
}

// a system tick is (system, ...) and returns nothing anyone reads; skipping it leaves the move vector or the motion
// untouched for that frame. the extra slots only forward whatever the caller left in the registers
template <Detour& Hook, bool (*Skip)()>
std::uintptr_t system_tick(void* system, void* second, void* third, void* fourth) {
    return Skip() ? 0 : Hook.call<std::uintptr_t>(system, second, third, fourth);
}

void attach(Detour& hook, std::uintptr_t offset, void* replacement) {
    if (offset == 0)
        return;
    if (hook) {
        hook.enable();
    } else if (auto* site = memory::resolve<void>(offset)) {
        hook.attach(site, replacement);
    }
}

void install() {
    attach(item_tick, offsets::Slowdown::ItemUseTick,
           reinterpret_cast<void*>(&system_tick<item_tick, skip_items>));
    attach(item_single, offsets::Slowdown::ItemUseSingle,
           reinterpret_cast<void*>(&system_tick<item_single, skip_items>));
    attach(block_tick, offsets::Slowdown::BlockTick,
           reinterpret_cast<void*>(&system_tick<block_tick, skip_blocks>));
    attach(block_single, offsets::Slowdown::BlockSingle,
           reinterpret_cast<void*>(&system_tick<block_single, skip_blocks>));
}

void remove() {
    for (Detour* hook : {&item_tick, &item_single, &block_tick, &block_single}) {
        if (*hook)
            hook->disable();
    }
}

}

const Registration registration{install, nullptr, remove};

}
