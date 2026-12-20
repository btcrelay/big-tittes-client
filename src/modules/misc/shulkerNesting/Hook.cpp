#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/shulkerNesting/ShulkerNesting.hpp"
#include "engine/hook/Backend.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "platform/Log.hpp"

#include <cstdint>

namespace bigtittes::engine::hook::impl::shulker_nesting {
namespace {

Detour place_hook;
Detour screen_hook;
Detour transfer_hook;
Detour swap_hook;

bool can_place(std::uintptr_t validator, std::uintptr_t context, std::uintptr_t slot, std::uintptr_t stack) {
    using client::feature::impl::misc::ShulkerNesting;
    const bool allowed = place_hook.call<bool>(validator, context, slot, stack);
    // This predicate only excludes the shulker block list. Slot bounds, item locks and transfer validation run elsewhere.
    if (!allowed && client::feature::Manager::instance().enabled<ShulkerNesting>() != nullptr) {
        platform::log::write("shulker-nesting", "allowed a nested shulker through the container predicate");
        return true;
    }
    return allowed;
}

bool allow_screen(std::uintptr_t screen, std::uintptr_t stack) {
    const bool allowed = screen_hook.call<bool>(screen, stack);
    if (!allowed && client::feature::Manager::instance().enabled<client::feature::impl::misc::ShulkerNesting>()) {
        platform::log::write("shulker-nesting", "allowed by screen item predicate");
        return true;
    }
    return allowed;
}

template <Detour* Hook>
bool allow_transfer(std::uintptr_t self, std::uintptr_t context, std::uintptr_t slot, std::uintptr_t stack) {
    const bool allowed = Hook->call<bool>(self, context, slot, stack);
    if (!allowed && client::feature::Manager::instance().enabled<client::feature::impl::misc::ShulkerNesting>()) {
        platform::log::write("shulker-nesting", "allowed by screen transfer predicate");
        return true;
    }
    return allowed;
}

void install() {
    using namespace offsets::ShulkerBoxContainer;
    if (!screen_hook) screen_hook.attach(memory::resolve<void>(CanPlaceScreenItem), reinterpret_cast<void*>(&allow_screen));
    if (!transfer_hook) transfer_hook.attach(memory::resolve<void>(CanPlaceScreenTransfer), reinterpret_cast<void*>(&allow_transfer<&transfer_hook>));
    if (!swap_hook && CanPlaceScreenSwap != 0) swap_hook.attach(memory::resolve<void>(CanPlaceScreenSwap), reinterpret_cast<void*>(&allow_transfer<&swap_hook>));
    if (!place_hook) {
        place_hook.attach(memory::resolve<void>(offsets::ShulkerBoxContainer::CanPlaceItem),
                          reinterpret_cast<void*>(&can_place));
    }
}

void remove() {
    screen_hook.detach();
    transfer_hook.detach();
    swap_hook.detach();
    place_hook.detach();
}

}
const Registration registration{install, nullptr, remove};
}
