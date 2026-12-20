#pragma once

#include <cstddef>
#include <cstdint>

namespace bigtittes::engine::hook::impl::packet_receive {

// 26.52 packet ids the receive hook covers
inline constexpr int update_block = 0x15;
inline constexpr int update_sub_chunk_blocks = 0xAC;
inline constexpr int move_player = 0x13;
inline constexpr int actor_event = 0x1B;
inline constexpr int mob_equipment = 0x1F;
inline constexpr int respawn = 0x2D;
inline constexpr int change_dimension = 0x3D;
inline constexpr int player_hotbar = 0x30;
inline constexpr int set_player_game_type = 0x3E;
inline constexpr int correct_player_move_prediction = 0xA1;
inline constexpr int death_info = 0xBD;

// ios and windows: MovePlayer, ActorEvent and MobEquipment lead with the target runtime id, ActorEvent has its event byte right after
inline constexpr std::uintptr_t runtime_id = 0x30;
inline constexpr std::uintptr_t actor_event_id = 0x38;
// UpdateBlockPacket (26.70 serializer): BlockPos x, y, z, then the layer, flags byte and block runtime id
inline constexpr std::uintptr_t update_block_position = 0x30;
// UpdateSubChunkBlocksPacket (26.70 serializer): two std::vectors of 40 byte entries, standard then extra layer, each
// entry leading with its absolute BlockPos x, y, z
inline constexpr std::uintptr_t sub_chunk_standard = 0x30;
inline constexpr std::uintptr_t sub_chunk_extra = 0x48;
inline constexpr std::size_t sub_chunk_entry = 40;

// sees each covered packet before the game handles it; returning true drops it
using ReceiveListener = bool (*)(int id, std::uintptr_t packet);

void listen_receive(ReceiveListener listener);
// the packet's leading runtime id is the local player's
[[nodiscard]] bool targets_local(std::uintptr_t packet);

}
