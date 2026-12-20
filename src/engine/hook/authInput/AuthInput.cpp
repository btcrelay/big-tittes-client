#include "engine/hook/authInput/AuthInput.hpp"

#include "engine/hook/Backend.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/actor/Movement.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <array>
#include <atomic>
#include <cstddef>

namespace bigtittes::engine::hook::impl::auth_input {
namespace {

constexpr std::size_t kMaxListeners = 64;
constexpr std::uint64_t kStartFlying = 1ULL << 42;
constexpr std::uint64_t kStopFlying = 1ULL << 43;

Detour hook;
std::array<std::atomic<WriteListener>, kMaxListeners> listeners{};
std::array<std::atomic<WriteListener>, kMaxListeners> written_listeners{};

void notify(std::array<std::atomic<WriteListener>, kMaxListeners>& slots, std::uintptr_t packet) {
    for (auto& slot : slots) {
        if (const WriteListener listener = slot.load()) {
            listener(packet);
        }
    }
}

void add(std::array<std::atomic<WriteListener>, kMaxListeners>& slots, WriteListener listener) {
    for (auto& slot : slots) {
        WriteListener empty = nullptr;
        if (slot.load() == listener || slot.compare_exchange_strong(empty, listener)) {
            return;
        }
    }
}

std::uintptr_t on_write(std::uintptr_t packet, std::uintptr_t stream, std::uintptr_t third, std::uintptr_t fourth) {
    if (packet == 0) {
        return hook.call<std::uintptr_t>(packet, stream, third, fourth);
    }
    // flying is whatever the start/stop flying bits we send last said
    std::uint64_t input = 0;
    if (sdk::entity::read_bytes(packet + input_data, &input, sizeof(input))) {
        if ((input & kStartFlying) != 0) {
            sdk::actor::note_flying(true);
        } else if ((input & kStopFlying) != 0) {
            sdk::actor::note_flying(false);
        }
    }
    notify(listeners, packet);
    const std::uintptr_t result = hook.call<std::uintptr_t>(packet, stream, third, fourth);
    notify(written_listeners, packet);
    return result;
}

void install() {
    if (hook) {
        hook.enable();
    } else if (auto* site = memory::resolve<void>(offsets::PlayerAuthInputPacket::Write)) {
        hook.attach(site, reinterpret_cast<void*>(&on_write));
    }
}

void remove() {
    if (hook) {
        hook.disable();
    }
}

}

void listen_write(WriteListener listener) {
    add(listeners, listener);
}

void listen_written(WriteListener listener) {
    add(written_listeners, listener);
}

const Registration registration{install, nullptr, remove};

}
