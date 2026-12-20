#pragma once

#include <cstdint>

namespace bigtittes::engine::sdk::network {

// the ClientNetworkHandler and connection id the last server packet came through; 0 before any arrived
struct ClientHandler {
    std::uintptr_t callback = 0;
    std::uintptr_t source = 0;
};

void note_client_handler(std::uintptr_t callback, std::uintptr_t source);
void forget_client_handler();
[[nodiscard]] ClientHandler client_handler();
// hands a packet we built to the handler's own method at that vtable slot, as if the server had sent it; game thread
bool handle_as_server(std::uintptr_t slot, std::uintptr_t packet);

}
