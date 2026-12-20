#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "client/command/Commands.hpp"
#include "engine/abi/String.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"

namespace bigtittes::engine::hook::impl::chat_command {
namespace {

Detour hook;

// returning true tells the chat box the line went out, so it clears like a sent message
bool on_send(void* model, const abi::String* text) {
    if (text != nullptr && client::command::handle(abi::to_string(*text), model)) {
        return true;
    }
    return hook.call<bool>(model, text);
}

void install() {
    if (!hook) {
        hook.attach(memory::resolve<void>(offsets::ChatScreen::SendChatMessage), reinterpret_cast<void*>(&on_send));
    }
}

void remove() {
    hook.detach();
}

}

const Registration registration{install, nullptr, remove};

}
