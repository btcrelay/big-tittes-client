#include "engine/sdk/network/Handler.hpp"

#include "engine/abi/Call.hpp"
#include "engine/memory/Access.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <atomic>

namespace bigtittes::engine::sdk::network {
namespace {

std::atomic<std::uintptr_t> callback{0};
std::atomic<std::uintptr_t> source{0};
// a handler seen in a previous world is gone; the player it was captured with tells them apart
std::atomic<LocalPlayer> owner;

}

void note_client_handler(std::uintptr_t handler, std::uintptr_t identifier) {
    source.store(identifier, std::memory_order_relaxed);
    owner.store(actor::local_player(), std::memory_order_relaxed);
    callback.store(handler, std::memory_order_release);
}

void forget_client_handler() {
    callback.store(0, std::memory_order_release);
    source.store(0, std::memory_order_relaxed);
}

ClientHandler client_handler() {
    const std::uintptr_t handler = callback.load(std::memory_order_acquire);
    const auto player = actor::local_player();
    if (handler == 0 || !player || owner.load(std::memory_order_relaxed) != player) {
        return {};
    }
    return {handler, source.load(std::memory_order_relaxed)};
}

bool handle_as_server(std::uintptr_t slot, std::uintptr_t packet) {
    const ClientHandler handler = client_handler();
    std::uintptr_t table = 0;
    std::uintptr_t function = 0;
    if (slot == 0 || packet == 0 || handler.callback == 0 ||
        !entity::read_bytes(handler.callback, &table, sizeof(table)) || table == 0 ||
        !entity::read_bytes(table + slot, &function, sizeof(function)) || !memory::in_image(function)) {
        return false;
    }
    reinterpret_cast<void(BIGTITTES_GAME_CALL*)(std::uintptr_t, std::uintptr_t, std::uintptr_t)>(function)(
        handler.callback, handler.source, packet);
    return true;
}

}
