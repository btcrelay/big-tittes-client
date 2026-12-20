#pragma once

#include "engine/sdk/NativeRef.hpp"

#include <cstdint>
#include <vector>

namespace bigtittes::engine::sdk::world {

// BlockActorType values the storage modules care about
enum class StorageType : std::uint8_t {
    furnace = 1,
    chest = 2,
    dispenser = 13,
    dropper = 14,
    hopper = 15,
    ender_chest = 23,
};

struct Storage {
    int x = 0;
    int y = 0;
    int z = 0;
    StorageType type = StorageType::chest;
    bool trapped = false;
    // lid openness for chests and ender chests, 0 otherwise
    float openness = 0.0F;
};

// one half of a bed; both halves carry a block actor
struct BedHalf {
    int x = 0;
    int y = 0;
    int z = 0;
};

// every storage block actor in the loaded chunks within `radius` chunks of the player; game thread only
void collect_storage(LocalPlayer local_player, int radius, std::vector<Storage>& out);
// every bed half in the loaded chunks within `radius` chunks of the player; game thread only
void collect_beds(LocalPlayer local_player, int radius, std::vector<BedHalf>& out);

}
