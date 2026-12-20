#include "engine/hook/Backend.hpp"
#include "engine/hook/Manager.hpp"

#include "engine/hook/incoming/Hold.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/memory/Access.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/network/Handler.hpp"

#include <safetyhook.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <deque>

namespace bigtittes::engine::hook::impl::incoming {
namespace {

// the receive loop's frame at the dispatch check (offsets in Layout.hpp; 26.52 shown): rdi = NetworkIdentifier,
// [rbp+0x350] the ClientNetworkHandler, [rbp+0x3C8]/[rbp+0x3D0] the shared_ptr<Packet>, rcx the packet's dispatcher
constexpr std::uintptr_t kCallback = layout::Incoming::Callback;
constexpr std::uintptr_t kPacket = layout::Incoming::Packet;
constexpr std::uintptr_t kControl = layout::Incoming::Control;
constexpr std::size_t kIdentifierSize = 0xB0;
constexpr int kSetTime = 0x0A;
// msvc _Ref_count_base: uses at +8, weaks at +0xC, vtable [0] destroys the object, [1] deletes the block
constexpr std::uintptr_t kUses = 0x8;
constexpr std::uintptr_t kWeaks = 0xC;
constexpr std::size_t kMaxPolicies = 32;

struct Received {
    std::uintptr_t dispatcher = 0;
    std::uintptr_t callback = 0;
    std::array<std::uintptr_t, 2> shared{};
    std::array<std::uint8_t, kIdentifierSize> identifier{};
    std::chrono::steady_clock::time_point until = std::chrono::steady_clock::time_point::max();
};

Mid hook;
std::array<std::atomic<Policy>, kMaxPolicies> policies{};
std::array<std::atomic<TimedPolicy>, kMaxPolicies> timed_policies{};
std::deque<Received> held;
std::uintptr_t held_player = 0;

void release(std::uintptr_t control) {
    if (control == 0) {
        return;
    }
    auto* uses = reinterpret_cast<std::atomic<std::int32_t>*>(control + kUses);
    auto* weaks = reinterpret_cast<std::atomic<std::int32_t>*>(control + kWeaks);
    const auto table = *reinterpret_cast<void (***)(std::uintptr_t)>(control);
    if (uses->fetch_sub(1) == 1) {
        table[0](control);
        if (weaks->fetch_sub(1) == 1) {
            table[1](control);
        }
    }
}

// the held packets reach their handlers in order, exactly as the loop would have handed them over
// one held packet reaches its handler exactly as the loop would have handed it over. a handler that doesn't look like
// game code (a dispatcher gone with its session) drops the packet instead of jumping into it
void deliver(Received packet) {
    using Handle = void (*)(std::uintptr_t, const void*, std::uintptr_t, std::array<std::uintptr_t, 2>*);
    std::uintptr_t table = 0;
    std::uintptr_t handle = 0;
    if (packet.dispatcher != 0 && memory::read(packet.dispatcher, &table, sizeof(table)) && table != 0 &&
        memory::read(table + 0x8, &handle, sizeof(handle)) && memory::in_image(handle)) {
        reinterpret_cast<Handle>(handle)(packet.dispatcher, packet.identifier.data(), packet.callback, &packet.shared);
    }
    release(packet.shared[1]);
}

// handlers can land back in the receive loop, so packets leave the queue before they're delivered
void replay() {
    std::deque<Received> pending;
    pending.swap(held);
    for (Received& packet : pending) {
        deliver(packet);
    }
}

// timed packets whose moment came, from the front: the order never changes
void release_due() {
    const auto now = std::chrono::steady_clock::now();
    while (!held.empty() && held.front().until <= now) {
        Received packet = held.front();
        held.pop_front();
        deliver(packet);
    }
}

int packet_id(std::uintptr_t packet) {
    std::uintptr_t table = 0;
    std::uintptr_t getter = 0;
    if (packet == 0 || (table = *reinterpret_cast<std::uintptr_t*>(packet)) == 0 ||
        (getter = *reinterpret_cast<std::uintptr_t*>(table + layout::Packet::IdSlot)) == 0) {
        return -1;
    }
    return reinterpret_cast<int (*)(std::uintptr_t)>(getter)(packet);
}

// every policy sees every packet, so one holding doesn't hide packets from the others
bool any_holds(int id, std::uintptr_t packet) {
    bool hold = false;
    for (auto& slot : policies) {
        if (const Policy policy = slot.load(std::memory_order_acquire); policy != nullptr && policy(id, packet)) {
            hold = true;
        }
    }
    return hold;
}

Delay timed_delay(int id, std::uintptr_t packet) {
    Delay combined;
    for (auto& slot : timed_policies) {
        const TimedPolicy policy = slot.load(std::memory_order_acquire);
        if (policy == nullptr) {
            continue;
        }
        const Delay delay = policy(id, packet);
        combined.flush = combined.flush || delay.flush;
        if (delay.hold) {
            combined.until = combined.hold ? std::max(combined.until, delay.until) : delay.until;
            combined.hold = true;
        }
    }
    return combined;
}

void sync_player(std::uintptr_t player) {
    if (player != held_player) {
        for (const Received& packet : held)
            release(packet.shared[1]);
        held.clear();
        held_player = player;
    }
}

void on_dispatch(Registers& registers) {
    // the integrated server receives the client's packets through this same loop on its own thread; those aren't
    // incoming to us, and replaying them from the client thread tears the server apart
    if (!local_player::on_game_thread()) {
        return;
    }
    auto& context = *static_cast<safetyhook::Context*>(registers.native());
    // the handler held packets point at belongs to the old session after a world change; drop them unhandled
    sync_player(sdk::actor::local_player().address());
    if (context.rcx == 0) {
        return;
    }
    const std::uintptr_t object = *reinterpret_cast<std::uintptr_t*>(context.rbp + kPacket);
    const int id = packet_id(object);
    const std::uintptr_t callback = *reinterpret_cast<std::uintptr_t*>(context.rbp + kCallback);
    std::uintptr_t identifier = context.rdi;
    if constexpr (layout::Incoming::IdentifierSlot != 0) {
        identifier = *reinterpret_cast<std::uintptr_t*>(context.rbp + layout::Incoming::IdentifierSlot);
    }
    // Local visuals need the client handler even if the time packet is held before native dispatch.
    if (id == kSetTime && callback != 0 && identifier != 0 && sdk::actor::local_player()) {
        sdk::network::note_client_handler(callback, identifier);
    }

    const bool hold = any_holds(id, object);
    if (!hold) {
        release_due();
    }
    const Delay delay = timed_delay(id, object);
    if (delay.flush && !held.empty()) {
        replay();
    }
    if (!hold && !delay.hold) {
        // a plain hold that just ended lets everything go in order; timed packets (backtrack's target moves) keep
        // their own deadline and the rest of the traffic walks past them
        if (std::any_of(held.begin(), held.end(), [](const Received& packet) {
                return packet.until == std::chrono::steady_clock::time_point::max();
            })) {
            replay();
        }
        return;
    }
    Received packet;
    packet.until = hold ? std::chrono::steady_clock::time_point::max() : delay.until;
    packet.dispatcher = context.rcx;
    packet.callback = callback;
    packet.shared = {object, *reinterpret_cast<std::uintptr_t*>(context.rbp + kControl)};
    if (packet.shared[1] != 0) {
        reinterpret_cast<std::atomic<std::int32_t>*>(packet.shared[1] + kUses)->fetch_add(1);
    }
    std::memcpy(packet.identifier.data(), reinterpret_cast<const void*>(identifier), kIdentifierSize);
    held.push_back(packet);
    // a null dispatcher takes the loop's own "no handler" branch
    context.rcx = 0;
}

void install() {
    if (!hook) {
        hook.attach<on_dispatch>(memory::resolve<void>(offsets::NetworkSystem::DispatchCheck));
    }
}

void remove() {
    hook.detach();
    held.clear();
}

}

void add_policy(Policy policy) {
    for (auto& slot : policies) {
        Policy empty = nullptr;
        if (slot.load() == policy || slot.compare_exchange_strong(empty, policy)) {
            return;
        }
    }
}

void add_timed_policy(TimedPolicy policy) {
    for (auto& slot : timed_policies) {
        TimedPolicy empty = nullptr;
        if (slot.load() == policy || slot.compare_exchange_strong(empty, policy)) {
            return;
        }
    }
}

void drain_timed(std::uintptr_t player) {
    if (!local_player::on_game_thread() || held.empty())
        return;
    sync_player(player);
    if (std::ranges::none_of(held, [](const Received& packet) {
            return packet.until == std::chrono::steady_clock::time_point::max();
        }))
        release_due();
}

const Registration registration{install, nullptr, remove};

}
