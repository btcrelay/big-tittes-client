#pragma once

#include "engine/sdk/NativeRef.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace bigtittes::engine::sdk::world {

namespace detail {
// Hold the game's shared reference until the scan moves to another chunk.
class ChunkRef {
public:
    ChunkRef() = default;
    ~ChunkRef();
    ChunkRef(const ChunkRef&) = delete;
    ChunkRef& operator=(const ChunkRef&) = delete;
    [[nodiscard]] std::uintptr_t get(std::uintptr_t source, int x, int z);

private:
    std::uintptr_t chunk_ = 0;
    std::uintptr_t control_ = 0;
    int x_ = 0;
    int z_ = 0;
};
}

// the BlockSource of the local player's dimension, 0 when unreadable
[[nodiscard]] std::uintptr_t player_region(LocalPlayer local_player);
[[nodiscard]] std::uintptr_t block_at(LocalPlayer local_player, int x, int y, int z);
// Scoped to one game-thread batch; never retain across frames or world changes.
class BlockReader {
public:
    explicit BlockReader(LocalPlayer local_player);
    // Valid until this reader switches chunks or leaves scope.
    [[nodiscard]] std::uintptr_t chunk_at(int x, int y, int z) const;
    [[nodiscard]] std::uintptr_t block_at(int x, int y, int z) const;
    [[nodiscard]] LocalPlayer local_player() const {
        return local_player_;
    }

private:
    mutable detail::ChunkRef chunk_;
    LocalPlayer local_player_;
    std::uintptr_t source_ = 0;
    std::uintptr_t getter_ = 0;
    int low_ = 0;
    int high_ = 0;
};
[[nodiscard]] std::string block_name(std::uintptr_t block);
// swaps a block on our side only (the server never hears of it); the Block* from block_at puts the original back
bool set_block(LocalPlayer local_player, int x, int y, int z, std::uintptr_t block);
// the default invisible_bedrock state, looked up once
[[nodiscard]] std::uintptr_t invisible_bedrock();
[[nodiscard]] bool is_solid(std::string_view name);
// block name without its "tile." or "minecraft:" prefix
[[nodiscard]] std::string bare_block_name(std::uintptr_t block);
// a block you'd collide with; an unloaded or unreadable cell counts as open
[[nodiscard]] bool solid_at(LocalPlayer local_player, int x, int y, int z);
// same, but an unloaded or unreadable cell counts as solid, for checks that must never walk off an edge
[[nodiscard]] bool solid_or_unknown_at(LocalPlayer local_player, int x, int y, int z);
// solid_at through a reader, for scans that query many cells in one batch
[[nodiscard]] bool solid_at(const BlockReader& reader, int x, int y, int z);
// the block's drawn box inside its cell {min xyz, max xyz}, 0 to 1; false when unreadable
[[nodiscard]] bool visual_shape(std::uintptr_t block, float* out);
// the vanilla breaking hardness by block (or block item) name; the game keeps it on the Block, which isn't read
[[nodiscard]] float vanilla_hardness(std::string_view name);
// the Biome object at a block in the player's dimension, 0 when the chunk isn't loaded
[[nodiscard]] std::uintptr_t biome_at(LocalPlayer local_player, int x, int y, int z);
// "Plains", "Dark Forest": the biome's namespaced id made readable, empty when unknown
[[nodiscard]] std::string biome_name(std::uintptr_t biome);
// last biome the game thread saw the local player in, safe to read from the hud
[[nodiscard]] std::string player_biome();
void set_player_biome(std::string name);

}
