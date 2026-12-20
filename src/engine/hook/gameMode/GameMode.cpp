#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"
#include "engine/hook/gameMode/Attack.hpp"

#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/actor/Attack.hpp"

#include <array>
#include <atomic>

namespace bigtittes::engine::hook::impl::game_mode {
namespace {

constexpr std::size_t kMaxListeners = 64;

Detour hook;
std::array<std::atomic<AttackListener>, kMaxListeners> listeners{};
std::array<std::atomic<AttackFilter>, kMaxListeners> filters{};

// GameMode::attack(game_mode, actor, position) -> bool; the extra argument just rides along
std::uintptr_t on_attack(std::uintptr_t game_mode, std::uintptr_t target, std::uintptr_t position,
                         std::uintptr_t extra) {
    if (!sdk::actor::attacking_directly()) {
        for (auto& slot : filters) {
            if (const AttackFilter filter = slot.load(std::memory_order_acquire);
                filter != nullptr && !filter(game_mode, target)) {
                return 0;
            }
        }
    }
    for (auto& listener : listeners) {
        if (AttackListener callback = listener.load(std::memory_order_acquire)) {
            callback(game_mode, target);
        }
    }
    return hook.call<std::uintptr_t>(game_mode, target, position, extra);
}

template <typename T>
void add(std::array<std::atomic<T>, kMaxListeners>& slots, T callback) {
    for (auto& slot : slots) {
        T empty = nullptr;
        if (slot.load() == callback || slot.compare_exchange_strong(empty, callback)) {
            return;
        }
    }
}

void install() {
    if (!hook) {
        hook.attach(memory::resolve<void>(offsets::GameMode::Attack), reinterpret_cast<void*>(&on_attack));
    }
}

void remove() {
    hook.detach();
}

}

void listen_attack(AttackListener listener) {
    add(listeners, listener);
}

void filter_attack(AttackFilter filter) {
    add(filters, filter);
}

const Registration registration{install, nullptr, remove};

}
