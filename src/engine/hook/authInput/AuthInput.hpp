#pragma once

#include <cstdint>

namespace bigtittes::engine::hook::impl::auth_input {

// 26.52 PlayerAuthInputPacket, same on ios and windows (checked against both validators)
inline constexpr std::uintptr_t rotation = 0x30;
inline constexpr std::uintptr_t position = 0x38;
inline constexpr std::uintptr_t head_yaw = 0x44;
inline constexpr std::uintptr_t delta = 0x48;
// the payload (from +0x30) follows the documented PlayerAuthInputPacketPayload: every field above sits where it
// says, which puts the move vectors {x, forward} here
inline constexpr std::uintptr_t analog_move = 0x5C;
inline constexpr std::uintptr_t move = 0x64;
inline constexpr std::uintptr_t raw_move = 0x80;
inline constexpr std::uintptr_t input_data = 0x88;
inline constexpr std::uintptr_t client_tick = 0xA8;

// runs right before the packet is serialized, so field edits go out with it
using WriteListener = void (*)(std::uintptr_t packet);

void listen_write(WriteListener listener);
// runs right after the packet was serialized: edits meant only for the server get the client's values back here.
// the client keeps these packets to replay its input after a server correction
void listen_written(WriteListener listener);

}
