#include "engine/sdk/network/Chat.hpp"

#include "engine/abi/Call.hpp"
#include "engine/abi/String.hpp"
#include "engine/memory/Access.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/network/Handler.hpp"
#include "engine/sdk/network/Packet.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/entity/Lookup.hpp"

namespace bigtittes::engine::sdk::network {
namespace {

// NonOwnerPointer<IClientInstance>, 26.52 on both: control block (first byte is the valid flag), its owner, the target.
// ClientInstance keeps the first two at +0x8/+0x10 and is the IClientInstance itself
struct ClientPointer {
    std::uintptr_t control = 0;
    std::uintptr_t owner = 0;
    std::uintptr_t client = 0;
};

}

bool send_chat(std::string_view text) {
    using Execute = std::uint8_t(BIGTITTES_GAME_CALL*)(const abi::String*, ClientPointer*);
    auto* function = memory::resolve<void>(offsets::ClientCommand::Execute);
    const std::uintptr_t client = actor::local_client().address();
    // plain chat needs a TextPacket built by hand; the macros only ever send commands
    if (function == nullptr || client == 0 || !text.starts_with("/")) {
        return false;
    }
    ClientPointer pointer{0, 0, client};
    std::uint8_t valid = 0;
    if (!entity::read_bytes(client + 0x8, &pointer.control, sizeof(pointer.control)) ||
        !entity::read_bytes(client + 0x10, &pointer.owner, sizeof(pointer.owner)) || pointer.control == 0 ||
        !entity::read_bytes(pointer.control, &valid, sizeof(valid)) || (valid & 1) == 0) {
        return false;
    }
    abi::String line = abi::make_string(text);
    reinterpret_cast<Execute>(function)(&line, &pointer);
    abi::release(line);
    return true;
}

bool print_chat(std::string_view text, [[maybe_unused]] const void* chat_model) {
#if defined(BIGTITTES_SCREEN_MODEL_CHAT_DISPLAY)
    if (chat_model != nullptr) {
        using Display = void(BIGTITTES_GAME_CALL*)(const void*, const abi::String*, const abi::String*, unsigned int);
        auto* display = memory::resolve<void>(offsets::ChatScreen::DisplayClientMessage);
        std::uintptr_t control = 0;
        std::uint8_t valid = 0;
        if (display == nullptr ||
            !entity::read_bytes(reinterpret_cast<std::uintptr_t>(chat_model) + layout::ScreenModel::ClientControl,
                                &control, sizeof(control)) ||
            control == 0 || !entity::read_bytes(control, &valid, sizeof(valid)) || valid == 0) {
            return false;
        }
        abi::String line = abi::make_string(text);
        abi::String narration = abi::make_string({});
        constexpr unsigned int client_message = 4;
        reinterpret_cast<Display>(display)(chat_model, &line, &narration, client_message);
        abi::release(narration);
        abi::release(line);
        return true;
    }
#endif
    // Older layouts use the client's own local packet handler.
    const ClientHandler handler = client_handler();
    std::uintptr_t table = 0;
    std::uintptr_t handle = 0;
    if (handler.callback == 0 || !entity::read_bytes(handler.callback, &table, sizeof(table)) || table == 0 ||
        !entity::read_bytes(table + layout::TextPacket::HandlerSlot, &handle, sizeof(handle)) ||
        !memory::in_image(handle)) {
        return false;
    }
    // createPacket keeps its shared_ptr alive, so the packet outlives the call like the handler expects
    const SharedPacket shared = create_packet(9);
    const auto packet = reinterpret_cast<std::uintptr_t>(shared.packet);
    if (packet == 0 || !abi::write_string(packet + layout::TextPacket::Message, text)) {
        return false;
    }
    using Handle = void(BIGTITTES_GAME_CALL*)(std::uintptr_t, std::uintptr_t, std::uintptr_t);
    reinterpret_cast<Handle>(handle)(handler.callback, handler.source, packet);
    return true;
}

}
