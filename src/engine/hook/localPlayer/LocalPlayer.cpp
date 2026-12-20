#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"
#include "engine/hook/localPlayer/Turn.hpp"

#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "platform/Log.hpp"
#include "rendering/Overlay.hpp"

#include <array>
#include <atomic>
#include <cstdlib>
#include <fstream>
#include <string>
#include <thread>

namespace bigtittes::engine::hook::impl::local_player {
namespace {

// one slot per module turning the player; a full list silently drops the rest, keep it well above the count
constexpr std::size_t kMaxListeners = 128;

Mid hook;
std::array<std::atomic<TurnListener>, kMaxListeners> listeners{};
std::atomic<std::thread::id> game_thread{};

void on_turn(Registers& registers) {
    const auto player = sdk::LocalPlayer::from_address(registers.arg(0));
    auto* delta = reinterpret_cast<float*>(registers.arg(1));
    const bool menu_open = rendering::is_menu_visible();
    if (menu_open && delta != nullptr) {
        delta[0] = 0.0F;
        delta[1] = 0.0F;
    }
    sdk::actor::set_local_player(player);
    game_thread.store(std::this_thread::get_id(), std::memory_order_relaxed);
    for (auto& listener : listeners) {
        if (TurnListener callback = listener.load(std::memory_order_acquire)) {
            callback(player, delta);
        }
    }
    // raw input can arrive through another path, and listeners can add rotation too.
    if ((menu_open || rendering::is_menu_visible()) && delta != nullptr) {
        delta[0] = 0.0F;
        delta[1] = 0.0F;
    }
}

void install() {
    hook.attach<on_turn>(memory::resolve<void>(offsets::LocalPlayer::ApplyTurnDelta));
}

void remove() {
    hook.detach();
}

}

bool on_game_thread() {
    return std::this_thread::get_id() == game_thread.load(std::memory_order_relaxed);
}

void listen_turn(TurnListener listener) {
    for (auto& slot : listeners) {
        TurnListener empty = nullptr;
        if (slot.load() == listener || slot.compare_exchange_strong(empty, listener)) {
            return;
        }
    }
    // a dropped listener is a module that silently never runs: say it loudly
    platform::log::write("hooks", "turn listeners full (" + std::to_string(kMaxListeners) +
                                      "), a module was dropped: raise kMaxListeners");
}

const Registration registration{install, nullptr, remove};

}
