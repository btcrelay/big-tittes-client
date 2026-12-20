#include "engine/hook/chat/Cheats.hpp"

#include "engine/hook/Backend.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>

namespace bigtittes::engine::hook::impl::chat_command {
namespace {

using Clock = std::chrono::steady_clock;

// the server answers the request a few ticks later on its own thread, this is plenty
constexpr auto kWindow = std::chrono::seconds(2);

Detour hook;
std::atomic<Clock::rep> open_until{0};

bool in_execute(std::uintptr_t address) {
    auto* begin = memory::resolve<std::uint8_t>(offsets::Commands::ExecuteBegin);
    auto* end = memory::resolve<std::uint8_t>(offsets::Commands::ExecuteEnd);
    return begin != nullptr && end != nullptr && address >= reinterpret_cast<std::uintptr_t>(begin) &&
        address < reinterpret_cast<std::uintptr_t>(end);
}

bool on_has_commands_enabled(void* level) {
    const auto return_address = reinterpret_cast<std::uintptr_t>(__builtin_return_address(0));
    if (Clock::now().time_since_epoch().count() >= open_until.load()) {
        return hook.call<bool>(level);
    }
    // the server's executeCommand is the last gate; once it has asked, the window shuts
    if (in_execute(return_address)) {
        open_until = 0;
    }
    return true;
}

void install() {
    if (!hook) {
        hook.attach(memory::resolve<void>(offsets::Commands::HasCommandsEnabled),
                    reinterpret_cast<void*>(&on_has_commands_enabled));
    }
}

void remove() {
    close_command_window();
    hook.detach();
}

}

void allow_next_command() {
    open_until = (Clock::now() + kWindow).time_since_epoch().count();
}

void close_command_window() {
    open_until = 0;
}

const Registration cheats{install, nullptr, remove};

}
