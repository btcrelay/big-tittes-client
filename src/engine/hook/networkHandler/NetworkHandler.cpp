#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/network/Handler.hpp"
#include "engine/sdk/network/Packet.hpp"

namespace bigtittes::engine::hook::impl::network_handler {
namespace {

using sdk::network::SharedPacket;

// chat, the time sync every second or so, and the command list at join: between them the handler is known early
constexpr int kText = 0x09;
constexpr int kSetTime = 0x0A;
constexpr int kAvailableCommands = 0x4C;

template <int Id>
struct Capture {
    static inline Detour hook;

    static void handle(void* dispatcher, void* source, void* callback, SharedPacket* shared) {
        // the command list arrives before the player exists; a handler noted then would never match a player
        if (sdk::actor::local_player()) {
            sdk::network::note_client_handler(reinterpret_cast<std::uintptr_t>(callback),
                                              reinterpret_cast<std::uintptr_t>(source));
        }
        hook.call<void>(dispatcher, source, callback, shared);
    }

    static void install() {
        if (const std::uintptr_t function = sdk::network::handle_function(Id); function != 0 && !hook) {
            hook.attach(reinterpret_cast<void*>(function), reinterpret_cast<void*>(&handle));
        }
    }
};

void install() {
    Capture<kText>::install();
    Capture<kSetTime>::install();
    Capture<kAvailableCommands>::install();
}

void remove() {
    Capture<kText>::hook.detach();
    Capture<kSetTime>::hook.detach();
    Capture<kAvailableCommands>::hook.detach();
    sdk::network::forget_client_handler();
}

}

const Registration registration{install, nullptr, remove};

}
