#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace bigtittes::engine::hook::impl::packet_send {

inline constexpr int player_auth_input = 0x90;
inline constexpr int inventory_transaction = 0x1E;

// one packet on its way out, already serialized; enough to send it again later exactly as it was
struct Outgoing {
    int id = 0;
    std::string data;
    std::int32_t reliability = 0;
    std::int32_t compressibility = 0;
    std::array<std::uint8_t, 0xB0> identifier{};
    void* system = nullptr;
};

// sees every packet before it leaves; returning true means the listener kept it and will resend it itself
using SendListener = bool (*)(const Outgoing& packet);

void listen_send(SendListener listener);
// puts a kept packet on the wire now, past every listener
void resend(const Outgoing& packet);

}
