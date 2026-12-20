#include "engine/hook/container/Screen.hpp"

#include "engine/hook/Backend.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/sdk/actor/Inventory.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace bigtittes::engine::hook::impl::container {
namespace {

constexpr std::size_t kMaxListeners = 64;

Detour tick_hook;
std::array<std::atomic<TickListener>, kMaxListeners> listeners{};
std::atomic<TickFilter> tick_filter{};

std::uint32_t tick(void* controller) {
    const auto result = tick_hook.call<std::uint32_t>(controller);
    if (TickFilter filter = tick_filter.load(); filter != nullptr && !filter(controller)) {
        return result;
    }
    for (auto& listener : listeners) {
        if (TickListener callback = listener.load(std::memory_order_acquire)) {
            callback(controller);
        }
    }
    return result;
}

void install() {
    if (tick_hook) {
        return;
    }
    if (auto* site = tick_site(); resolve() && site != nullptr) {
        tick_hook.attach(site, reinterpret_cast<void*>(&tick));
    }
}

void remove() {
    tick_hook.detach();
}

}

bool read_item(void* controller, std::string_view collection, int index, sdk::actor::HeldItem& out) {
    return sdk::actor::read_stack(slot(controller, collection, index), out) && out.count > 0 && !out.name.empty() &&
        out.name != "air";
}

void perform(void* controller, const Move& move) {
    if (move.to_slot < 0) {
        take(controller, move.from, move.from_slot);
        return;
    }
    if (!swap(controller, move.from, move.from_slot, move.to, move.to_slot)) {
        take(controller, move.to, move.to_slot);
        take(controller, move.from, move.from_slot);
    }
}

bool is_inventory(void* controller) {
    return has_collection(controller, "armor_items");
}

void listen_tick(TickListener listener) {
    for (auto& slot : listeners) {
        TickListener empty = nullptr;
        if (slot.load() == listener || slot.compare_exchange_strong(empty, listener)) {
            return;
        }
    }
}

void set_tick_filter(TickFilter filter) {
    tick_filter.store(filter);
}

const Registration registration{install, nullptr, remove};

}
